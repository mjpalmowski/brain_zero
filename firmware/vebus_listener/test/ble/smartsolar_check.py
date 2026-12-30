"""Exercise the real receiver, parser and HA templates with simulated ESP32 interfaces.
Run python test/ble/smartsolar_check.py from firmware/vebus_listener.
Requires C++11, mbedTLS 2.x, cryptography and Jinja2. No hardware, broker or personal keys.
"""
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from jinja2 import Environment, StrictUndefined


def vectors():
    # Published test case, https://github.com/keshavdv/victron-ble/blob/main/tests/test_solar_charger.py
    # Then three independent synthetic controllers, N/A and invalid payloads.
    for i, (owner, voltage, watts, load) in enumerate([
        (0, 1388, 19, 0), (1, 5261, 800, 511), (2, 5210, 380, 9), (3, 5190, 0, 511),
        (2, 5210, 65535, 511), (2, 21835, 190, 511),
        # Same readings after a gap, but with advancing packet counters.
        (0, 1388, 19, 0), (1, 5261, 800, 511), (2, 5210, 380, 9), (3, 5190, 0, 511)
    ]):
        key = bytes.fromhex("adeccb947395801a4dd45a2eaa44bf17") if not owner else bytes([owner] * 16)
        counter = struct.pack("<H", 1890+i) + bytes(14)
        data = struct.pack("<BBhhHHH", 4, 0, voltage, 14 if not i else -5, 3, watts, load if i else 0xfe00)
        cipher = Cipher(algorithms.AES(key), modes.CTR(counter)).encryptor()
        packet = bytes.fromhex("100242a001") + counter[:2] + key[:1] + cipher.update(data) + cipher.finalize()
        if i == 0:
            assert packet.hex() == "100242a0016207adceb37b605d7e0ee21b24df5c"
        arrays = ["{" + ",".join(map(str, b)) + "}" for b in (key, counter, packet, data)]
        yield '{"' + key.hex() + '",' + ",".join(arrays) + "}"


def build(work):
    # Only ESP radio, clock and Preferences are mocked. Link the upstream AES implementation.
    stub = r"""
#pragma once
#include <cassert>
#include <cstdint>
#include <cstring>
#include <stddef.h>
class String;
using portMUX_TYPE=int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) (void)m
#define portEXIT_CRITICAL(m) (void)m
extern int64_t test_us;
inline int64_t esp_timer_get_time(){return test_us;}
inline uint32_t millis(){return test_us/1000;}
class Preferences {
 public:
    bool fail=false;
    uint8_t buf[128]={};
    size_t len=0;
    bool isKey(const char *){return len!=0;}
    size_t getBytesLength(const char *){return len;}
    size_t getBytes(const char *,void *p,size_t n){assert(n==len);memcpy(p,buf,n);return n;}
    size_t putBytes(const char *,const void *p,size_t n){
        if(fail)return 0;
        assert(n<=sizeof buf);memcpy(buf,p,n);return len=n;
    }
};
struct ble_gap_event {
    int type;
    struct {struct { uint8_t val[6]; } addr; uint8_t length_data; uint8_t *data; int8_t rssi;} disc;
};
struct ble_gap_disc_params {unsigned passive,itvl,window,filter_duplicates;};
enum { BLE_GAP_EVENT_DISC=1, BLE_OWN_ADDR_PUBLIC=0, BLE_HS_FOREVER=999 };
extern bool active, connecting;
extern int (*callback)(ble_gap_event *,void *);
inline bool ble_hs_synced(){return true;}
inline bool ble_gap_disc_active(){return active;}
inline bool ble_gap_conn_active(){return connecting;}
inline void ble_gap_disc_cancel(){active=false;}
inline int ble_gap_disc(int,int,const ble_gap_disc_params *p,int (*cb)(ble_gap_event *,void *),void *){
    assert(p->passive && !p->filter_duplicates && p->itvl>p->window && !connecting);
    callback=cb;active=true;return 0;
}
struct Vector {const char *keyHex; uint8_t key[16],counter[16],payload[20],plain[12];};
static const Vector vectors[]={TEST_DATA};
"""
    (work / "solar_host.h").write_text(stub.replace("TEST_DATA", ",\n".join(vectors())))
    for name in ["Arduino.h", "Preferences.h", "esp_timer.h",
                 "nimble/nimble/host/include/host/ble_gap.h", "nimble/nimble/host/include/host/ble_hs.h"]:
        path = work / name
        path.parent.mkdir(exist_ok=True, parents=True)
        path.write_text('#include "solar_host.h"\n')
    compiler = os.getenv("CXX") or shutil.which("g++") or str(
        Path.home()/".platformio/packages/toolchain-gccmingw32/bin/g++.exe")
    env = os.environ.copy()
    env["PATH"] = str(Path(compiler).parent) + os.pathsep + env["PATH"]
    sdk = Path(os.getenv("PLATFORMIO_CORE_DIR") or Path.home()/".platformio") / "packages"
    root = Path(os.getenv("MBEDTLS_DIR") or sdk/"framework-espidf/components/mbedtls/mbedtls")
    flags, libs = [], ["-lmbedcrypto"]
    if (root / "library/aes.c").exists():
        (work / "solar_mbed_config.h").write_text("#define MBEDTLS_AES_C\n#define MBEDTLS_CIPHER_MODE_CTR\n")
        flags = ['-DMBEDTLS_CONFIG_FILE="solar_mbed_config.h"', "-I", str(root/"include"), "-I", str(work)]
        libs = []
        for unit in ("aes", "platform_util"):
            obj = work / (unit + ".o")
            subprocess.run([compiler, "-x", "c", "-std=gnu99", *flags, "-c", root/"library"/(unit+".c"),
                            "-o", obj], env=env, check=True)
            libs.append(obj)
    exe = work / "solar.exe"
    subprocess.run([compiler, "-std=c++11", "-Wall", "-Wextra", "-DBRAIN_ZERO_BLE", "-DBRAIN_ZERO_INSTALLER",
                    "-I", str(work), "-Isrc", "test/ble/smartsolar_test.cpp", "src/smartsolar.cpp",
                    "src/smartsolar_ble.cpp", "src/smartsolar_mqtt.cpp", *flags, *libs, "-o", str(exe)], check=True, env=env)
    schedule = work / "solar_schedule.exe"
    subprocess.run([compiler, "-std=c++14", "-DBRAIN_ZERO_BLE", "-Isrc",
                    "test/ble/solar_schedule_test.cpp", "src/ess_policy.cpp", "src/smartsolar.cpp",
                    "-o", str(schedule)], check=True, env=env)
    subprocess.run([str(schedule)], check=True, env=env)
    return subprocess.check_output([str(exe)], env=env, text=True)


def check(raw):
    assert "adeccb94" not in raw.lower() and "aa:bb:" not in raw.lower()
    rows = [json.loads(line) for line in raw.splitlines()]
    states = {r["case"]: r["state"] for r in rows if "case" in r}
    assert all("ends" not in v for k,v in states.items() if k != "console")
    assert states["console"]["ends"] == ["EE:01","EE:02","EE:03","EE:04"]
    assert states["wrong"]["mppt1"]["status"] == "key_mismatch"
    assert states["wrong"]["mppt2"]["status"] == "waiting"
    full = states["full"]
    assert full["power"] == 1199 and full["yield_today"] == 0.12
    assert full["mppt1"]["power"] == 19 and full["mppt1"]["stage"] == "Absorption"
    assert full["mppt1"]["voltage"] == 13.88 and full["mppt1"]["current"] == 1.4
    assert full["mppt1"]["load_current"] == 0 and full["mppt2"]["load_current"] is None
    assert full["mppt2"]["current"] == -0.5 and full["mppt4"]["power"] == 0
    assert states["partial"]["yield_today"] == .12
    assert states["invalid"]["mppt3"]["status"] == "invalid"
    assert states["stale"]["mppt4"]["status"] == "stale" and states["stale"]["mppt1"]["online"]
    assert states["restored"]["power"] == 1199 and states["removed"]["power"] == 1180
    assert states["replaced"]["mppt1"]["status"] == "waiting"
    for k in ("waiting","wrong","partial","invalid","stale","empty","replaced"):
        assert states[k]["power"] is None
    topics = {row["topic"]:row["config"] for row in rows if "topic" in row}
    assert len(topics) == len({c["unique_id"] for c in topics.values()}) == 34
    env = Environment(undefined=StrictUndefined)
    for topic,c in topics.items():
        assert topic.startswith("homeassistant/sensor/vebus_listener/")
        assert c["state_topic"] == "vebus_listener/solar" and "command_topic" not in c
        assert c["device"]["via_device"] == "vebus_listener"
        assert c["availability_mode"] == "all" and c["expire_after"] == 35
        assert c["availability"][0]["topic"] == "vebus_listener/status"
        assert c["availability"][1]["topic"] == c["state_topic"]
        value = env.from_string(c["value_template"])
        availability = env.from_string(c["availability"][1]["value_template"])
        group,key = topic.split("/")[-2].split("_",1)
        for s in states.values():
            field = (s if group=="solar" else s[group]).get(key)
            assert availability.render(value_json=s) == ("online" if field is not None else "offline")
            assert value.render(value_json=s) == str(field)
    print("PASS: four chargers, mbedTLS AES-CTR, encrypted fixtures, expiry, recovery, removal and 34 HA discovery templates")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as root:
        check(build(Path(root)))
