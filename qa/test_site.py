#!/usr/bin/env python3
"""~/course-work/visuals-venv/bin/python qa/test_site.py [--existing] [--shots DIR]

By default build, then test via HTTP at the Pages sub-path. --existing tests
site/dist without rebuilding. --shots saves the design review set as well.
"""
import argparse
import functools
import http.server
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading

ROOT = Path(__file__).resolve().parents[1]
DIST = ROOT / 'site/dist'
PREFIX = 'pi-iot-networking-cpp'
VENV = Path(os.getenv('COURSE_BROWSER', Path.home() / 'course-work/visuals-venv'))


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


def read(path):
    return json.loads(path.read_text())


def inventory():
    result = {}
    for quiz in sorted((ROOT / 'content').glob('m*/quiz.json')):
        folder = quiz.parent
        n = folder.name[1:]
        record = ROOT / f'qa/gates/m{n}.json'
        gate = read(record) if record.exists() else {}
        ready = gate.get('module') == n and gate.get('passed') is True and gate.get('gate') == 'ready'
        steps = len(read(folder / 'meta.json')['lessons']) + 3
        module = read(DIST / f'modules/m{n}.json')
        assert len(module['steps']) == steps and module['files'] and module['quiz'], n
        result[n] = {'ready': ready, 'titles': [s['title'] for s in module['steps']] + ['Quiz', 'Code files']}
    assert result and (DIST / '.nojekyll').is_file()
    return result


# Follow actual links, not calls into the app. Wait for the new heading after
# each navigation, including the first fetch. Force layout on every route.
WALK = '''async modules => {
  const all = s => [...document.querySelectorAll(s)];
  const check = (ok, msg) => {if (!ok) throw Error(location.hash + ': ' + msg)};
  const go = async a => {
    const changed = new Promise(resolve => addEventListener('hashchange',resolve,{once:true}));
    a.click(); await changed;
    for (let i=0;i<300 && !document.querySelector('#body h1');i++)
      await new Promise(requestAnimationFrame);
    check(document.querySelector('#body h1'), 'heading missing');
  };
  let routes = 0;
  function fit() {
    check(document.documentElement.scrollWidth === innerWidth,'page overflows');
    routes++;
  }
  function badge(el,ready) {
    check(el.querySelector(ready?'.ready':'.draft')?.textContent === (ready?'Software ready':'Draft'), 'gate label');
    check(!el.querySelector(ready?'.draft':'.ready'), 'contradictory labels');
  }
  await document.fonts.ready;
  fit();
  check(all('#list .mod').length === Object.keys(modules).length,'module count');
  check(document.querySelector('#tested').innerText.includes('Wired-board checks: waiting'), 'wired status');
  for (const [n,{ready,titles}] of Object.entries(modules)) {
    const link = document.querySelector(`#list a[href="#m${n}"]`);
    badge(link,ready);
    await go(link); fit(); badge(document.querySelector('.intro'),ready);
    const links=all('#body .steps a');
    check(links.length===titles.length,'step count');
    for (const [i,title] of titles.entries()) {
      const hash = `#m${n}-${i===titles.length-1?'code':i+1}`;
      check(links[i].hash===hash,'step link '+hash);
      const a = document.querySelector(`#${i?'rail':'body'} .steps a[href="${hash}"]`);
      await go(a); fit();
      check(document.querySelector('#body h1').textContent===title,title);
      badge(document.querySelector('#body .labels'),ready);
      check(document.querySelector('#rail [aria-current]')?.hash===hash,'current step');
      if (title==='Code files') check(document.querySelector('#src').textContent.length,'empty code');
      else if(title==='Quiz') check(all('fieldset').length,'no questions');
      else check(document.querySelector('#fin'),'missing next action');
    }
    const back = new Promise(resolve => addEventListener('hashchange',resolve,{once:true}));
    document.querySelector('#mapLink').click(); await back;
  }
  return routes;
}'''


def open_step(page, suffix):
    page.evaluate('suffix=>location.hash="m10-"+suffix', suffix)
    page.wait_for_function('suffix=>document.querySelector("#rail [aria-current]")?.hash==="#m10-"+suffix && document.querySelector("#body h1")', arg=suffix)


def interact(page, url, theme, width, shots):
    def shot(name, target=None):
        if shots:
            if target:
                target.evaluate('e=>e.scrollIntoView({block:"start"})')
            page.screenshot(path=shots / f'{width}-{theme}-{name}.png')

    def fit():
        assert page.evaluate('document.documentElement.scrollWidth === innerWidth'), page.url

    page.goto(url)
    page.locator('#list .mod').first.wait_for()
    page.evaluate('document.fonts.ready')
    assert page.evaluate('document.querySelector(".board").naturalWidth > 0 && document.fonts.check("16px DM")')
    shot('home')
    page.locator('#list a[href="#m10"]').click()
    page.locator('.intro h1').wait_for()
    shot('module')
    page.locator('#body a[href="#m10-3"]').click()
    frame = page.locator('.visual iframe').last
    frame.wait_for()
    page.wait_for_function('''() => [...document.querySelectorAll('.visual iframe')].every(f=>parseInt(f.style.height)>0)''')
    assert "frame-src 'none'" in page.locator('meta[http-equiv]').get_attribute('content')
    for el in page.locator('.visual iframe').all():
        assert el.get_attribute('sandbox') == 'allow-scripts'
        assert "default-src 'none'" in el.get_attribute('srcdoc')
        doc = el.content_frame.locator('html')
        assert doc.get_attribute('data-theme') == theme
        assert abs(doc.bounding_box()['height'] + 2 - el.bounding_box()['height']) < 2
        assert doc.evaluate('e=>e.scrollWidth===e.clientWidth')
    demo = frame.content_frame
    demo.locator('#btn-step').click()
    demo.locator('[data-step="1"]').wait_for()
    shot('lesson-3', page.locator('.visual').last)
    fit()
    page.locator('#theme').click()
    demo.locator(f'html[data-theme="{"dark" if theme == "light" else "light"}"]').wait_for()
    page.locator('#theme').click()
    page.locator('.visual summary').last.click()
    assert page.locator('.visual details').last.evaluate('e=>e.open')
    if width < 960:
        page.locator('#menu').focus()
        page.keyboard.press('Enter')
        page.locator('dialog[open] a[aria-current]').wait_for()
        fit()
        page.keyboard.press('Escape')
        assert page.locator('#menu').evaluate('e=>e===document.activeElement')
    page.locator('#fin').click()
    page.wait_for_url(url + '#m10-4')
    page.reload()
    page.locator('#fin').wait_for()
    assert page.evaluate("JSON.parse(localStorage.getItem('pi-net-course-v1'))['10-2']===1")
    assert page.locator('#rail a.done[href="#m10-3"]').count()==1
    data = read(DIST / 'modules/m10.json')
    lab = next(i+1 for i,s in enumerate(data['steps']) if s['kind']=='Lab')
    open_step(page, lab)
    shot('lab')
    open_step(page, 'code')
    page.select_option('#pick', index=1)
    page.locator('.copy').click()
    assert page.evaluate('navigator.clipboard.readText()') == page.locator('#src').text_content()
    assert page.locator('.copy').text_content() == 'Copied'
    fit()
    open_step(page, len(data['steps'])+1)
    for i,q in enumerate(data['quiz']):
        index = q['answer'] if i else (q['answer']+1) % len(q['options'])
        field = page.locator('fieldset').nth(i)
        if i == 0:
            field.locator('input').first.focus()
            for _ in range(index):
                page.keyboard.press('ArrowDown')
            assert not field.locator('.why').is_visible()
            assert field.locator('input').nth(index).evaluate('e=>e===document.activeElement')
            page.keyboard.press('Space')
        else:
            field.locator('.opt').nth(index).click()
        assert field.locator('.opt.right').count()==1 and field.locator('.wrong').count()==int(i==0)
        assert field.locator('.why').is_visible() and field.locator('input:enabled').count()==0
        if i<2:
            shot('quiz-right' if i else 'quiz-wrong',field)
        fit()
    assert page.locator('#score').text_content().startswith(f"{len(data['quiz'])-1} of {len(data['quiz'])} right.")
    assert page.locator('#rail .done').count()==2


def run(browser, url, args):
    errors = []
    modules = inventory()
    for width in (360,390,768,1280):
        for theme in ('light','dark'):
            save = args.shots if width == 390 or (width == 1280 and theme == 'light') else None
            if args.shots_only and not save:
                continue
            page = browser.new_page(viewport={'width':width, 'height':900 if width>=768 else 844},
                                    color_scheme=theme, reduced_motion='reduce',
                                    permissions=['clipboard-read','clipboard-write'])
            page.on('pageerror', lambda error:errors.append(str(error)))
            page.on('console',lambda msg:errors.append(msg.text) if msg.type=='error' else None)
            page.on('request',lambda req:errors.append(req.url) if not req.url.startswith(url) else None)
            page.on('response',lambda r:errors.append((r.status,r.url)) if r.status>=400 else None)
            page.set_default_timeout(12000)
            print(width,theme,flush=True)
            interact(page,url,theme,width,save)
            if not args.shots_only:
                page.goto(url+'#home')
                page.locator('.mod').first.wait_for()
                print(page.evaluate(WALK,modules),'routes',flush=True)
            page.close()
            assert not errors, errors[:5]
    print('OK:',len(modules),'modules; no browser errors or outside requests')


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--existing',action='store_true')
    parser.add_argument('--dist',type=Path,help='Test a dry-run export instead of building')
    parser.add_argument('--shots',type=Path)
    parser.add_argument('--shots-only',action='store_true')
    args=parser.parse_args()
    if args.shots_only and not args.shots:
        parser.error('--shots-only needs --shots DIR')
    if args.dist:
        DIST=args.dist.resolve()
    elif not args.existing:
        subprocess.run([sys.executable,ROOT/'site/build.py'],check=True)
    os.environ.setdefault('PLAYWRIGHT_BROWSERS_PATH',str(VENV/'browsers'))
    from playwright.sync_api import sync_playwright
    with tempfile.TemporaryDirectory() as root, sync_playwright() as p:
        (Path(root)/PREFIX).symlink_to(DIST,target_is_directory=True)
        with http.server.ThreadingHTTPServer(('127.0.0.1',0),functools.partial(Quiet,directory=root)) as server:
            threading.Thread(target=server.serve_forever,daemon=True).start()
            browser=p.chromium.launch(args=['--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1'])
            try:
                run(browser,f'http://127.0.0.1:{server.server_port}/{PREFIX}/',args)
            finally:
                browser.close()
                server.shutdown()
