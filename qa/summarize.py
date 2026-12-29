#!/usr/bin/env python3
"""Refresh the site's public evidence note. RESULTS.md is a historical report."""
import json
from pathlib import Path

qa = Path(__file__).resolve().parent


def read(path):
    return json.loads((qa / path).read_text())


def summary():
    baseline = read('bench/baseline.json')
    modules = baseline['modules']
    passed = sum(record['plain']['passed'] is True for record in modules.values())
    bench = read('bench/m10.json')
    gate = read('gates/m10.json')
    evidence = {c['check'] for c in gate['checks'] if c['ok']}
    if not (gate['passed'] and gate['gate'] == 'ready' and gate['source'] == bench['source']
            and bench['verdict'] == 'wired checks deferred'
            and {'student luna: lab passed', 'student haiku: lab passed',
                 'student luna: quiz 10 of 12 or better', 'student haiku: quiz 10 of 12 or better',
                 'the visuals passed in a browser, as they are now'} <= evidence):
        raise ValueError('Module 10 evidence changed; review the public note.')
    return {'html': (
        '<h2>How the course was tested</h2>'
        f'<p><strong>Software baseline.</strong> On {baseline["when"]}, the plain tests passed for '
        f'{passed} of {len(modules)} modules on an unwired Raspberry Pi 4B. That run included '
        'code for modules not yet on this site. It was a snapshot, not a review of every lesson.</p>'
        '<p><strong>Module 10.</strong> Two AI readers passed the lab and each scored at least '
        '10 out of 12 on the quiz. That tells us what the models could do, not how quickly a person '
        'will learn. The visuals were checked in a browser. On the unwired Pi, the solution passed '
        'both plain tests and a second run with memory checks enabled. Only the tests ran, with '
        'simulated hardware.</p>'
        f'<p><strong>Wired-board checks: waiting.</strong> Module 10 alone has {len(bench["not_checked"])} '
        'checks waiting, including the doorbell’s LED flash. “Expected on the Pi” is a prediction, '
        'not an observation.</p>')}


if __name__ == '__main__':
    (qa / 'summary.json').write_text(json.dumps(summary(), ensure_ascii=False, indent=2) + '\n')
