"""Precompress the console exactly as compiled for this PlatformIO environment."""
import base64
import gzip
import re
from pathlib import Path
import subprocess

Import("env")

src = Path(env.subst("$PROJECT_SRC_DIR"))
out = Path(env.subst("$BUILD_DIR")) / "console"
out.mkdir(parents=True, exist_ok=True)
toolchain = Path(env.PioPlatform().get_package_dir("toolchain-xtensa-esp32s3")) / "bin"
prefix = str(toolchain / "xtensa-esp32s3-elf-")
flags = env.ParseFlags(env.GetProjectOption("build_flags"))["CPPDEFINES"]
defines = ["-D" + (item if isinstance(item, str) else "=".join(map(str, item))) for item in flags]
framework = Path(env.PioPlatform().get_package_dir("framework-arduinoespressif32"))
source = b'''#ifdef BRAIN_ZERO_BLE
#include "language_assets_ble.h"
#else
#include "language_assets.h"
#endif
#include "site_nav.h"
extern const char html[] __attribute__((section(".console"))) =
#include "console_document.inc"
;
'''
obj = out / "console.o"
raw = out / "console.html"
subprocess.run([prefix+"g++", "-Os", "-x", "c++", "-c", "-", "-o", str(obj), "-I", str(src), "-I", str(framework/"cores"/"esp32"), *defines],
               input=source, check=True)
subprocess.run([prefix+"objcopy", "-O", "binary", "-j", ".console", str(obj), str(raw)], check=True)
html = raw.read_bytes()
assert html.endswith(b"\0")
html = html[:-1]
# WebKit can request all the head assets while this single-client controller is
# still writing the document. Keep the initial response self-contained and put
# optional scripts after the views, so they cannot block the first render.
brand = (src / "brand_assets.h").read_bytes()
def brand_asset(name):
    match = re.search(rb"\b" + name + rb'\[\] PROGMEM = R"BRAND\((.*?)\)BRAND";', brand, re.S)
    if not match:
        raise ValueError(f"Missing compiled brand asset {name!r}")
    return match[1]

def replace_once(original, replacement):
    global html
    if html.count(original) != 1:
        raise ValueError(f"Expected one console asset reference: {original!r}")
    html = html.replace(original, replacement, 1)

replace_once(b'<link rel="stylesheet" href="/brand/brand.css">', b"<style>"+brand_asset(b"BRAND_CSS")+b"</style>")
for filename, symbol in ((b"brain-zero.svg", b"BRAND_LOGO"), (b"brain-zero-dark.svg", b"BRAND_LOGO_DARK"),
                         (b"brain-zero-icon.svg", b"BRAND_ICON")):
    replace_once(b"/brand/"+filename, b"data:image/svg+xml;base64,"+base64.b64encode(brand_asset(symbol)))
scripts = [b"<script src='/ui/language.js' defer></script>"]
nearby = b"<script src='/ui/nearby.js'></script>"
if nearby in html:
    scripts.append(nearby)
for script in scripts:
    replace_once(script, b"")
replace_once(b"</body>", b"".join(scripts)+b"</body>")
raw.write_bytes(html)
literal = b'R"BZCONSOLE(' + html + b')BZCONSOLE"'
assert b')BZCONSOLE"' not in html
bundle = out / "console_bundle.inc"
if not bundle.exists() or bundle.read_bytes() != literal:
    bundle.write_bytes(literal)
compressed = gzip.compress(html, compresslevel=9, mtime=0)
lines = [", ".join(f"0x{b:02x}" for b in compressed[i:i+20]) for i in range(0, len(compressed), 20)]
header = "#pragma once\n#define CONSOLE_HAS_GZIP 1\nstatic const uint8_t CONSOLE_GZIP[] PROGMEM = {\n" + ",\n".join(lines) + "\n};\n"
target = out / "console_gzip.h"
if not target.exists() or target.read_bytes() != header.encode():
    target.write_bytes(header.encode())
# The editor ships precompressed so a regular firmware build needs no Node.
# Reject stale generated assets, including changes to the field definitions.
import hashlib

editor = src.parent / "editor"
payload = (editor / "editor.html.gz").read_bytes()
digest = hashlib.sha256()
for name in [editor / "build.mjs", editor / "index.html", editor / "editor.mjs",
             *sorted((editor / "core").glob("*.mjs"), key=lambda p: p.name)]:
    digest.update(name.read_text(encoding="utf-8").encode("utf-8"))
digest.update(payload)
if digest.hexdigest() != (editor / "editor.sha256").read_text().strip():
    raise ValueError("Stale settings editor. Run npm ci and npm run build in firmware/vebus_listener/editor.")
rows = [",".join(str(b) for b in payload[i:i+32]) for i in range(0, len(payload), 32)]
header = "static const uint8_t VC_EDITOR_GZ[] PROGMEM = {\n" + ",\n".join(rows) + "\n};\n"
target = out / "vc_editor_gzip.h"
if not target.exists() or target.read_bytes() != header.encode():
    target.write_bytes(header.encode())
env.Append(CPPPATH=[str(out)])
