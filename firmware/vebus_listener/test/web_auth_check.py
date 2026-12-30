"""Build and run web_auth_test.cpp against the real web, auth, MCP and MQTT sources.

    python firmware/vebus_listener/test/web_auth_check.py
    python firmware/vebus_listener/test/web_auth_check.py --installer

Uses PlatformIO's MinGW g++ and cJSON (override with CXX, CJSON_C and CJSON_INCLUDE). Anything those
sources need from the rest of the firmware becomes a stub that reports "handler ran" to the test.
"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC = HERE.parent / "src"
STUBS = HERE / "web_stubs"
PACKAGES = Path(os.environ.get("PLATFORMIO_CORE_DIR") or Path.home() / ".platformio") / "packages"
CXX = os.environ.get("CXX") or str(PACKAGES / "toolchain-gccmingw32/bin/g++.exe")
CJSON_INCLUDE = os.environ.get("CJSON_INCLUDE") or str(
    PACKAGES / "framework-arduinoespressif32/tools/sdk/esp32s3/include/json/cJSON")
CJSON_C = os.environ.get("CJSON_C") or str(PACKAGES / "framework-espidf/components/json/cJSON/cJSON.c")

SOURCES = ("web.cpp", "console_auth.cpp", "mcp_server.cpp", "mqtt_link.cpp", "ha_mqtt.cpp",
           "victron_telemetry.cpp", "factory_data.cpp", "security_log.cpp",
           "radio_guard.cpp")
MODES = ("remember", "qr-setup", "ap-fault:ap-config-open", "ap-fault:ap-key-ignored", "ap-fault:ap-width-ignored", "ap-fault:ap-country-ignored", "lifecycle", "planted-token", "existing-password", "no-wifi", "radio-fails", "product-new", "product-saved-unclaimed", "product-configured",
           "discovery", "radio-restart", "fault:width-fails", "fault:width-ignored", "fault:width-reverts", "fault:width-unreadable",
         "fault:power-ignored", "fault:country-fails", "fault:start-fails")
# SDK header names that the stubs answer.
HEADERS = {
    "host.h": ("pgmspace.h", "Preferences.h", "esp_attr.h"),
    "platform.h": ("Arduino.h", "WiFi.h", "ESPmDNS.h", "mdns.h", "ping/ping_sock.h", "esp_system.h", "esp_heap_caps.h",
                   "esp_wifi.h", "esp_timer.h", "esp_mac.h", "esp_random.h", "esp_err.h", "mqtt_client.h",
                   "mbedtls/md.h", "mbedtls/pkcs5.h", "mbedtls/base64.h", "freertos/FreeRTOS.h", "freertos/queue.h",
                   "esp_partition.h", "nvs_flash.h"),
}


def binutil(name):
    return Path(CXX).with_name(name + (".exe" if CXX.endswith(".exe") else ""))


def run(command, text_in=""):
    env = dict(os.environ, PATH=str(Path(CXX).parent) + os.pathsep + os.environ.get("PATH", ""))
    return subprocess.run([str(part) for part in command], env=env, input=text_in, capture_output=True, text=True,
                          encoding="utf-8", errors="replace")


def must(command, text_in=""):
    result = run(command, text_in)
    if result.returncode:
        sys.exit(result.stdout + result.stderr)
    return result.stdout


def stub_missing(objects, link_errors, out):
    """A stub for each symbol the linker missed, under the mangled name the objects use."""
    table = [line.split() for line in must([binutil("nm"), *objects]).splitlines()]
    defined = {row[2] for row in table if len(row) == 3 and row[1] != "U"}
    wanted = sorted({row[1] for row in table if len(row) == 2 and row[0] == "U"} - defined)
    readable = must([binutil("c++filt")], "\n".join(wanted) + "\n").splitlines()
    named = set(re.findall(r"undefined reference to [`'](.+?)'", link_errors))
    missing = [symbol for symbol, plain in zip(wanted, readable)
               if named & {symbol, symbol[1:], plain.strip(), plain.strip().lstrip("_")}]
    if not missing:
        sys.exit(link_errors)
    lines = []
    for number, symbol in enumerate(missing):
        lines += [".data", f"stub_name_{number}:", f'.asciz "{symbol}"',
                  ".text", f".globl {symbol}", f"{symbol}:",
                  f"movl $stub_name_{number}, _harness_stub", "jmp _harness_unexpected"]
    out.write_text("\n".join(lines) + "\n", encoding="ascii")
    return out


def main():
    with tempfile.TemporaryDirectory(prefix="web-auth-") as temp:
        build = Path(temp)
        shims = build / "sdk"
        for target, names in HEADERS.items():
            for name in names:
                path = shims / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(f'#pragma once\n#include "{target}"\n', encoding="utf-8")
        # A quoted include looks beside web.cpp first, so refuse to run next to real credentials.
        (shims / "wifi_secrets.h").write_text("#pragma once\n", encoding="utf-8")
        if (SRC / "wifi_secrets.h").exists():
            sys.exit("src/wifi_secrets.h exists; run this test from a checkout without credentials")

        flags = ["-std=gnu++14", "-O0", "-I", shims, "-I", HERE.parent / "lib/mdns_patched/src", "-I", STUBS, "-I", SRC, "-I", CJSON_INCLUDE,
                 "-include", STUBS / "platform.h"]
        installer = "--installer" in sys.argv
        if installer:
            flags.extend(["-DBRAIN_ZERO_BLE", "-DBRAIN_ZERO_INSTALLER"])
        objects = []
        clock = build / "auth_clock.h"
        clock.write_text('#include <time.h>\nextern time_t auth_utc;\n#define time(ptr) (auth_utc)\n')
        for source in [Path(os.environ["RADIO_GUARD_SOURCE"]) if name == "radio_guard.cpp" and os.environ.get("RADIO_GUARD_SOURCE") else SRC / name for name in SOURCES] + [HERE / "web_auth_test.cpp"]:
            objects.append(build / (source.stem + ".o"))
            clock_flags = ["-include", clock] if source.name == "console_auth.cpp" else []
            must([CXX, *flags, *clock_flags, "-c", source, "-o", objects[-1]])
        objects.append(build / "cjson.o")
        must([CXX, "-x", "c", "-std=gnu99", "-I", CJSON_INCLUDE, "-c", CJSON_C, "-o", objects[-1]])

        binary = build / "web_auth_test.exe"
        link = run([CXX, *objects, "-o", binary])
        if link.returncode:
            must([CXX, *objects, stub_missing(objects, link.stderr, build / "stubs.s"), "-o", binary])

        failed = 0
        for mode in (("invite-legacy", "invite-labelled") if installer else MODES):
            result = run([binary, mode])
            lines = result.stdout.splitlines()
            shown = [line for line in lines if line.startswith("FAIL")]
            for line in shown[:30]:
                print(line)
            if len(shown) > 30:
                print(f"... and {len(shown) - 30} more")
            for line in lines:
                if not line.startswith("FAIL"):
                    print(line)
            if result.returncode:
                failed += 1
                if result.returncode != 1:
                    print(f"{mode}: exit {result.returncode} {result.stderr}")
        return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
