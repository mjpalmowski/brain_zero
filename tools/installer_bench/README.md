# Installer Dashboard acceptance harness

The UI replay uses the actual compiled web pages and the app's packaged pages. The USB scenarios use a paired phone, the labelled spare `bz-test-0001` and the independent MK3 dummy. They assert control values, native picker state, firmware responses and dummy write counts.

## Replay the web and mobile forms

Build the public listener PlatformIO environment, run `export_dashboard.py` on its ELF to update the app's `src/dashboard-assets.zip`, then run `npm run build` in each mobile app. Install Python dependencies `pyelftools`, `requests` and `playwright`. The default browser is Microsoft Edge.

```text
python tools/installer_bench/capture_reference.py --origin http://<controller> --owner <private-owner-file> --output <private-readings.json>
python tools/installer_bench/compare_views.py --elf <installer-firmware.elf> --mobile <mobile-app>/www/dashboard --readings <private-readings.json>
node tools/installer_bench/panel_language.mjs <mobile-app>
python tools/installer_bench/check_settings_routes.py
```

The capture opens an owner session and reads the models. Replay runs locally, blocks extra frame resource loads, compares field values, labels, option sets and disabled states, and exercises the indexed fields in each writable group. The charger scenario verifies cancellation, confirmation and the original-value fields against a submission from the compiled web form. Pass `--grid-fixture` for a separate run with confirmed grid and PV support. It exercises the AC reconnect and PV duration form values and revision guards. The language test drives the production panel and binary wire client against an in-memory peripheral. The route audit detects an unclassified web mutation.

## Nearby phone approval

Use a labelled spare with a free phone slot. Open the bench app with USB inspection enabled. The harness starts Bluetooth discovery in the app, signs in to the controller's web Dashboard, matches the numbers and decides the request. It checks for an enrolled live snapshot after approval. Use `--decision decline` before approval to exercise refusal on an unenrolled phone.

```sh
python nearby_phone.py --phone android --port <webview-port> --serial <adb-serial> --controller http://<spare-ip> --unit <spare-controller-id> --radio <spare-ble-address> --password-file <spare-owner-file>
python nearby_phone.py --phone iphone --port 19223 --udid <udid> --ios-python <usb-python> --controller http://<spare-ip> --unit <spare-controller-id> --radio <spare-ble-address> --password-file <spare-owner-file>
```

## Android over USB

Use the onboarding debug APK on the bench phone. Open the app and run the pairing script while the labelled spare is in setup. The script prints a local CDP endpoint. The files scenario uses Android DocumentsUI, device accessibility labels and scrcpy 4.0 touch input. The dummy must identify itself as `HQ00000DUMY` in `mk3-bench` mode.

```text
python pair_android.py --serial <adb-serial> --package uk.mjpalmowski.brainzero.configure.onboarding --label <private-unit.json> --owner <private-owner-file>
python qualify_phone.py --cdp <usb-cdp> --unit bz-test-0001 --dummy http://<dummy>
python files_roundtrip.py --cdp <usb-cdp> --serial <adb-serial> --dummy http://<dummy>
```

## iPhone over USB

Install the internal TestFlight build. On a paired developer iPhone, launch the app with its explicit inspection argument. The normal launch keeps inspection disabled. The documented CoreDevice and Web Inspector services provide USB input and web control contexts.

```text
python -m pymobiledevice3 developer core-device launch-application --userspace --kill-existing -- uk.mjpalmowski.brainzero.configure --inspect-dashboard
python -m pymobiledevice3 webinspector cdp --udid <udid> --port 19223
python pair_iphone.py --device <udid> --label <private-unit.json> --owner <private-owner-file>
python ios_webview.py saved
python ios_webview.py state
python iphone_files.py --device <udid> --dummy http://<dummy>
python iphone_settings.py --dummy http://<dummy>
```

The files scenario uses On My iPhone and searches for the exact bench file. Its confirmation requires one changed setting. It checks the inverter image and write counter after restoring the original file. Use `--existing` when resuming after a verified export into that folder. The preference scenario restores each controller value before proceeding. Keep the phone unlocked.

On Windows the iPhone tools use `pymobiledevice3`, `websocket-client`, `requests` and the WinRT bindings for Windows Media OCR, Graphics Imaging, Storage Streams and Globalization. Native sheets are asserted by accessibility labels. For icon-only toolbars the bench profile supplies a normalized hit point, and some text controls use local OCR for hit testing. Images stay in memory. Web and inverter assertions use structured data.

## App and Dashboard navigation

Start on the app workspace with the spare already paired, the phone unlocked and the app language set to English. Use the same forwarded inspector port as the other phone scenarios. This checks that the file controls stay below the pinned bar and that switching controllers releases the open Dashboard.

```text
python navigation.py --phone android --port <webview-port> --name "brain_zero F3:31"
python navigation.py --phone iphone --port 19223 --name "brain_zero F3:31"
```

### iPhone login and return to the app

Start the inspectable TestFlight build on its workspace, with English selected. Run with the USB iPhone Python environment and install `pyelftools` there. The harness serves the compiled firmware login form from the bench computer’s private WLAN address and uses a disposable password. It verifies rejection, successful login to Overview and a requested subpage, the visible page after each login, and the native **Back to app** button.

```text
python iphone_login.py --device <udid> --bind <bench-computer-wlan-ip> --firmware <listener-firmware.elf> --port 19223
```

## Two-phone Bluetooth handoff

Run `invite_phone.py --serial <adb-serial> --port <android-port>` after enrolling Android to check its native confirmation and open the second pairing window. Then enroll the iPhone.

Use the foreground handoff harness with both phones unlocked and their apps in the foreground. Each run waits for the second phone to report that the spare is occupied, triggers the event on the holder and measures time to the first live snapshot on the waiting phone. It also requires two live updates and a battery reading. Use `--prepare` to establish the requested holder before measurement. Unlock the holder before the next run.

```text
python lifecycle_handoff.py --android <adb-serial> --android-port <android-port> --iphone <udid> --ios-python <python-with-pymobiledevice3> --holder android --event background --prepare
```

Repeat with each holder for `background`, `link-loss` and `lock`. Controlled link loss disconnects the holder's native GATT link while its Dashboard stays open. The Android-only `suspend` case pauses the WebView debugger with the connection intact to exercise the controller's foreground timeout.

For a Bluetooth handoff check, enroll both physical phones, connect the iPhone Dashboard and close the Android Dashboard. Run `python two_phones.py --android-port <android-port>` with Web Inspector on the iPhone. The harness checks the waiting message, keeps the holder connected until release, and waits for the other phone to open its live Dashboard without another tap. It repeats with the phones reversed.

## AC input and AC-coupled PV

### Single-phase grid CT

For a Victron CT wired to the MultiPlus-II, open **Dashboard → ESS settings → ESS mode**, select **Victron CT at grid connection** and tap **Save**. Clear the checkbox and save to switch back to internal sensing. The Dashboard reads the stored flag back before confirming the change. **Block grid charging** still allows the battery to absorb surplus PV.

To run the power-flow test against the labelled spare and MK3 dummy, use an unscheduled bench with ESS control access and a grid-connected dummy. Apply the [grid CT fixture patch](vebus-dummy-grid-ct.patch) to the dummy source with the AC/PV patch already applied, build and install the `mk3_bench` firmware, then run the harness:

```text
python grid_ct.py --controller http://<spare> --dummy http://<dummy> --owner <owner-password-file> --dummy-password <dummy-password-file> --output grid-ct-results.json
```

Add `--dashboard-reboot` to test the Dashboard form before and immediately after a spare controller reboot using Playwright and Edge.

The harness compares the dummy's independent utility meter, converter and controller readings within 30 W for five consecutive seconds. It exercises an invisible load with internal sensing, live sensor enable and disable, a repeated save, a grid-side appliance, surplus grid-side PV, a charge ceiling and an explicit import request. It restores the controller settings, dummy branch inputs and byte-identical inverter settings file. Power is simulated, and the VE.Bus exchange runs on the physical bench.

### AC and PV Dashboard controls

The physical MK3 dummy uses the separate bench source tree under `shop/compliance/bench/vebus-dummy`. That tree on the bench already includes the changes. For another copy of the same MK3 source, apply the [dummy firmware and native test patch](vebus-dummy-ac-pv.patch) from the bench repository root, build the `mk3_bench` PlatformIO environment and install through the dummy's firmware page.

Pair one phone to `bz-test-0001` and open its Dashboard. Use the Android port printed by `pair_android.py` or the iPhone Web Inspector port. Run from this directory with a fresh, private baseline filename for each phone.

```text
python ac_pv.py --phone android --port <android-port> --dummy http://<dummy> --dummy-password <password-file> --baseline <android-baseline.json>
python ac_pv.py --phone iphone --port 19223 --dummy http://<dummy> --dummy-password <password-file> --baseline <iphone-baseline.json>
```

The harness temporarily enables ESS control, saves three AC return limits and a PV duration, and operates the normal Dashboard buttons and confirmations. It exercises manual and timed restoration of both controls. Separate SOC and voltage changes on the dummy test each AC return threshold while the other input stays above its threshold. Each observation is a JSON line with the dummy's mains state, grid connection, status words and transition counts. The full run also verifies the original ESS settings, battery inputs, inverter write count and settings-file digest. If USB disconnects, reconnect the same Dashboard and repeat the command with `--restore <baseline.json>`.
