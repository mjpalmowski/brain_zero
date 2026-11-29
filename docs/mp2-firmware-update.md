# MultiPlus-II firmware update and recovery

## What happened on 28 November 2026

The single 230 V MultiPlus-II 48/5000/70-50 went from 2623563 to 2623570. The Venus Pi had separate battery power. Its physical MK3 remained connected to this inverter. Times below are London time.

| Time | Evidence | What it establishes |
| --- | --- | --- |
| 15:18:28 | Venus started the job and read its system configuration. A 563 settings export and native VEConfigure backup already existed. | Both the system configuration and the user's settings were available for recovery. They serve different purposes. |
| 15:18:33–15:21:48 | Three launches of vendor updater 1.14, with extra diagnostic logging. Peak progress was 96%, 91% and 91%. Each emitted a code-programming completion message. | Communication advanced past initial setup. None of these messages verified that the inverter could boot or supply AC. |
| 15:21:48–15:22:23 | Venus announced a system-configuration restore, emitted error 733 and finished unsuccessfully. The owner reported AC off and four solid LEDs. | AC interruption during an update is expected. Failure to return to verified service was the incident. The LED report alone does not establish battery failure or hardware damage. |
| 15:35:53–15:37:24 | On the same Pi and MK3, the official 1.19 updater ran once at normal verbosity against the product-checked 570 image. It reached 100%, exited zero, and the protected system-configuration restore exited zero. | This combination recovered the unit. The version, logging and launch path changed together. Their individual effects remain unknown. |
| 15:38–15:44 | A fresh 570 default template was downloaded. VEConfigure migrated the saved settings into it. Venus uploaded the result and a separate download was compared with the backup. | The defaults differed in 13 of 192 words and 1,898 of 2,816 Assistant bytes. After restoration both difference counts were zero. |
| 15:44 and later | Venus reported 570, grid connected, about 239 V on AC-out, VE.Bus error 0 and ESS Assistant ID 5. Rev C subsequently discovered the ESS layout and the inverter acknowledged its runtime writes. | Firmware boot, restoration and return of control were checked separately. The enabled 23:30–05:30 schedule and 60% target were verified outside the charging window. |

The installed Venus wrapper can attempt a protected restore on its failure path. A restore stage in the log therefore does not prove flashing succeeded. Error 733 is a wrapper error. Our old recorder extracted only unsigned exit codes, discarded the free-text error and did not persist a signed child status. That loses negative POSIX return codes. There is no surviving exact signal or failing instruction in this record. Nothing here establishes a bad image, a failed setup exchange or a DC brownout.

## Safeguards for the updater

1. **Before interrupting AC**, identify the live unit by product, full source firmware, unit ID, serial and topology. Validate the manufacturer image for the target product and pin its digest to trusted release metadata. Stage it locally. Capture a fresh complete settings backup, a migration-ready copy and protected system configuration. Keep a second copy off the updater. Capture the intended ESS controller and schedule. Qualify the restore tool and target ESS support before offering the transition.
2. **Agree how power will be maintained.** Confirm the DC supply and that the updater, its interface and its recovery path can stay powered for the outage. An RJ45-powered Rev C needs its power continuity established for this particular operation. If the browser or router disappears the local job must continue. Confirm the AC outage is acceptable, AC-out solar is isolated and the bus topology supports the chosen vendor path. A reading of 0 W alone cannot confirm PV isolation.
3. **Give one process the bus.** Quiesce ESS, pending writes, maintenance actions and other masters. Record the job, hardware identity, image digest and recovery materials durably before the first destructive action. After an unexpected reboot, reopen that job in recovery. An expired browser session or the ten-minute dongle OTA switch must never resume ESS against an inverter with unknown settings.
4. **Record the actual outcome of each operation.** Keep the attempt number, stage, signed process status or signal, time and last progress. Save no setup payloads or embedded credentials. Treat timeouts and lost contact as unknown outcomes. Never start a second flash on a reconnect or retry button until a fresh observation establishes the inverter's state. Keep the vendor's pending recovery state intact. If 570 is already running, continue with restoration.
5. **Restore in two stages.** Preserve Victron's protected system-configuration restore and charging safeguards. Obtain a fresh template from the same unit on the target firmware. Migrate the original settings with VEConfigure and check the converted candidate before uploading. Differences in the target firmware's descriptors require evaluation against that target. This specific transition preserved every saved word and the full Assistant. Other migrations need their own acceptance criteria.
6. **Return one controller to service.** Independently download the restored settings, verify both identities, the target schema, saved values and Assistant enable state and contents. Check live AC-out against the installation's expected state, grid status, VE.Bus errors and ESS layout. Only then restore the chosen controller and verify acknowledgements and its local-time schedule. A failed check leaves a visible recovery stage with the backups available.

Victron documents the outage, independent GX power, AC-out PV isolation, factory defaults and settings migration in its [remote VE.Bus update guide](https://www.victronenergy.com/live/venus-os:remote_ve.bus_firmware_updates).

## Run the restore-file checks offline

From the repository root, using Python 3.11+ and a C++17 compiler in Bash. The Python check pins the exact image that recovered this inverter and checks the source backup format. Live unit identity and backup freshness still need to be established at acquisition.

```sh
python tools/mp2_update_preflight.py 2623570.vff before-563.rvsc
src=firmware/vebus_listener/src
c++ -std=c++17 -I"$src" tools/mp2_update_verify.cpp "$src"/{rvsc,charger_settings,inverter_controls,vebus_state}.cpp -o mp2-verify
./mp2-verify before-563.rvsc defaults-570.rvsc migrated-570.rvsc
./mp2-verify before-563.rvsc defaults-570.rvsc migrated-570.rvsc fresh-readback-570.rvsc
c++ -std=c++17 -I"$src" firmware/vebus_listener/test/mp2_update_restore_test.cpp -o mp2-restore-test
./mp2-restore-test
```

The first command that runs the verifier checks the converted file before upload. The second also checks the readback. The acquisition step must obtain that last file independently from the inverter. File contents alone cannot prove where or when a file was read. The verifier uses the firmware's RVSC parser, operates on local files and prints no unit identifiers or settings values.

## Recovery trial on the physical dummy

The Venus Pi ran the [recovery coordinator](../tools/mp2_recovery.py) with its MK3 cabled only to the bench dummy. The journal binds the job to one unit and the digests of the inputs. Each restart reads the firmware again. An incomplete transfer with 563 still running requires explicit retry. Observing 570 latches the job into restoration. A verified job reports subsequent configuration changes for review.

| Interruption | Observation on restart | Outcome |
| --- | --- | --- |
| Worker exited after staging 33,792 VFF bytes on the dummy | 563 still running, one transfer started, zero committed | Automatic retry held. An explicit retry completed one simulated flash. |
| Worker exited after commit, before recording the boot | Same unit running 570 with its captured defaults | Restored settings without starting another image transfer. |
| Stock Venus settings writer killed during an MK3 upload | Two of the 13 changed words already restored. Eleven differences and 1,898 differing Assistant bytes remained. | Recovery reran the settings upload. The stock writer exited zero. The programming counter stayed unchanged. |

An independent native Venus download through the physical MK3, after a restart of the dummy, matched the source's 192 settings, Assistant enable state and all 2,816 Assistant bytes, and the target descriptor table. A separate MK3 reader compared the 1,792-byte grid table. The fixture used the installation's settings with a synthetic serial and unit ID.

The dummy stages the exact VFF in its own flash and boots the captured default settings after verifying the complete image. It runs ESP32 bench firmware throughout. The protected system-configuration stage is represented by that fixture. Real PIC bootloader writes, loss of DC power during erase, protected system-configuration recovery and competing-master behavior during an update remain unqualified.

## Standalone brain_zero bench preflight

Build the separate ESP32-S3 bench image with `pio run -d firmware/vebus_listener -e listener_mp2_bench`. On a spare controller connected only to the dummy, sign in as owner and obtain a complete settings read. Within 30 seconds of its completion, POST the VFF as one multipart file to `/api/firmware/mp2/preflight` using the controller's local origin and owner session. The handler streams SHA-256 over the file in RAM and compares the size and digest with the pinned official 2623570 image.

The response reports the image match and the controller's observation separately. A complete read from the current bus session must identify the synthetic serial, four-byte unit ID and firmware. Observing 563 yields `source_confirmed`. Observing 570 yields `target_booted_check_restore`. A missing or stale identity requires another read. The endpoint always reports `programming_available: false`.

The Venus Pi ran the native preflight tests against the original 82,084-byte VFF, a mismatched length, and a same-length image with one changed byte. The identity tests covered the source and target firmware, a stale read, unexpected firmware, a different serial and a different unit ID. The Pi independently saw the physical dummy on 570. Its USB capture recorded ordinary MK3 traffic. A standalone programming run still needs an embedded programming transport and a separately connected updater board.

### Firmware programming on Rev C

The separate spare has since read the isolated dummy at both 2623563 and 2623570. A PicoScope on the Pi captured each application version query and its checksum-valid reply while the MK3 was disconnected.

The separate bench build also accepts an owner-authenticated multipart POST to `/api/firmware/mp2/stage` after a fresh full read of the 563 dummy. It caches the pinned VFF in reserved bench storage at the end of the known Rev C data partition. Both application slots and the factory sectors are outside this region. A GET of the same endpoint rehashes the entire stored image from flash. It reports the target only when the length and digest match. A dropped upload can be retried, and a rejected upload preserves a previously verified image. The endpoint does not issue a programming command.

The Victron package that recovered the real 48/5000 is `vebus-updater 1.19-r0`. The ARM package contains `/usr/bin/vbdup` and declares dependencies on glibc and libevent. Its control record identifies the recipe as `meta-victronenergy-private:recipes-ve/vebus-updater_1.19.bb` and labels the package MIT. Its corresponding development package has an empty data archive. The public release package index and public Yocto layer did not supply a portable updater or ESP32 build. The packaging label alone does not establish availability of the source or the terms for an embedded distribution. [Release feed](https://updates.victronenergy.com/feeds/venus/release/packages/scarthgap/cortexa7hf-neon-vfpv4/) · [Victron's public build layer](https://github.com/victronenergy/meta-victronenergy)

**Request for the updater maintainer**

> We are developing brain_zero, an ESP32-S3 dongle for single MultiPlus-II systems. We have a 48/5000 bench fixture, independent bus capture, and a verified settings migration for 2623563 to 2623570. Does Victron offer a portable programming core, OEM library, or documented firmware-update interface for this product? Can it run over a directly attached RS-485 transceiver, or does it require an MK3? We also need the supported method for protected system-configuration backup and restore, bootloader compatibility checks, and terms for distributing an embedded build.

The software integrator programme provides a public contact channel. This request has not been sent. [Victron Professional](https://professional.victronenergy.com/app/software-integrators-program)
