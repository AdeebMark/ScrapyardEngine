# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Draw the pictures of README.md (docs/images/readme) in the launcher's own look.

They are made from the launcher's files (launcher/ui: the grey towers in the ash, the red, the font) and the logo (make_logo.py) by Edge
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
STOPS = [("Foundation", "done"), ("Frame rate", "done"), ("Graphics fixes", "done"), ("Launcher", "done"), ("PC upgrades", "done"), ("HD textures", "done"), ("Multiplayer", "done"), ("Mods & beyond", "done"),
         ("Full game testing", "now"), ("DLC", "now"), ("Other platforms", "next")]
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
.plate{position:absolute;inset:0;background:radial-gradient(90% 130% at 100% 110%,#7d0b12 0%,#3f070b 45%,#3f070b00 100%),linear-gradient(180deg,#232326,#121214);border-bottom:4px solid #a90f18}</style>"""
# Edge takes the picture when the page has loaded, and /wait (below) holds that back for real seconds. The embers go ahead meanwhile.
AHEAD = "<script>{const ahead=()=>{for(let i=0;i<60;i++)for(const f of fires)f(20+i*.05,.05)};let n=0;const t=setInterval(()=>{ahead();if(++n>2)clearInterval(t)},300)}</script>"


def icon(d, size):
    return (f'<svg viewBox="0 0 24 24" style="width:{size}px;height:{size}px;fill:none;stroke:currentColor;stroke-width:1.9;'
            f'stroke-linecap:round;stroke-linejoin:round"><path d="{d}"/></svg>')


def poster():
    return HEAD + """<style>#bar{position:absolute;z-index:4;left:0;right:0;bottom:0;height:88px;display:flex;align-items:center;justify-content:center;gap:34px;font-size:23px;letter-spacing:5px;color:#efe8df;
background:radial-gradient(60% 200% at 50% 120%,#7d0b12 0%,#3f070b 45%,#3f070b00 100%),linear-gradient(180deg,#1d1d20,#121214);border-top:4px solid #a90f18}
#bar i{width:8px;height:8px;background:#d3202a;rotate:45deg}#t{position:absolute;z-index:2;left:50%;top:14px;translate:-50% 0;height:600px;filter:drop-shadow(0 10px 14px #1d151266)}</style>
<canvas id="city"></canvas><canvas id="embers"></canvas><img id="t" src="/art_logo.webp"><div id="bar" class="osw"><span>Native PC recompilation</span><i></i><span>Bring your own game</span><i></i><span>Play online</span></div>
<script src="/fire.js"></script><script>draw_city(document.querySelector('#city'));burn_air(document.querySelector('#embers'));kindle();</script>""" + AHEAD


def dock():
    b = "".join(f'<div class="osw" style="width:188px;height:92px;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:7px;font-size:19px;font-weight:500;letter-spacing:1.2px;color:#fff;'
                f'background:{"var(--fire)" if n == "discord" else "linear-gradient(180deg,#2b2b2f,#121214)"};border-bottom:4px solid {"#6e070d" if n == "discord" else "#a90f18"};clip-path:polygon(14px 0,100% 0,100% calc(100% - 14px),calc(100% - 14px) 100%,0 100%,0 14px)">{icon(d, 30)}<span>{w}</span></div>' for n, w, d in DOCK)
    return HEAD + f'<style>html,body{{background:none}}</style><div style="position:absolute;inset:0;display:flex;padding:0 6px;justify-content:space-between;align-items:center">{b}</div>'


def discord():
    return HEAD + """<div class="plate"></div><img src="/images/discord_icon.png" style="position:absolute;left:44px;top:28px;width:140px;height:140px;border-radius:26px">
<div style="position:absolute;left:216px;top:36px"><div class="osw" style="font-size:44px;font-weight:700;letter-spacing:2px;line-height:1.3;color:#fff">Join the yard on Discord</div>
<div style="font-size:21px;color:#cfc9c6;margin-top:8px">News, setup help, bug reports, arena designs and replays</div></div>
<div class="osw" style="position:absolute;right:50px;top:58px;width:210px;height:80px;display:flex;align-items:center;justify-content:center;font-size:32px;font-weight:700;letter-spacing:2px;color:#fff;background:var(--fire);clip-path:polygon(16px 0,100% 0,100% calc(100% - 16px),calc(100% - 16px) 100%,0 100%,0 16px)">Join</div>"""


def roadmap():
    fill = {"done": "linear-gradient(180deg,#4fae6b,#2c7d43)", "now": "var(--fire)", "built": "linear-gradient(180deg,#fffaf0,#d6cab8)", "next": "#3a3a3f"}
    ink = {"done": "#fff", "now": "#fff", "built": "#17171a", "next": "#b9b3ae"}
    cells = ""
    for i, (name, state) in enumerate(STOPS):
        glow = "box-shadow:0 0 30px #d3202aaa;" if state == "now" else ""
        cells += (f'<div style="width:106px;text-align:center"><div class="osw" style="{glow}margin:0 auto;width:74px;height:74px;clip-path:{"none" if glow else "polygon(12px 0,calc(100% - 12px) 0,100% 12px,100% calc(100% - 12px),calc(100% - 12px) 100%,12px 100%,0 calc(100% - 12px),0 12px)"};border-radius:{"10px" if glow else 0};'
                  f'background:{fill[state]};color:{ink[state]};font-weight:700;font-size:34px;line-height:74px">{"&#10003;" if state == "done" else i}</div>'
                  f'<div class="osw" style="margin-top:18px;font-size:18px;letter-spacing:.6px;line-height:1.3;color:{"#ff6b66" if state == "now" else "#f2ece4"}">{name.replace("&", "&amp;")}</div></div>')
    legend = "".join(f'<span style="display:flex;align-items:center;gap:9px"><i style="width:18px;height:18px;border-radius:3px;background:{fill[s]}"></i>{w}</span>' for s, w in STATES.items() if any(s == x for _, x in STOPS))
    return HEAD + f"""<div class="plate"></div><div class="osw" style="color:#fff;position:absolute;left:44px;top:24px;font-size:40px;font-weight:700;letter-spacing:3px">Roadmap</div>
<div style="position:absolute;right:48px;top:44px;display:flex;gap:26px;font-size:17px;color:#e6dfd6">{legend}</div>
<div style="position:absolute;left:95px;right:95px;top:152px;height:12px;border-radius:6px;background:#0b0b0c;border:1px solid #4d4745"></div>
<div style="position:absolute;left:34px;right:34px;top:121px;display:flex;justify-content:space-between">{cells}</div>"""


def launcher(page):
    """The launcher itself with a pretend program behind it: a finished installation on a made-up PC."""
    with open(os.path.join(ROOT, "launcher", "version.h"), encoding="utf-8") as f:
        version = re.search(r'define SCRAPYARD_VERSION\s+"([^"]+)"', f.read()).group(1)
    state = {"settings": {"PS3_BORDERLESS": "1", "RSX_RENDER_SCALE": "2"}, "env": {}, "gpus": [{"name": "NVIDIA GeForce RTX 4060 Ti", "mb": 8188}], "installed": True, "files": True, "can_rebuild": True,
             "version": version, "shaders": 6987, "shader_bytes": 9e7, "threads": 16, "auto_jobs": 12, "cpu": "", "root": "", "server": "", "signed_in": False, "running": False, "hd": 0, "hd_bytes": 0,
             "upscalers": {"dlss": True, "fsr": True, "xess": True}, "upscalers_vulkan": {"dlss": True, "fsr": True, "xess": True}, "arenas": [], "crosshairs": [], "mods": [], "vehicles": ["trapper", "spectre", "crazy8", "brimston", "manslaug", "axel"]}
    server = {"status": {"game": True, "players": 4, "version": "scrapyard " + version}, "me": {"name": "YourName", "email": "you@example.com"}, "friends": {"friends": [], "asking": [], "asked": [], "blocked": []},
              "rooms": {"rooms": [{"ip": "a", "host": n, "title": t, "map": m, "mode": 0, "players": p, "most": 8, "state": 2, "locked": False, "known": True, "place": 0} for n, t, m, p in (("Example_One", "Friday night", "suburbs", 3), ("Example_Two", "Come and play", "arena", 1))]},
              "ranking": {"rows": [], "seasons": [], "me": None}}
    if page == "online": state["settings"].update(TM_ONLINE="1", TM_ONLINE_SERVER="example", PS3_NP_ONLINE_ID="YourName"); state.update(server="example", signed_in=True)
    if page == "crosshair": state["settings"].update(TM_CROSSHAIR="My picture", TM_CROSSHAIR_SIZE="150")
    pretend = f"""<script>(()=>{{const state={json.dumps(state)},to=[];const say=d=>setTimeout(()=>to.forEach(f=>f({{data:d}})));
const view={{addEventListener:(n,f)=>to.push(f),postMessage(m){{const [id,what,arg]=m.split('\\x1f');const said={{state,made_report:null,invited:'',profiles:{{list:[]}}}},server={json.dumps(server)};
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
            folder, name = (IMAGES, path[7:]) if path.startswith("images/") else (os.path.dirname(os.path.abspath(__file__)), path) if path.startswith("art_") else (UI, path)     # art_logo.webp: the logo, from make_logo.py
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
