# brain_zero firmware

This is the ESP32-S3 firmware for the brain_zero Rev C VE.Bus board. See the [project compatibility table](../../README.md#multiplus-ii-compatibility) for tested inverter models and firmware.

## Build

Release downloads contain one OTA application image, `firmware.bin`, for brain_zero hardware. For another board, build from this repository and configure its board, UART pins and flash layout in `platformio.ini` and `src/main.cpp` before flashing.

Install PlatformIO and run this command from the repository root.

```sh
pio run -d firmware/vebus_listener -e listener
```

The application image is `firmware/vebus_listener/.pio/build/listener/firmware.bin`. The build uses [PlatformIO Espressif 32 v6.8.1](https://github.com/platformio/platform-espressif32/tree/v6.8.1) and the [Arduino-ESP32 framework source](https://github.com/espressif/arduino-esp32/tree/dcc1105b0cf1322a437b354c336f2abf72b7e512).

Settings downloads support the verified legacy `2628459` identity using the
older schema 2 / unit 2 RVSC format. Grid metadata is omitted by that format;
timeouts on other identities still fail. The verified eight-byte identity also
supports guarded settings uploads, ESS after live Assistant discovery, and
Assistant installation/replacement and removal with the verified 4 KiB memory
area. Legacy removal follows Venus: it disables the presence flag and retains
all stored program bytes. A fresh complete readback verifies both conditions;
an already-disabled bank needs no Assistant write. Ten-byte legacy exports
remain read-only.
See the [implementation and isolated tests](../../docs/vebus_settings_downloads_2026-11-11.md#assistant-removal-for-2628459-12-november-2026).

Portable regressions in `test/legacy_backup_test.cpp` and `test/rvsc_test.cpp`
use synthetic traffic and configurations, with no physical device transport.
They can be compiled with a C++11 compiler, including `src/requester.cpp`,
`src/rvsc.cpp`, `src/charger_settings.cpp`, `src/inverter_controls.cpp` and
`src/vebus_state.cpp`, and `src` on the include path.

For a custom first-boot image, copy `include/wifi_secrets.example.h` to `include/wifi_secrets.h` in this folder and set the Wi-Fi credentials locally before building. Keep that file and images built with those credentials private.

## Remote Console password

A password of 12–64 bytes is mandatory. Until one is set:

- pages lead to `/setup`, and every private API route and upload answers 401;
- MQTT does not connect, and messages it received earlier are discarded;
- the controller keeps running its saved ESS settings. Inputs that arrive over MQTT or HTTP, such
  as external battery data and leases, stop and age out under their normal checks.

The password can be changed under **Settings → Remote Console**, which needs the current one. No
page, API or MQTT command can remove it. MQTT also needs a broker user name and password.

HTTP API clients need a token from **Settings → Remote Console → HTTP API token**, sent as
`Authorization: Bearer <token>`, and must address the controller as `brain-zero.local` or by its IP
address. A token cannot change the password, manage firmware or upload inverter settings.

For a forgotten password, connect to the serial console and send `web password reset`. This also
clears the API token and returns the controller to `/setup`, locked. A unit programmed with a setup
network moves back to that network first. On any other unit the first person on the local network
to open `/setup` sets the new password, so set it straight away.

**Updating from firmware where the password was optional:** set a password on the old firmware
before you install the update. It is kept, so MQTT carries on, as does any API token made afterwards.
Without one, MQTT and the API stop at the restart until you set a password. Then return to
**System → Firmware update** to keep the build. Rolling back to older firmware keeps the password
but restores that firmware's option to disable it.

`test/web_auth_check.py` tests every registered route and the MQTT link against these rules. Run it
after any change to routes, sign-in or MQTT:

```sh
python firmware/vebus_listener/test/web_auth_check.py
```

## Bus disturbance and bench builds

- After lost receive bytes the bus task empties the driver's buffer, skips the fragment and sends
  nothing until the next sync. `rx_lost` in the status line counts this.
- A state of charge above 100 % is ignored. A change counts once two readings agree on it
  (`soc_confirm.h`).
- The bus task is under the SDK's 5-second task watchdog, which restarts the unit.
- The bus task does not write to a serial port. Its status text is dropped when the loop task falls
  behind, counted as `log_dropped`.
- **Product builds have no frame log.** For `tools/vebus_timing` captures build with
  `-DVEBUS_FRAME_LOG`. To test the watchdog build with `-DVEBUS_STALL_TEST` and send `stall bus task`
  on UART0. Never ship either build.

```sh
PLATFORMIO_BUILD_FLAGS="-DVEBUS_STALL_TEST" PLATFORMIO_BUILD_DIR=.pio/stall-test \
  pio run -d firmware/vebus_listener -e listener
```

## Setup network, erase and security log

- A product unit is programmed with its own setup network and key (`factory_data.h`). Until it has
  a password and a saved home network, it opens that network itself: a WPA2 access point on
  channel 1, at most three clients, console at `http://192.168.4.1`. The password can be set only
  there. **System → Connectivity → Wi-Fi** tests a home network while the setup network stays
  open. Saving it from the home network within 90 seconds closes the setup network; otherwise the
  unit goes back to it.
- **Settings → Erase all data** needs the password. It wipes NVS and the core dump, completes after
  a power cut and returns to the setup network.
- **Settings → Security log** shows the newest 48 security events.
- Product builds have no `/mcp` service. Define `BRAIN_ZERO_MCP` to build it.

## Local network, radio and patched libraries

- The console answers only clients with a private IPv4 address (10/8, 172.16/12, 192.168/16 or
  169.254/16). Access through a port forward, or from a VPN that keeps its own addresses such as
  100.64/10, is refused.
- MQTT needs a broker on the local network: a private IP address, a single-label name, or a name
  ending in `.local`, `.lan`, `.home.arpa`, `.internal` or `.fritz.box`.
- Wi-Fi is a station, plus the setup access point while a product unit is being set up. Both are
  limited to 20 MHz channels at 2412–2472 MHz (channels 1–13, EU rules) and 15 dBm conducted,
  18.3 dBm EIRP with the module's 3.26 dBi antenna. `WIFI_TX_POWER_QDBM` can lower the power but not
  raise it, and no build option allows 40 MHz. This stays inside the module's certificate (19.9 dBm
  EIRP). `src/radio_guard.cpp` applies it at every start of the radio, checks that the access point
  is WPA2/CCMP with the unit's own name and key, and refuses the start if a limit does not hold.
  Keep `-Wl,--wrap=esp_wifi_start` in `platformio.ini`.
  `/api/state` shows `width_mhz` (set) and `link_mhz` (negotiated with the access point).
- `lib/WebServer` and `lib/mdns_patched` replace vulnerable SDK copies. See the `PATCHES.md` in
  each. Run this after any change to them, to the radio or to the network rules:

```sh
python firmware/vebus_listener/test/security_check.py
```
## ESS charging with AC pass-through

**Inverter → Maximum inverter output from battery** limits battery-supplied AC power in watts while ESS is grid-connected. The grid supplies the remaining load. Zero stops discharge. A blank field removes the user limit.

**Charger → Maximum battery charging power (W)** limits the power ESS requests for battery charging.

**Charger → Total AC input current limit (A)** reserves AC input for house loads first. The charger uses the remaining current, up to the active MultiPlus input limit. Enter a lower threshold in 0.1 A steps, or leave it blank to follow the MultiPlus limit. The setting does not change the MultiPlus feeder limit.

The controller uses verified single-phase AC input voltage, RMS current, real
power and active current-limit readback to bound the grid request. If those
readings go stale, it withdraws the charging request. At the input allowance
it stops requesting charge. If the load rises further and ESS permits battery
discharge, the grid setpoint can ask the inverter to supply the difference
within its configured power limit. With discharge inhibited, AC-out loads can
still draw more than the allowance through the transfer path. The feeder
breaker provides overcurrent protection. The controller obtains the feeder measurements directly
over VE.Bus.

## Settings downloads for unqualified inverters

**System → Inverter settings → Download settings** performs a full read-only
backup. It does not require an ESS or settings-write support profile. A model or
firmware that is not qualified for control can still provide its `.rvsc` backup
when it answers the supported VE.Bus settings-read protocol.

The complete firmware/unit reply, settings, access descriptors, grid records and
Assistant records must fit the controller's buffers and finish successfully.
Incomplete reads are not offered as downloadable backups. Reading a backup does
not enable settings uploads, ESS or other controls; their qualification checks
remain separate.

The sanitized compatibility JSON exporter additionally requires a recognized
230 V MultiPlus-II family. That is separate from downloading the original
`.rvsc` backup. Simulation checks cover the read/export path; untested physical
models still need hardware verification.

The [35-prefix Venus simulator investigation](../../docs/vebus_settings_downloads_2026-11-11.md)
records native downloads and byte-identical production reader comparisons.
Supported long descriptors must include their access byte; truncated replies
block the backup even when the inverter is not qualified for writes.

## Update over Wi-Fi

1. Open the controller’s local console and select **System → Firmware update**.
2. Select **Check for updates**. If a newer Rev C build is available, select **Download and verify**.
3. Once the image is staged, select **Install and restart**. After the restart, sign in again, check the dashboard and select **Keep this build** when you are satisfied.

The controller checks GitHub Releases for the version and checksum, then downloads the matching image over HTTPS from brain-zero.com. It verifies the SHA-256 before staging the image in the inactive slot. The update preserves saved settings and requires internet access, a synced clock, and a compatible ESP32-S3 partition layout.

Release downloads defer the automatic read-only charger refresh until staging
finishes or fails. This prevents that refresh from being mistaken for a busy
inverter during download. Readiness is still checked every 100 ms, before
finishing staging and again before installation. A cancellation records its
first readiness condition as `blocked_by` in `/api/firmware/release`.

Delayed receive timestamps cannot turn a recent, exact copy of an actual
transmission into a second controller. Ownership attribution is single-use and
bounded by the existing 200 ms reply window; it does not acknowledge requests
or extend their deadlines. Other frames retain the normal foreign-master
checks. Diagnostics exposes the count as `ctl.late_own_echoes`.

If the page has only **Upload a build**, first download the Rev C application image and select **Upload and verify** once. This also works for locally built images. [GitHub Releases](https://github.com/mjpalmowski/brain_zero/releases)

For a new public OTA release, set `RELEASE_VERSION` to the build date times 100 plus its sequence number. Use the matching `firmware-YYYYMMDD.N` GitHub tag. Publish the same `firmware.bin` under `/firmware/<tag>/firmware.bin` on brain-zero.com before publishing the GitHub release. Attach only that OTA application image to the release; include its checksum and links to build instructions, source and notices in the release description. Other boards use builds compiled from the repository.

Publish from a clean public checkout using the release helper, replacing the example tag with the matching version:

```sh
python tools/publish_firmware.py firmware-YYYYMMDD.N --dry-run
python tools/publish_firmware.py firmware-YYYYMMDD.N --notes release-notes.md --preview
```

The helper accepts only the public `listener/firmware.bin`, rejects private site builds and secret headers, and checks the OTA image and hosted copy. It creates a draft with one asset, verifies GitHub's size and SHA-256, then publishes. Omit `--preview` for a stable release. Source archives and notices are linked in the description rather than attached. GitHub also generates its own source-code archive links.

## Bluetooth build (compile-time switch)

Bluetooth is off by default. The product is Wi-Fi only and compiles neither the Bluetooth modules nor NimBLE.

```sh
pio run -d firmware/vebus_listener                   # the product, Wi-Fi only
pio run -d firmware/vebus_listener -e listener_ble   # with Bluetooth batteries
python firmware/vebus_listener/test/ble_variant_check.py   # tests of the Bluetooth build
```

`listener_ble` defines `BRAIN_ZERO_BLE`. It adds [Bluetooth batteries](../../docs/bms-bluetooth.md) and the changes
made on that line: surplus charging, the release voltage and waiting Home Assistant MQTT requests. It keeps the
product's password, radio and bus protections.

- It is not for sale and the product's declaration does not cover it. At the default setting the module sends
  Bluetooth at 9 dBm, about 12.3 dBm EIRP, above the 10 dBm EIRP on the module's certificate.
- Its build name ends in `-ble`, and the release helper refuses to publish it.
- It updates by file upload only. Public releases have no Bluetooth and share the one update channel.
- `assets/brand/ui-translations-ble.json` holds the messages only it has.
- The ESPHome CAN bridge and the Pi probe tools remain on the `codex/bms-ble` branch.

## Third-party notices

The translation catalogue is based on Victron Energy code and remains subject to the [Victron Energy OS license](../../assets/brand/VENUS-TRANSLATIONS-LICENSE.txt). The VEConfigure field labels and file-format references include material from mk2vsc under its [MIT license](third_party/mk2vsc_LICENSE.txt).

The application links Arduino-ESP32 under the [GNU LGPL 2.1 or later](third_party/Arduino-ESP32-LICENSE.md). The corresponding [Arduino source archive](https://brain-zero.com/sources/arduino-esp32-dcc1105b-source.tar.gz) and [third-party notices bundle](https://brain-zero.com/sources/third-party-notices.zip) are available separately, with the notices also kept in this repository. It uses PlatformIO framework package `3.20017.241212+sha.dcc1105b` and [ESP-IDF 4.4.7 at revision `38eeba213a`](https://github.com/espressif/esp-idf/tree/38eeba213aa695aabfd6d89aa9f5078dbe5a94c3). See the [ESP-IDF license](third_party/ESP-IDF-LICENSE.txt) and [component notices](https://docs.espressif.com/projects/esp-idf/en/v4.4.7/esp32s3/COPYRIGHT.html), including the [Wi-Fi](third_party/ESP32-WIFI-LICENSE.txt) and [PHY](third_party/ESP32-PHY-LICENSE.txt) library licenses.

To rebuild against a modified Arduino framework, set PlatformIO's [`platform_packages`](https://docs.platformio.org/en/latest/projectconf/sections/env/options/platform/platform_packages.html) option to a local framework package with the matching ESP32-S3 SDK, then run the same build command. Espressif publishes the [SDK build recipe](https://github.com/espressif/esp32-arduino-lib-builder/tree/release/v4.4).
