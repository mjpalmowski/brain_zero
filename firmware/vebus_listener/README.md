# brain_zero firmware

This is the ESP32-S3 firmware for the brain_zero Rev C VE.Bus board. See the [project compatibility table](../../README.md#multiplus-ii-compatibility) for tested inverter models and firmware.

## SmartSolar monitoring and scheduled holds

The [SmartSolar setup guide](../../docs/smartsolar-ble.md) covers up to four read-only BLE chargers, the dashboard tile and Home Assistant MQTT discovery. Owners can opt in to using DC solar for loads after a scheduled charge reaches its target. Solar priority and surplus estimates run in shadow mode only.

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

## VictronConnect on the local network

With a compatible build, sign in to the brain_zero dashboard on your home Wi-Fi. In **System → Connectivity → VictronConnect**, choose **Enable Wi-Fi discovery**. In VictronConnect, refresh **Local**, open **brain_zero** with the matching four-character suffix, then choose **Remote Console**. Sign in with your brain_zero password and select **Read inverter**. The same editor is available directly at [Inverter settings](http://brain-zero.local/configure) or under **System**. **Dashboard** and **Configuration files** are always available from the editor.

Discovery is optional and starts off. It needs a shared subnet with multicast enabled. Use a trusted private LAN. The controller serves HTTP locally. Discovery announces the brain_zero identity to other devices on that network. It does not grant them access to inverter data or settings. Turn it off again from **System**.

On your own phone or computer, tick **Remember this device for 30 days** when signing in. This is optional. Use the same browser and controller address each time. An IP address and a .local name have separate cookies. If you leave the box unticked, the session ends after 12 hours or when the controller restarts.

After a restart, allow the controller clock to synchronise and reopen Remote Console. A remembered browser can then return to the editor without retyping the password. Password sign-in still works offline. **User Admin → Sign out** removes this browser. Changing the console password forgets all browsers. Up to four browsers can be remembered at once. Adding a fifth replaces the oldest.

The browser holds a separate HTTP-only cookie scoped to the login path. The controller saves a hash and the time of issue, and issues ordinary short sessions for console requests. Returning to the console does not extend the 30 days. Anyone using that browser can access the console, so leave the box unticked on shared devices. The same password checks still apply to protected actions.

The shortcut opens a local browser. brain_zero reads the inverter over VE.Bus and enables the settings it recognises for that device. Some controls depend on the battery, grid profile and installed Assistants. Check the serial number and review every change. Only qualified installers should change grid or protection settings. A restart may interrupt AC output. Protected changes require fresh authorisation. The existing controller preflight can refuse writes.

This is independent Farm-Mesh compatibility with VictronConnect. The discovery description supplies a local compatibility ID and GUI version hint. The controller runs brain_zero. The entry provides no VRM registration, native GX child devices or Venus OS services. Use brain_zero’s dashboard for telemetry. The ordinary Bluetooth installer and battery features remain available.

See the [local editor build and checks](editor/README.md) for firmware development.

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

## Bluetooth on Rev C

The public Rev C OTA image includes the Wi-Fi Dashboard, the installer Bluetooth Dashboard and optional JK and PACE battery monitoring. The normal build is `pio run -d firmware/vebus_listener -e listener`. Both older Bluetooth environment names build the same application. Enable batteries under **Settings → Batteries**. Battery addresses and the ESS state-of-charge source stay in the controller's saved settings. [Bluetooth batteries](../../docs/bms-bluetooth.md)

On a commissioned controller, sign in on its normal Wi-Fi and open **System → Installer Bluetooth → Open pairing window**. Enter the displayed setup network and password in the app. The pairing window lasts three minutes. The controller keeps its usual Wi-Fi available after enrollment. Controllers configured for offline use at first setup can continue operating entirely on Bluetooth.

### Installer Bluetooth Dashboard

Install the brain_zero app on Android or iPhone. The controller remembers two installer phones. One Dashboard can use Bluetooth at a time alongside the two battery connections.

1. Open **Set up brain_zero**, scan the controller label, join its setup Wi-Fi and sign in with the owner password.
2. Select **Installer Bluetooth**, then **Pair this phone**. Enter the displayed six-digit code in the system pairing request. Android may put the request in the notification shade. The controller turns off setup Wi-Fi after the phone receives live data.
3. On subsequent visits, open **Dashboard** and select the saved controller. The Overview, ESS, Inverter, Charger, System and User Admin pages use the same controls as the controller's Wi-Fi Dashboard.
4. Under **Charger**, select **Read from inverter**, edit the voltage and review the change. Wait for confirmation from the inverter. In Monitor only, grant inverter settings access before writing.
5. Under **System**, open **MultiPlus ESS configuration files**. Download a fresh `.rvsc` into Files or Downloads. To apply a file, choose **Upload .rvsc**, select it, review the change count and confirm. Keep the controller powered through inverter readback.
6. To enroll a second phone, select **Connection settings → Add a second phone** on the connected Dashboard. On the other phone, join the labelled setup Wi-Fi, sign in and select **Installer Bluetooth**. The spare keeps the first enrollment if the invitation expires.
7. Open the saved Dashboard on the second phone and leave it on screen. It connects automatically when the first phone locks, switches apps, closes its Dashboard or loses Bluetooth. On the first phone, tap **Reconnect** when you want to use it again. Both phones stay paired after a controller restart.
8. **Return controller to setup Wi-Fi** clears the remembered phones. When neither phone is available, enter `installer setup` on the physical console and sign in on its labelled AP.

The phone renders and translates the Dashboard. The GATT service supplies live readings, indexed settings commands and bounded file chunks. Repeated reads of supported models carry a checksum so the controller can send changed bytes. Firmware validates writes through its normal access checks and inverter workflows. The settings-file path checks file length, ordering and checksum before the inverter compatibility check and explicit confirmation.

## Third-party notices

The translation catalogue is based on Victron Energy code and remains subject to the [Victron Energy OS license](../../assets/brand/VENUS-TRANSLATIONS-LICENSE.txt). The VEConfigure field labels and file-format references include material from mk2vsc under its [MIT license](third_party/mk2vsc_LICENSE.txt).

The Bluetooth stack uses NimBLE-Arduino 2.3.6. [Apache 2.0 license](third_party/NimBLE-Arduino-LICENSE.txt) and [notices](third_party/NimBLE-Arduino-NOTICE.txt).

The application links Arduino-ESP32 under the [GNU LGPL 2.1 or later](third_party/Arduino-ESP32-LICENSE.md). The corresponding [Arduino source archive](https://brain-zero.com/sources/arduino-esp32-dcc1105b-source.tar.gz) and [third-party notices bundle](https://brain-zero.com/sources/third-party-notices.zip) are available separately, with the notices also kept in this repository. It uses PlatformIO framework package `3.20017.241212+sha.dcc1105b` and [ESP-IDF 4.4.7 at revision `38eeba213a`](https://github.com/espressif/esp-idf/tree/38eeba213aa695aabfd6d89aa9f5078dbe5a94c3). See the [ESP-IDF license](third_party/ESP-IDF-LICENSE.txt) and [component notices](https://docs.espressif.com/projects/esp-idf/en/v4.4.7/esp32s3/COPYRIGHT.html), including the [Wi-Fi](third_party/ESP32-WIFI-LICENSE.txt) and [PHY](third_party/ESP32-PHY-LICENSE.txt) library licenses.

To rebuild against a modified Arduino framework, set PlatformIO's [`platform_packages`](https://docs.platformio.org/en/latest/projectconf/sections/env/options/platform/platform_packages.html) option to a local framework package with the matching ESP32-S3 SDK, then run the same build command. Espressif publishes the [SDK build recipe](https://github.com/espressif/esp32-arduino-lib-builder/tree/release/v4.4).
