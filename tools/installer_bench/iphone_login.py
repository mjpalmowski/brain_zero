"""Exercise the firmware login form and native return button on an inspectable TestFlight iPhone."""
import argparse
import asyncio
import hmac
import ipaddress
import json
import secrets
import subprocess
import sys
import threading
from http.cookies import SimpleCookie
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

from elftools.elf.elffile import ELFFile

from iphone import control_center, find, screen_labels
from ios_webview import DashboardInspector


def firmware_assets(image):
    names = {"/login": ("LOGIN_HTML", "text/html"), "/ui/language.js": ("UI_LANGUAGE_en", "text/javascript"),
             "/ui/settings.css": ("DEVICE_CSS", "text/css"), "/brand/brand.css": ("BRAND_CSS", "text/css"),
             "/brand/brain-zero-icon.svg": ("BRAND_ICON", "image/svg+xml")}
    with image.open("rb") as file:
        elf = ELFFile(file)
        symbols = elf.get_section_by_name(".symtab")
        assets = {}
        for path, (name, kind) in names.items():
            symbol, = symbols.get_symbol_by_name(f"_ZL{len(name)}{name}")
            section = elf.get_section(symbol["st_shndx"])
            offset = symbol["st_value"] - section["sh_addr"]
            data = section.data()[offset:offset + symbol["st_size"]].removesuffix(b"\0")
            assets[path] = (kind, data)
    return assets


def controller(bind, assets, target):
    password = secrets.token_hex(10)
    token = secrets.token_hex(32)
    requests = []
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def reply(self, status, body=b"", kind="text/plain", headers=()):
            self.send_response(status)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            for name, value in headers:
                self.send_header(name, value)
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            path = urlsplit(self.path).path
            if path in assets:
                kind, data = assets[path]
                # Identify a retained credential browsing context without changing the login handler.
                if path == "/login":
                    data = data.replace(b"</head>", b'<script>window.name="credential-view"</script></head>', 1)
                self.reply(200, data, kind)
                return
            cookies = SimpleCookie(self.headers.get("Cookie", ""))
            if path not in ("/", "/ess", "/paint"):
                self.reply(404)
            elif "bz_session" not in cookies or not hmac.compare_digest(cookies["bz_session"].value, token):
                self.reply(303, headers=[("Location", "/login" if target == "/" else "/login?next=/ess")])
            elif path == "/paint":
                requests.append(("paint", self.path))
                self.reply(200)
            else:
                requests.append(("open", path))
                self.reply(200, b'''<meta name="viewport" content="width=device-width,initial-scale=1">
<h1>Bench Dashboard ready</h1><script>
requestAnimationFrame(()=>fetch("/paint?fresh="+(window.name!=="credential-view")));
</script>''', "text/html")

        def do_POST(self):
            if self.path != "/login":
                self.reply(404)
                return
            params = parse_qs(self.rfile.read(int(self.headers["Content-Length"])).decode())
            accepted = hmac.compare_digest(params.get("password", [""])[0], password)
            requests.append(("login", accepted))
            if accepted:
                self.reply(200, b'{"ok":true}', "application/json",
                           [("Set-Cookie", f"bz_session={token}; Path=/; HttpOnly; SameSite=Strict")])
            else:
                self.reply(401, b'{"ok":false,"error":"Incorrect password"}', "application/json")

    server = ThreadingHTTPServer((bind, 0), Handler)
    return server, password, requests


async def see(device, label, timeout=20):
    async with asyncio.timeout(timeout):
        while True:
            _, rows = await screen_labels(device)
            if label.casefold() in " ".join(row.text for row in rows).casefold():
                return
            await asyncio.sleep(.2)


async def run(args):
    if not ipaddress.IPv4Address(args.bind).is_private:
        raise ValueError("Use the bench computer's private WLAN address")
    assets = firmware_assets(args.firmware)
    phone = DashboardInspector(args.port)
    hid = [sys.executable, "-m", "pymobiledevice3", "developer", "core-device", "universal-hid-service"]
    usb = ["--userspace", "--udid", args.device]

    async def tap(label, offset=0):
        async with asyncio.timeout(12):
            while True:
                try:
                    x, y = await control_center(args.device, label)
                    break
                except RuntimeError:
                    await asyncio.sleep(.2)
        subprocess.run(hid + ["tap", *usb, str(round(x*65535)), str(round((y+offset)*65535))], capture_output=True, check=True)

    async def submit(value, focus=True):
        # Tap inside the input below its label, then submit through the keyboard.
        if focus:
            await tap("Password", offset=.04)
        result = subprocess.run(hid + ["type", *usb, "--", value + "\n"], capture_output=True)
        if result.returncode:
            raise RuntimeError("Could not enter the disposable test password")

    try:
        for target in ("/", "/ess"):
            server, password, events = controller(args.bind, assets, target)
            with server:
                threading.Thread(target=server.serve_forever, daemon=True).start()
                try:
                    origin = "http://%s:%d/" % server.server_address
                    phone.js("window.Capacitor.Plugins.S3Dashboard.open({url:"+json.dumps(origin)+",name:'Login bench'});true")
                    await asyncio.wait_for(find(args.device, r"Switch controller, Login bench, .*", 15), 20)
                    await see(args.device, "Remote Console")
                    if target == "/":
                        await submit("wrong-bench-password")
                        async with asyncio.timeout(10):
                            while ("login", False) not in events:
                                await asyncio.sleep(.1)
                        await asyncio.wait_for(find(args.device, r".*Incorrect password.*", 14), 18)
                    # The firmware clears and refocuses the field after rejection.
                    await submit(password, focus=target != "/")
                    await see(args.device, "Bench Dashboard ready", 30)
                    expected = ([("login", False)] if target == "/" else []) + [
                        ("login", True), ("open", target), ("paint", "/paint?fresh=true")]
                    if events != expected:
                        raise AssertionError(f"Unexpected authenticated navigation sequence: {events!r}")
                    await tap("Back to app")
                    await asyncio.wait_for(find(args.device, r".*Set up brain_zero.*", 15), 20)
                    print(f"PASS {target}: authenticated page visible without Home, Back to app returned to workspace.", flush=True)
                except BaseException:
                    print(f"Fixture events for {target}: {events!r}", flush=True)
                    raise
                finally:
                    server.shutdown()
    finally:
        phone.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device", required=True)
    parser.add_argument("--port", type=int, default=19223)
    parser.add_argument("--bind", required=True)
    parser.add_argument("--firmware", required=True, type=Path)
    asyncio.run(run(parser.parse_args()))
