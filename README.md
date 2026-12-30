# brain_zero

brain_zero is a Wi-Fi dongle for Victron MultiPlus-II inverter/chargers. It plugs into the inverter’s VE.Bus port and gives you a local dashboard. On supported firmware, it can also control ESS and read or write stored inverter settings.

<img src="images/brain-zero-on-inverter.webp" alt="brain_zero in its black enclosure on top of a blue Victron inverter, connected by a yellow VE.Bus cable" width="500">

[Check inverter compatibility](https://brain-zero.com/#compatibility) · [UK bundle · £49.99](https://brain-zero.com/products/uk/bundle/?lang=en&utm_source=github&utm_medium=readme&utm_campaign=kit-uk) · [EU bundle · €49.99](https://brain-zero.com/products/eu/bundle/?utm_source=github&utm_medium=readme&utm_campaign=kit-eu)

The bundle includes the board with firmware installed, the enclosure and a 15 cm RJ45 cable. Standard delivery is included. [Watch the setup demo](https://brain-zero.com/en/getting-started/#video).

## Software

The [brain_zero firmware source](firmware/vebus_listener) lives in this repository. [GitHub Releases](https://github.com/mjpalmowski/brain_zero/releases) provide only the OTA `firmware.bin` for brain_zero devices. For other hardware, [compile the software from this repository](firmware/vebus_listener#build) with the board and pin configuration for your hardware.

Get the mobile app for [Android on Google Play](https://play.google.com/store/apps/details?id=uk.mjpalmowski.brainzero.configure) or [iOS on the App Store](https://apps.apple.com/app/brain-zero/id6838368852). You can also use the local dashboard in a browser. Firmware built from this branch offers an optional [VictronConnect shortcut over local Wi-Fi](firmware/vebus_listener#victronconnect-on-the-local-network).

All brain_zero devices use the same firmware. Optional external-battery SOC and voltage, plus external charging-current measurements, can be supplied over MQTT and configured at runtime. [Home Assistant](home-assistant/custom_components/brain_zero) owns installation-specific overnight and free-power plans and coordinates external chargers. Its optional adapter imports existing plans and preserves entity IDs when migrating from earlier firmware.

A new brain_zero opens its own setup network. The network name and password are on its label, with a QR code for both. Join it and open `http://192.168.4.1` to set a Remote Console password. Until you do, the dashboard, controls, API and MQTT stay locked. The password can be changed but not switched off. Then open **System → Connectivity → Wi-Fi**, enter your 2.4 GHz home network and select **Test connection**. Switch your phone back to your home Wi-Fi, open `http://brain-zero.local/settings` and select **Save** within 90 seconds. The setup network then closes. A board you build yourself has no setup network: it joins the Wi-Fi in `wifi_secrets.h`, and the first visit to `http://brain-zero.local` asks for the password. See [Remote Console password](firmware/vebus_listener#remote-console-password).

The screenshots show the local web interface with example data. Select a screenshot to open it full size.

**Dashboard** · Battery state of charge and live AC and DC measurements.

[![brain_zero dashboard with battery and inverter gauges](images/dashboard.png)](images/dashboard.png)

| ESS settings | Inverter controls |
| --- | --- |
| Grid setpoint, charge and discharge limits, and scheduled charge levels. | Operating mode, AC input current limit, and feedback from VE.Bus. |
| [![ESS settings with scheduled charge levels](images/ess.png)](images/ess.png) | [![Inverter status and controls](images/inverter.png)](images/inverter.png) |

| Inverter settings | Diagnostics |
| --- | --- |
| Read the inverter setup and download or upload a VEConfigure settings file. | See live measurements, ESS decisions, and connection health. |
| [![Inverter settings with backup and restore](images/multi-settings.png)](images/multi-settings.png) | [![Diagnostics showing readings and ESS decisions](images/diagnostics.png)](images/diagnostics.png) |

## MultiPlus-II compatibility

On the single-inverter 230 V systems below, brain_zero can run ESS, change inverter and charger settings, and upload Assistant changes. Match the model and firmware number to your inverter.

<table aria-label="MultiPlus-II compatibility by firmware">
  <thead><tr><th scope="col">MultiPlus-II model</th><th scope="col">Supported inverter firmware</th></tr></thead>
  <tbody>
    <tr><th scope="row">24/3000/70-32</th><td><code>2611552</code></td></tr>
    <tr><th scope="row">24/5000/120-50</th><td><code>2615498</code></td></tr>
    <tr><th scope="row">48/3000/35-32</th><td><code>2629551</code>, <code>2629552</code>, <code>2629556</code>, <code>2629558</code>, <code>2629568</code>, <code>2699502</code>, <code>2699508</code>, <code>2699552</code>, <code>2699562</code></td></tr>
    <tr><th scope="row">48/3000/35-2x32</th><td><code>2628459</code></td></tr>
    <tr><th scope="row">48/4k5/55-32</th><td><code>2601560</code></td></tr>
    <tr><th scope="row">48/5000/70-50</th><td><code>2623498</code>, <code>2623552</code>, <code>2623556</code>, <code>2623558</code>, <code>2623563</code>, <code>2623570</code></td></tr>
    <tr><th scope="row">48/10000/140-100</th><td><code>2627508</code></td></tr>
  </tbody>
</table>

brain_zero checks your settings file against the limits reported by your inverter. Protected settings require authorization in VEConfigure.

**Adding the ESS Assistant with VEConfigure.** You can use brain_zero to download your settings, add ESS in Victron’s VEConfigure and upload the edited file.

1. In the brain_zero web app, open the MultiPlus configuration files page under **System** and choose **Download settings**. Keep the original `.rvsc` as a backup.
2. Open a copy in Victron’s **VEConfigure 3 for Windows**. If Virtual Switch is enabled, select **Do not use VS**. Under **Assistants**, add **ESS (Energy Storage System)** and finish the wizard. Close VEConfigure and choose **Yes** to save the edited `.rvsc`.
3. Return to **Upload settings** on the same brain_zero page and select the edited copy for that inverter. Review the changes, then choose **Apply settings** when a brief AC output interruption is acceptable. The MultiPlus restarts. Keep brain_zero powered during the restart.

For inverter firmware **2611552**, **2629556** or **2601560**, you can also add ESS directly in the app. To do so, open **Assistants** in brain_zero, choose **Disable Virtual Switch** if prompted, then select **ESS → Add & set up**.

[Compatibility test results](docs/evidence/2026-11-29/settings-matrix.md) · [2629568 simulator results](docs/evidence/2026-12-13/2629568.md)

**New in development firmware 20261128.19.** The revisions below support ESS on a standalone unit with an active ESS Assistant. A settings file can change **absorption voltage, float voltage and maximum charge current** within the limits read from that inverter. Changes to protected settings, Assistants or settings that require a restart are blocked. These profiles have passed simulator tests and await physical confirmation.

| MultiPlus-II | Additional firmware revisions |
| --- | --- |
| 24/5000/120-50 | `2615498` |
| 48/3000/35-32 | `2629551`, `2629552`, `2629558`, `2699502`, `2699508`, `2699552`, `2699562` |
| 48/5000/70-50 | `2623498`, `2623552`, `2623558` |
| 48/10000/140-100 | `2627508` |

[Venus Pi qualification results for these firmware revisions](docs/evidence/2026-11-28/owner-profile-qualification.json)

### Firmware we’d like to support

> ✅ **MultiPlus-II 48/3000/35-32 — 2629568** received and supported! Thanks to our first community contributor for sharing their settings profile! 🎉

We’d like settings files for the models below, especially **24/3000/70-32 on 2611556** and **48/4k5/55-32 on 2601570**. If you have one of these or another unlisted version, [send us a compatibility profile](#share-a-compatibility-profile).

| Other models | Firmware wanted |
| --- | --- |
| MultiPlus-II 48/6k5/100-50 | `2602570` |
| MultiPlus-II 48/3000/35-32 | `2629570` |
| MultiPlus-II 48/8000/110-100 | `2621570` |
| MultiPlus-II 12/3000/120-32 | `2605558` |
| MultiPlus-II 48/10000/140-100 | `2627570` |
| MultiPlus-II 24/5000/120-50 | `2615559` |
| MultiPlus-II 48/15000/200-100 | `2619570` |

## Hardware

![3D rendering of the populated brain_zero Rev C board](images/brain-zero-rev-c.png)

brain_zero boards ship with the software pre-installed. Open **System → Firmware update** and choose **Check for updates** to install a newer build over Wi-Fi. Older builds need a one-time manual upload from [GitHub Releases](https://github.com/mjpalmowski/brain_zero/releases).

Order the DIY board kit, enclosure or bundle from the [UK shop (£)](https://brain-zero.com/?country=GB#shop) or the [EU shop (€)](https://brain-zero.com/?country=EU#shop).

The Rev C snap-fit enclosure can be printed in PETG. Each version includes a base STL, a smooth lid STL, and matching two-colour SVG artwork.

- [Version A](hardware/enclosure/version-a) has a recessed RJ45 socket.
- [Version B](hardware/enclosure/version-b) brings the RJ45 face flush with the front panel.

Use the base and lid from the same version. See the [Bambu Studio placement guide](hardware/enclosure/BAMBU-PLACEMENT.txt) and [artwork preview](hardware/enclosure/placement-preview.png).

### DIY hardware

Follow the [5 V ESP32-S3 DIY build tutorial](docs/diy-esp32-s3.md) for parts, a connection diagram, USB programming and setup with a 3.3 V RS485 module.

For a DIY hardware solution, see [pv-baxi/esp32ess](https://github.com/pv-baxi/esp32ess). Its [hardware guide](https://github.com/pv-baxi/esp32ess/blob/main/docs/README.md) describes an ESP32-to-VE.Bus interface for a single MultiPlus-II. It’s a separate project with its own firmware.

## Share a compatibility profile

brain_zero can create a shareable compatibility profile directly from your inverter. We aim to add support within **48 hours** of receiving a valid `compatibility.json`, once we’ve verified ESS control and stored inverter settings writes for your exact model and firmware.

**Inverter/firmware not supported?** Submit your inverter data from inside brain_zero and we’ll work on adding support.

With brain_zero connected to your inverter, open **System → Inverter settings**, enter your inverter model, and select **Submit to developer**. The app reads a fresh sanitized compatibility profile, sends it directly to our server, and shows your submission reference. No file download, website form or GitHub account is needed. Reading and submitting the profile does not change inverter settings.

The profile includes firmware and settings limits for testing. It leaves out your serial number, unit ID, embedded credentials, saved settings and Assistant contents. Submissions and their reports are stored privately. No contact details are requested in the app.

### Submit a profile from a .rvsc backup

You can contribute before buying a brain_zero. Open [the compatibility submission page](https://brain-zero.com/compatibility/), select a current `.rvsc` backup and choose **Submit profile**. The form preselects the detected inverter model. Confirm the model and system layout before submitting. For matching 230 V MultiPlus-II units in parallel or three-phase installations, select the complete VRM `.rvms` export. Profiles record the number of units on each phase. The offline report describes shared inverter settings. Your browser converts the backup locally and sends only the sanitized profile directly to our private submission service. The original file and its filename stay on your computer. You do not need to download a tool or use a GitHub account.

The sanitizer removes serial numbers, unit IDs, authorization data, timestamps, saved settings and Assistant contents. The server validates the profile again before queuing it for VEConfigure analysis. Keep the submission reference shown after a successful upload. See [how to obtain a current backup](#download-a-current-rvsc-backup).

### Optional GitHub issue submission

For a public developer contribution, attach only a sanitized `compatibility.json` to the [compatibility issue form](https://github.com/mjpalmowski/brain_zero/issues/new?template=compatibility.yml). Download it from **System → Inverter settings → Download compatibility profile** in brain_zero, or use the local browser sanitizer below. For direct private submission of a `.rvsc` backup, use [brain-zero.com](https://brain-zero.com/compatibility/).

**Do not attach the original `.rvsc` or a ZIP.** A backup contains your inverter serial number and configuration; files saved after unlocking protected settings may also contain settings-authorization data. This authorizes protected inverter settings, rather than your VRM login, Wi-Fi password or MQTT credentials. The sanitizer removes serial numbers, unit IDs, authorization data, timestamps, saved settings and Assistant contents before you upload anything.

Download the [local browser sanitizer](tools/rvsc-sanitizer.html) with **Download raw file**, then open the saved HTML file in your browser. Select your `.rvsc` and save the generated `compatibility.json`. The tool works offline, makes no network requests and keeps the original file on your computer. Use the exact generic filename `compatibility.json`; do not put serial numbers in filenames, issue titles or text.

GitHub issues and attachments are public. Files are [uploaded immediately](https://docs.github.com/en/get-started/writing-on-github/working-with-advanced-formatting/attaching-files), before a workflow can sanitize them. [Removing an attachment link does not delete the stored file](https://docs.github.com/en/authentication/keeping-your-account-and-data-secure/about-anonymized-urls#removing-github-hosted-attachments); contact GitHub Support if you previously uploaded an original backup. The workflow accepts only sanitized profiles and validates their allowed fields again before publishing reports.

#### Download a current .rvsc backup

For a system connected to VRM through a GX device such as a Cerbo GX:

1. Check that the GX device is online in VRM and its **Settings → VRM online portal → VRM Portal** access mode is **Full**.
2. Open your installation in [VRM](https://vrm.victronenergy.com/), select **Device list**, and open **Remote VEConfigure** at the bottom.
3. Choose **Download** and wait for the system to read the inverter's current settings.
4. Save the downloaded `.rvsc` file unchanged on your computer. Select it on [the compatibility submission page](https://brain-zero.com/compatibility/) to sanitize and submit it directly. Keep the original backup local.

Download immediately before submitting, using the inverter's currently installed firmware. Repeat the download after firmware or settings changes. You only need to download the settings for this submission. See [Victron's Remote VEConfigure instructions](https://www.victronenergy.com/media/pg/VRM_Portal_manual/en/remote-veconfigure.html).

If your system has no GX/VRM connection, your installer may be able to provide a current `.rvsc` backup. VEConfigure's local **File → Save As** creates a `.vsc`, which is a different format; changing its extension does not convert it.

The project owner reviews each submission before authorizing VEConfigure processing. For a public issue, the owner starts the [public intake workflow](https://github.com/mjpalmowski/brain_zero/actions/workflows/compatibility-intake.yml) with the issue number and reviewed `compatibility.json` attachment link. Its reports appear under **Artifacts**. For submissions through brain_zero, the owner approves the profile in the private admin page and receives the report there. The VEConfigure fixture uses a fixed artificial identity with default settings.

<details>
<summary>Python alternative to the local browser sanitizer</summary>

You can also create `compatibility.json` from your `.rvsc` with the [local exporter](tools/export_compatibility.py). Select **Download raw file** and use Python 3.10 or later with the command below. On Windows, you can use `py -3` in place of `python3`.

```sh
python3 export_compatibility.py "path/to/backup.rvsc" --output compatibility.json
```

</details>

## License

brain_zero is available under the [MIT License](LICENSE). The firmware [third-party notices](firmware/vebus_listener#third-party-notices) list the terms that apply to included components.
