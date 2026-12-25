import pathlib, sys, functools, threading, http.server
DIST = str(pathlib.Path(__file__).resolve().parent / "dist")
from playwright.sync_api import sync_playwright
h = functools.partial(http.server.SimpleHTTPRequestHandler, directory=DIST); h.log_message = lambda *a: None
class H(http.server.SimpleHTTPRequestHandler):
    def __init__(s, *a, **k): super().__init__(*a, directory=DIST, **k)
    def log_message(s, *a): pass
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H); threading.Thread(target=srv.serve_forever, daemon=True).start()
with sync_playwright() as p:
    b = p.chromium.launch(executable_path="/usr/bin/google-chrome", args=["--no-sandbox"])
    for spec in sys.argv[1:]:
        name, hash_, w, ht, dark = spec.split(","); pg = b.new_page(viewport={"width": int(w), "height": int(ht)}, color_scheme="dark" if dark == "1" else "light")
        errs = []; pg.on("pageerror", lambda e: errs.append(str(e))); pg.goto(f"http://127.0.0.1:{srv.server_port}/index.html#{hash_}", wait_until="load"); pg.wait_for_timeout(900)
        print(name, "scrollW", pg.evaluate("document.documentElement.scrollWidth"), errs); pg.screenshot(path=f"/tmp/{name}.jpg", type="jpeg", quality=70); pg.close()
