# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Draw the pictures of README.md (docs/images/readme) in the launcher's own look.

They are made from the launcher's files (launcher/ui: the yard at night, the steel, the font) by Edge
without a window. No game is needed and nothing of a game is in them. To move the project along the
road, edit STOPS and run it again.

  pip install pillow
  python tools/dev/make_art.py [poster dock discord roadmap play hud arena crosshair online controls]
"""
import concurrent.futures
import http.server
import io
import json
import os
import re
import subprocess
import sys
import tempfile
import threading
import time

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
UI = os.path.join(ROOT, "launcher", "ui")
IMAGES = os.path.join(ROOT, "docs", "images")
OUT = os.path.join(IMAGES, "readme")
EDGE = next((p for p in (os.path.join(os.environ.get(v, ""), r"Microsoft\Edge\Application\msedge.exe")
                         for v in ("ProgramFiles(x86)", "ProgramFiles")) if os.path.exists(p)), "msedge")

# state: done / now / built (it works, more play needed) / next
STOPS = [("Foundation", "done"), ("Frame rate", "now"), ("Graphics fixes", "built"), ("Full game testing", "next"), ("Launcher", "built"),
         ("PC upgrades", "built"), ("HD textures", "built"), ("Multiplayer", "now"), ("Mods & beyond", "next")]
STATES = {"done": "Done", "now": "In progress", "built": "Works, being tested", "next": "Planned"}

# the buttons under the poster: file, word, icon (24 x 24, as in launcher/ui/app.js)
DOCK = [("features", "Features", "M12 3l2.600 5.600 6.100.700-4.500 4.200 1.200 6L12 16.500 6.600 19.500l1.200-6L3.300 9.300l6.100-.700z"),
        ("online", "Online", "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18zM3 12h18M12 3c3 3 3 15 0 18M12 3c-3 3-3 15 0 18"),
        ("install", "Install", "M12 4v11M7 10.500l5 5 5-5M4 20h16"),
        ("controls", "Controls", "M7 7h10a5 5 0 0 1 4.6 7l-1 3.2a2 2 0 0 1-3.4.7L15 15H9l-2.200 2.900a2 2 0 0 1-3.400-.7l-1-3.200A5 5 0 0 1 7 7zM8 9.500v3M6.500 11h3M16 11h.01"),
        ("report", "Report", "M12 4l9 16H3zM12 10v4M12 17h.01"),
        ("discord", "Discord", "M4 5h16v11h-8l-5 4v-4H4zM8.500 10.500h.01M12 10.500h.01M15.500 10.500h.01")]

HEAD = """<!doctype html><meta charset="utf-8"><link rel="preload" href="/oswald500.woff2" as="font" crossorigin><link rel="preload" href="/oswald700.woff2" as="font" crossorigin>
<link rel="stylesheet" href="/style.css"><style>
body{display:block;position:relative}.osw{font-family:Oswald;text-transform:uppercase}
.steel{color:transparent;background:linear-gradient(180deg,#fff 0%,#c9cfd5 45%,#8b939c 55%,#dfe3e7 100%);-webkit-background-clip:text;background-clip:text}
.bolt{position:absolute;width:12px;height:12px;border-radius:6px;background:radial-gradient(circle at 35% 30%,#c9cfd5,#4a5158 55%,#15181a);box-shadow:0 1px 2px #000}
.plate{position:absolute;inset:0;background:linear-gradient(180deg,#0000 55%,#f4611a26),#0d0f11 url(/plate.webp) 100% 0/125% 100%;border:1px solid #434950}</style>"""
# Edge takes the picture when the page has loaded, and /wait (below) holds that back for real seconds. The fires go ahead meanwhile.
AHEAD = "<script>{const ahead=()=>{for(let i=0;i<60;i++)for(const f of fires)f(20+i*.05,.05)};let n=0;const t=setInterval(()=>{ahead();if(++n>2)clearInterval(t)},300)}</script>"
BOLTS = "".join(f'<i class="bolt" style="{a}:16px;{b}:16px"></i>' for a in ("top", "bottom") for b in ("left", "right"))


def icon(d, size):
    return (f'<svg viewBox="0 0 24 24" style="width:{size}px;height:{size}px;fill:none;stroke:currentColor;stroke-width:1.9;'
            f'stroke-linecap:round;stroke-linejoin:round"><path d="{d}"/></svg>')


def poster():
    return HEAD + """<style>#bar{position:absolute;left:0;right:0;bottom:0;height:94px;display:flex;align-items:center;justify-content:center;gap:34px;font-size:23px;letter-spacing:5px;color:#d5dae0;
background:repeating-linear-gradient(180deg,#ffffff05 0 1px,#0000 1px 3px),linear-gradient(180deg,#30353a 0%,#1c2023 14%,#121416 100%);border-top:1px solid #6a727b;box-shadow:0 -10px 30px #000b,inset 0 1px 0 #ffffff26}
#bar i{width:7px;height:7px;background:#ff8a24;rotate:45deg}#t{position:absolute;left:50%;top:26px;translate:-50% 0;width:940px;height:366px;object-fit:contain;object-view-box:inset(150px 150px 90px 150px);filter:drop-shadow(0 12px 18px #000c)}</style>
<canvas id="fire"></canvas><img id="t" src="/title.webp"><div id="bar" class="osw"><span>Native PC recompilation</span><i></i><span>Bring your own game</span><i></i><span>Play online</span></div>
<script src="/fire.js"></script><script>stage.x=640;stage.y=505;stage.want=1.35;stage.now=1.35;burn_stage(document.querySelector('#fire'));kindle();</script>""" + AHEAD


def dock():
    b = "".join(f'<button{" aria-current=page" if n == "discord" else ""} style="max-width:none;flex:none;width:180px;height:88px;font-size:19px;gap:6px">{icon(d, 30)}<span>{w}</span></button>' for n, w, d in DOCK)
    return HEAD + f'<style>html,body{{background:none}}#links{{position:absolute;inset:0;gap:0;padding:0 10px;justify-content:space-between;align-items:center}}#links button[aria-current=page]{{translate:none}}</style><div id="links">{b}</div>'


def discord():
    return HEAD + f"""<div class="plate"></div>{BOLTS}<img src="/images/discord_icon.png" style="position:absolute;left:44px;top:30px;width:140px;height:140px;border-radius:26px;border:1px solid #737b84">
<div style="position:absolute;left:216px;top:36px"><div class="osw steel" style="font-size:44px;font-weight:700;letter-spacing:2px;line-height:1.3">Join the yard on Discord</div>
<div style="font-size:21px;color:#adb4bc;margin-top:8px">News, setup help, bug reports, arena designs and replays</div></div>
<div class="big" style="position:absolute;right:50px;top:60px;width:210px;min-width:0;height:80px;padding:0;display:flex;align-items:center;justify-content:center;font-size:32px">Join</div>"""


def roadmap():
    fill = {"done": "linear-gradient(180deg,#8fe0a5,#3fa35b 50%,#2c7d43)", "now": "var(--fire)", "built": "var(--steel)", "next": "linear-gradient(180deg,#434a51,#2b3035 52%,#212528)"}
    ink = {"done": "#06210e", "now": "#1a0a02", "built": "#14171a", "next": "#adb4bc"}
    cells = ""
    for i, (name, state) in enumerate(STOPS):
        glow = "box-shadow:0 0 34px #ff6e14aa;" if state == "now" else ""
        cells += (f'<div style="width:122px;text-align:center"><div class="osw" style="{glow}margin:0 auto;width:74px;height:74px;clip-path:{"none" if glow else "polygon(12px 0,calc(100% - 12px) 0,100% 12px,100% calc(100% - 12px),calc(100% - 12px) 100%,12px 100%,0 calc(100% - 12px),0 12px)"};border-radius:{"10px" if glow else 0};'
                  f'background:{fill[state]};color:{ink[state]};font-weight:700;font-size:34px;line-height:74px">{"&#10003;" if state == "done" else i}</div>'
                  f'<div class="osw" style="margin-top:18px;font-size:19px;letter-spacing:1px;line-height:1.3;color:{"#ff8a24" if state == "now" else "#eef1f4"}">{name.replace("&", "&amp;")}</div></div>')
    legend = "".join(f'<span style="display:flex;align-items:center;gap:9px"><i style="width:18px;height:18px;border-radius:3px;background:{fill[s]}"></i>{w}</span>' for s, w in STATES.items())
    return HEAD + f"""<div class="plate"></div>{BOLTS}<div class="osw steel" style="position:absolute;left:44px;top:24px;font-size:40px;font-weight:700;letter-spacing:3px">Roadmap</div>
<div style="position:absolute;right:48px;top:44px;display:flex;gap:26px;font-size:17px;color:#d5dae0">{legend}</div>
<div style="position:absolute;left:95px;right:95px;top:152px;height:12px;border-radius:6px;background:linear-gradient(180deg,#0b0d0f,#363b40);border:1px solid #4a5158"></div>
<div style="position:absolute;left:34px;right:34px;top:121px;display:flex;justify-content:space-between">{cells}</div>"""


def launcher(page):
    """The launcher itself with a pretend program behind it: a finished installation on a made-up PC."""
    with open(os.path.join(ROOT, "launcher", "version.h"), encoding="utf-8") as f:
        version = re.search(r'define SCRAPYARD_VERSION\s+"([^"]+)"', f.read()).group(1)
    state = {"settings": {"PS3_BORDERLESS": "1", "RSX_RENDER_SCALE": "2"}, "env": {}, "gpus": [{"name": "NVIDIA GeForce RTX 4060 Ti", "mb": 8188}], "installed": True, "files": True, "can_rebuild": True,
             "version": version, "shaders": 6987, "shader_bytes": 9e7, "threads": 16, "auto_jobs": 12, "cpu": "", "root": "", "server": "", "signed_in": False, "running": False, "hd": 0, "hd_bytes": 0,
             "upscalers": {"dlss": True, "fsr": True, "xess": True}, "arenas": [], "crosshairs": [], "mods": []}
    server = {"status": {"game": True, "players": 4, "version": "scrapyard " + version}, "me": {"name": "YourName", "email": "you@example.com"}, "friends": {"friends": [], "asking": [], "asked": [], "blocked": []},
              "rooms": {"rooms": [{"ip": "a", "host": n, "title": t, "map": m, "mode": 0, "players": p, "most": 8, "state": 2, "locked": False, "known": True, "place": 0} for n, t, m, p in (("Example_One", "Friday night", "suburbs", 3), ("Example_Two", "Come and play", "arena", 1))]},
              "ranking": {"rows": [], "seasons": [], "me": None}}
    if page == "online": state["settings"].update(TM_ONLINE="1", TM_ONLINE_SERVER="example", PS3_NP_ONLINE_ID="YourName"); state.update(server="example", signed_in=True)
    if page == "crosshair": state["settings"].update(TM_CROSSHAIR="My picture", TM_CROSSHAIR_SIZE="150")
    pretend = f"""<script>(()=>{{const state={json.dumps(state)},to=[];const say=d=>setTimeout(()=>to.forEach(f=>f({{data:d}})));
const view={{addEventListener:(n,f)=>to.push(f),postMessage(m){{const [id,what,arg]=m.split('\\x1f');const said={{state,invited:''}},server={json.dumps(server)};
if(what==='crosshairs'&&'{page}'==='crosshair')return fetch('/images/discord_icon.png').then(r=>r.blob()).then(aim_picture).then(d=>say({{id:+id,ok:[{{name:'My picture',text:aim_code(d)}}]}}));
if(what==='online')return say({{id:+id,ok:{{ok:server[arg]??{{}}}}}});if(what==='pings')return say({{id:+id,ok:{{}}}});what in said?say({{id:+id,ok:said[what]}}):what==='set'?say({{id:+id,ok:true}}):say({{id:+id,ok:[]}})}}}};
if(window.chrome)Object.defineProperty(chrome,'webview',{{value:view}});else window.chrome={{webview:view}};}})()</script>"""
    # the crosshairs are further down the page HUD
    look = "setInterval(()=>{const v=document.querySelectorAll('canvas.view')[1];if(v)v.closest('.card').scrollIntoView({block:'start',behavior:'instant'})},200)" if page == "crosshair" else ""
    with open(os.path.join(UI, "index.html"), encoding="utf-8") as f:
        html = f.read()
    html = re.sub(r'<meta http-equiv="Content-Security-Policy"[^>]*>', "", html).replace('<script src="fire.js">', pretend + '<script src="fire.js">', 1)
    return html.replace("</body>", f"<style>#toasts{{display:none}}</style><script>page='{"hud" if page == "crosshair" else page}';{look}</script>{AHEAD}</body>")


# name: (page, width, height, scale)
PICTURES = {"poster": (poster, 1280, 720, 1.5), "dock": (dock, 1200, 120, 2), "discord": (discord, 1280, 200, 1.5), "roadmap": (roadmap, 1280, 310, 1.5),
            "play": (lambda: launcher("play"), 1280, 720, 1.5), "hud": (lambda: launcher("hud"), 1280, 720, 1.5), "arena": (lambda: launcher("arena"), 1280, 720, 1.5),
            "crosshair": (lambda: launcher("crosshair"), 1280, 720, 1.5), "online": (lambda: launcher("online"), 1280, 720, 1.5), "controls": (lambda: launcher("controls"), 1280, 720, 1.5)}


class Server(http.server.ThreadingHTTPServer):
    request_queue_size = 128     # with the usual 5 some requests are refused, and a picture lacks its style or script


class Serve(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        path = self.path.split("?")[0].lstrip("/")
        if path == "wait":
            time.sleep(2.5)
            data, kind = b"", "image/png"
        elif path in PICTURES:
            data, kind = (PICTURES[path][0]() + '<img src="/wait" alt="" style="position:absolute;width:0;height:0">').encode(), "text/html; charset=utf-8"
        else:
            folder, name = (IMAGES, path[7:]) if path.startswith("images/") else (UI, path)
            file = os.path.join(folder, os.path.basename(name))
            if not name or not os.path.isfile(file):
                return self.send_error(404)
            with open(file, "rb") as f:
                data = f.read()
            kind = {".js": "text/javascript", ".css": "text/css", ".webp": "image/webp", ".png": "image/png", ".woff2": "font/woff2"}.get(os.path.splitext(file)[1], "text/plain")
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *a):
        pass


def shoot(name, port, profile, png):
    _, w, h, scale = PICTURES[name]
    subprocess.run([EDGE, "--headless=new", f"--user-data-dir={profile}", "--no-first-run", "--hide-scrollbars", "--default-background-color=00000000", f"--force-device-scale-factor={scale}",
                    f"--window-size={w},{h}", f"--screenshot={png}", f"http://127.0.0.1:{port}/{name}"], check=True, timeout=15, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def draw(name, port, work):
    png = os.path.join(work, name + ".png")
    for left in (2, 1, 0):      # Edge without a window hangs or draws nothing now and then
        try:
            shoot(name, port, os.path.join(work, f"{name}{left}"), png)
        except subprocess.SubprocessError:
            pass
        if os.path.exists(png):
            break
        if not left:
            raise SystemExit(f"Edge gave no picture of {name}.")
    img = Image.open(png)
    if name == "dock":      # one file for each button, so that each can be a link
        step = img.width / len(DOCK)
        parts = [("badge_" + n, img.crop((round(i * step), 0, round((i + 1) * step), img.height))) for i, (n, _, _) in enumerate(DOCK)]
    else:
        parts = [(name if name in ("poster", "discord", "roadmap") else "launcher_" + name, img.convert("RGB"))]
    for n, part in parts:
        data = io.BytesIO()
        part.save(data, "WEBP", quality=88, method=6)
        with open(os.path.join(OUT, n + ".webp"), "wb") as f:
            f.write(data.getvalue())
        print(n, part.size, len(data.getvalue()), "bytes")


def main():
    names = sys.argv[1:] or list(PICTURES)
    os.makedirs(OUT, exist_ok=True)
    server = Server(("127.0.0.1", 0), Serve)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as work, concurrent.futures.ThreadPoolExecutor(3) as pool:
        list(pool.map(lambda n: draw(n, server.server_port, work), names))


if __name__ == "__main__":
    main()
