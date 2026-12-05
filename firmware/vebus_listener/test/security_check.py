"""Regression tests for the security and radio fixes the conformity assessment relies on.

    python firmware/vebus_listener/test/security_check.py
    python firmware/vebus_listener/test/security_check.py --vendor   # the unpatched originals: must fail

Covers the HTTP parser (published exploits and fuzzing), mDNS name decompression, the local-network
rule, the radio limits, and that vulnerable library functions stay unused.
"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
FW = HERE.parent
SRC = FW / "src"
PACKAGES = Path(os.environ.get("PLATFORMIO_CORE_DIR") or Path.home() / ".platformio") / "packages"
ARDUINO = PACKAGES / "framework-arduinoespressif32"
CXX = os.environ.get("CXX") or str(PACKAGES / "toolchain-gccmingw32/bin/g++.exe")
ENV = dict(os.environ, PATH=str(Path(CXX).parent) + os.pathsep + os.environ.get("PATH", ""))

MDNS_TEST = r'''
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <vector>
#define MDNS_DEFAULT_DOMAIN "local"
#define MDNS_SUB_STR "_sub"
typedef struct { char host[64], service[64], proto[64], domain[64]; uint8_t parts, sub; bool invalid; } mdns_name_t;
static size_t strlcat(char *d, const char *s, size_t n) {
    size_t at = strlen(d);
    while (at + 1 < n && *s) d[at++] = *s++;
    d[at] = 0;
    return at;
}
@FUNCTION@
static bool chain(unsigned pointers) {
    std::vector<uint8_t> p = {1, 'a', 0};
    unsigned target = 0;
    for (unsigned i = 0; i < pointers; ++i) {
        const unsigned here = unsigned(p.size());
        p.push_back(uint8_t(0xC0 | target >> 8));
        p.push_back(uint8_t(target));
        target = here;
    }
    mdns_name_t name = {};
    char buf[65];
    return _mdns_read_fqdn(p.data(), p.data() + target, &name, buf, p.size()) != NULL;
}
int main() {
    unsigned failed = 0;
    if (!chain(1) || !chain(16)) { puts("FAIL mdns: normal compression must work"); ++failed; }
    if (chain(17) || chain(700)) { puts("FAIL CVE-2026-64860: deep compression chains must be refused"); ++failed; }
    uint8_t cut[4] = {1, 'a', 0, 0xC0};
    mdns_name_t name = {};
    char buf[65];
    if (_mdns_read_fqdn(cut, cut + 3, &name, buf, 4)) { puts("FAIL mdns: a cut-off pointer must be refused"); ++failed; }
    printf("mdns: 3 checks, %u failed\n", failed);
    return failed != 0;
}
'''

RULES_TEST = r'''
#include <stdio.h>
#include "local_network.h"
#include "radio_limits.h"
#include "certificate_dates.h"
int main() {
    unsigned checks = 0, failed = 0;
    const char *local[] = {"192.168.1.10", "10.0.0.2", "172.16.0.1", "172.31.255.254", "169.254.3.4", "homeassistant",
                           "homeassistant.local", "HA.LOCAL", "ha.fritz.box", "broker.home.arpa", "mqtt.lan", "x.internal"};
    const char *outside[] = {"", "8.8.8.8", "172.32.0.1", "172.15.0.1", "192.169.0.1", "100.64.0.1", "broker.hivemq.com",
                             "134744072", "0x08080808", "010.0.0.1", "8.8.2056", "10.0.0.1.example.com", "local.example.com",
                             "broker.example.local.com", "evil/host.local", "a@b.local", "::1", "127.1"};
    for (auto h : local) { ++checks; if (!local_network::broker(h)) { printf("FAIL local broker refused: %s\n", h); ++failed; } }
    for (auto h : outside) { ++checks; if (local_network::broker(h)) { printf("FAIL outside broker accepted: %s\n", h); ++failed; } }
    for (int q = -128; q < 128; ++q) {
        const int limit = radio_limits::tx_power(q);
        ++checks;
        if (limit < 8 || limit > 60 || limit * 25 + 326 > 1990) { printf("FAIL radio limit for %d\n", q); ++failed; }
    }
    using certificate_dates::Moment;
    const Moment from = {2026, 2, 28, 23, 59, 59}, to = {2026, 12, 31, 23, 59, 59};
    const struct { Moment now; bool ok; } dates[] = {
        {{2026, 2, 28, 23, 59, 58}, false}, {{2026, 2, 28, 23, 59, 59}, true}, {{2026, 3, 1, 0, 0, 0}, true},
        {{2026, 12, 31, 23, 59, 59}, true}, {{2027, 1, 1, 0, 0, 0}, false}, {{1970, 1, 1, 0, 0, 0}, false}};
    for (auto &d : dates) {
        ++checks;
        if (certificate_dates::current(from, to, d.now) != d.ok) { printf("FAIL certificate date %d-%d-%d\n", d.now.year, d.now.month, d.now.day); ++failed; }
    }
    printf("rules: %u checks, %u failed\n", checks, failed);
    return failed != 0;
}
'''


def run(command):
    return subprocess.run([str(c) for c in command], env=ENV, capture_output=True, text=True, encoding="utf-8",
                          errors="replace", timeout=900)


def build_and_run(name, build, sources, flags=()):
    exe = build / f"{name}.exe"
    compiled = run([CXX, "-std=gnu++14", "-O1", "-fpermissive", "-w", "-static", *flags, *sources, "-o", exe])
    if compiled.returncode:
        print(f"FAIL {name}: does not build\n{compiled.stderr[:3000]}")
        return False
    result = run([exe])
    print(result.stdout.strip() or f"FAIL {name}: exit {result.returncode} {result.stderr[:500]}")
    return result.returncode == 0


def mdns_functions(text):
    start = text.index("static const uint8_t * _mdns_read_fqdn")
    last = [m.start() for m in re.finditer(r"^static const uint8_t \* _mdns_read_fqdn(_at)?\(", text, re.M)][-1]
    end = text.index("\n}\n", last) + 3
    depth = "#define MDNS_FQDN_MAX_COMPRESSION_DEPTH 16\n"
    return depth + text[start:end]


def unused_vulnerable_apis():
    banned = {"server.authenticate(": "GHSA-w887-pg2w-mfj2, CVE-2026-42855", "serveStatic(": "GHSA-vqp8-ppw3-8mc7",
              "NBNS.begin": "CVE-2026-41429", "esp_now_init": "CVE-2025-52471", "esp_wifi_wps_enable": "CVE-2026-25532",
              "cJSONUtils_": "CVE-2025-57052", "cJSON_Compare(": "CVE-2026-67216",
              "enableLongRange(": "long range is not certified", "esp_wifi_restore(": "restores 40 MHz",
              "esp_wifi_set_mode(": "only a start of the radio applies the limits",
              "WIFI_CHANNEL_WIDTH_20": "20 MHz is not a build option"}
    ok = True
    for path in SRC.glob("*.[ch]*"):
        text = path.read_text(encoding="utf-8")
        for call, why in banned.items():
            if call in text and not (call == "esp_wifi_set_mode(" and path.name == "radio_guard.cpp"):
                print(f"FAIL {path.name} uses {call}: {why}")
                ok = False
    print(f"unused APIs: {len(banned)} checks" + ("" if ok else ", failed"))
    return ok


def wired_in():
    web = (SRC / "web.cpp").read_text(encoding="utf-8")
    main_cpp = (SRC / "main.cpp").read_text(encoding="utf-8").replace("\r\n", "\n")
    release = (SRC / "firmware_release.cpp").read_text(encoding="utf-8")
    ini = (FW / "platformio.ini").read_text(encoding="utf-8")
    width_setters = [p.name for p in SRC.glob("*.[ch]*") if "esp_wifi_set_bandwidth(" in p.read_text(encoding="utf-8")]
    facts = {
        "AP is enabled only after the real power cap": (SRC / "radio_guard.cpp").read_text().index("result = esp_wifi_set_max_tx_power") < (SRC / "radio_guard.cpp").read_text().index("result = esp_wifi_set_mode(mode)"),
        "setup AP config is checked before radio start": "!ap_config_ok()" in (SRC / "radio_guard.cpp").read_text() and (SRC / "radio_guard.cpp").read_text().index("!ap_config_ok() || !width_ok(WIFI_IF_AP)") < (SRC / "radio_guard.cpp").read_text().index("result = __real_esp_wifi_start()"),
        "owner claim and confirmation bind to their network interfaces": all(check in web for check in (
            "setup_ap && server.client().localIP() != WiFi.softAPIP()",
            "if (io.is_http() && !on_home_interface())",
            "server.client().localIP() == WiFi.localIP()",
            "(peer & ap_mask) != (uint32_t(WiFi.softAPIP()) & ap_mask)",
        )),
        "every start of the radio passes the guard":
            any(line.strip() == "-Wl,--wrap=esp_wifi_start" for line in ini.splitlines()),
        "only the guard sets the channel width": width_setters == ["radio_guard.cpp"],
        "an interrupted erase resumes before Preferences open":
            re.search(r"void setup\(\) \{(?:\s+const auto \*boot_slot = esp_ota_get_running_partition\(\);\s+last_trigger = restart_trigger::take\([^;]*;)?\s+factory_data::resume_erase\(\);", main_cpp) is not None,
        "update connections use the date-checked trust": "config.crt_bundle_attach = attach_trust;" in release,
        "updates use TLS 1.2, strong suites and curves only": all(call in release for call in (
            "mbedtls_ssl_conf_min_version(", "mbedtls_ssl_conf_curves(", "mbedtls_ssl_conf_ciphersuites(")),
        "uploaded images must carry their SHA-256": "p[23] == 1" in (SRC / "firmware_ota.h").read_text(encoding="utf-8"),
    }
    for fact, ok in facts.items():
        if not ok:
            print(f"FAIL {fact}")
    print(f"wiring: {len(facts)} checks, {list(facts.values()).count(False)} failed")
    return all(facts.values())


def main():
    vendor = "--vendor" in sys.argv
    web = ARDUINO / "libraries/WebServer/src" if vendor else FW / "lib/WebServer/src"
    mdns = PACKAGES / "framework-espidf/components/mdns/mdns.c" if vendor else FW / "lib/mdns_patched/src/mdns.c"
    with tempfile.TemporaryDirectory(prefix="bz-security-") as temp:
        build = Path(temp)
        for name in ("WiFi.h", "WiFiServer.h", "WiFiClient.h", "esp32-hal-log.h"):
            (build / name).write_text('#pragma once\n#include "Arduino.h"\n', encoding="ascii")
        (build / "http_parser.h").write_text(
            "#pragma once\n"
            "#define HTTP_METHOD_MAP(XX) XX(0, DELETE, DELETE) XX(1, GET, GET) XX(2, HEAD, HEAD) "
            "XX(3, POST, POST) XX(4, PUT, PUT) XX(5, CONNECT, CONNECT) XX(6, OPTIONS, OPTIONS) "
            "XX(7, TRACE, TRACE) XX(8, PATCH, PATCH)\n"
            "enum http_method {\n#define XX(num, name, string) HTTP_##name = num,\n"
            "HTTP_METHOD_MAP(XX)\n#undef XX\n};\n", encoding="ascii")
        flags = ["-I", build, "-I", HERE / "parser_stubs", "-I", web] + (["-DVENDOR_ORIGINAL"] if vendor else [])
        ok = build_and_run("parser", build, [web / "Parsing.cpp", HERE / "parser_test.cpp"], flags)

        source = mdns.read_text(encoding="utf-8").replace("\r\n", "\n")
        (build / "mdns_test.cpp").write_text(MDNS_TEST.replace("@FUNCTION@", mdns_functions(source)), encoding="utf-8")
        ok &= build_and_run("mdns", build, [build / "mdns_test.cpp"])

        if not vendor:
            (build / "rules_test.cpp").write_text(RULES_TEST, encoding="utf-8")
            ok &= build_and_run("rules", build, [build / "rules_test.cpp"], ["-I", SRC])
            ok &= unused_vulnerable_apis()
            ok &= wired_in()
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
