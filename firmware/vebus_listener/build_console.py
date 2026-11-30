"""Precompress the console exactly as compiled for this PlatformIO environment."""
import gzip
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
raw.write_bytes(html)
compressed = gzip.compress(html, compresslevel=9, mtime=0)
lines = [", ".join(f"0x{b:02x}" for b in compressed[i:i+20]) for i in range(0, len(compressed), 20)]
header = "#pragma once\n#define CONSOLE_HAS_GZIP 1\nstatic const uint8_t CONSOLE_GZIP[] PROGMEM = {\n" + ",\n".join(lines) + "\n};\n"
target = out / "console_gzip.h"
if not target.exists() or target.read_bytes() != header.encode():
    target.write_bytes(header.encode())
env.Append(CPPPATH=[str(out)])
