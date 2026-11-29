# MultiPlus-II live controls on the Venus simulator

Stock Venus v3.64 (`mk2-dbus` sha256 `bb4f66da146af7bf…`) ran against 21 single-unit fixtures with genuine identities and setting descriptors, each in a private mount, network and D-Bus namespace with a synthetic ESS Assistant layout (header 130). For each fixture the test set every live control Venus publishes and recorded the commands it sent. The raw report SHA-256 is `395265b73c5535d3…`.

| Control (Venus D-Bus) | Venus command on every fixture | brain_zero frame (`requester.cpp`) | Result |
| --- | --- | --- | --- |
| `/Mode` 1, 2, 4, 3 | `3f 05/06/04/07 00 00 00` | `OPERATE` MODE `3F <4..7> 00 00 00` | identical on all fixtures |
| `/Ac/ActiveIn/CurrentLimit` 10, 16.5, 50 A | `3f c0 71 64 00`, `a5 00`, `f4 01` | `OPERATE` CURRENT `3F C0 71 <deci-amps>` | identical on all fixtures |
| `/VebusSetChargeState` 1 | Winmon `0e 01` | `OPERATE` EQUALIZE `0E 01 00` | identical (MK3 pads the last byte) |
| `/PvInverter/Disable` 1, 0 | Winmon `37 00 84 08 30`, `37 00 84 00 30` | `PV_WRITE` ESS flag word `\| 0x0008` | identical on all fixtures |
| `/Ac/Control/IgnoreAcIn1` | not published | `AC_WRITE` RAM `0x17` | not tested: Venus enables it from the unit's RAM-info reply, which the simulator cannot supply |

Venus reported `/ModeIsAdjustable` and `/Ac/ActiveIn/CurrentLimitIsAdjustable` = 1 on every fixture and wrote no persistent setting.

Fixtures: `2601560`, `2611552`, `2615498-07c07fbe`, `2623498-b421965d`, `2623552-5e6ba77e`, `2623556-c30b6bf1`, `2623558-a5681756`, `2623563`, `2623570-b8162401`, `2627508-8cb2f3db`, `2629551-22f6e4b3`, `2629551-5f9682dd`, `2629552-714b8e91`, `2629552-f8191f31`, `2629556`, `2629558-26b99d0e`, `2699502-1a32d2df`, `2699508-8ec1c18a`, `2699552-ada9451e`, `2699552-bfabf22f`, `2699562-9397a4a5`. The legacy `2628459` profile uses another format and is not included.

## Scope

The simulated inverters do not run the ESS Assistant, switch the transfer relay, change the inverter state or shift the AC frequency. The test shows that stock Venus uses the same commands for every listed firmware and that brain_zero's commands are byte-identical to them. It does not show the inverter's physical response. Ignore AC was verified on 2623563 hardware with ESS active on 1 November 2026: AC-in opened after 2.1 s with AC-out and loads uninterrupted and no alarms, and reconnected 14.3 s after release with settings unchanged. Build console-preview-20261129.2 enables Ignore AC, PV disable, mode, input current limit and charge-state changes on 2623570 for a live check on the installation against that reference.

## Live test on the 2623570 installation

Build console-preview-20261129.3 on the single MultiPlus-II 48/5000/70-50 (firmware 2623570, ESS active), sampled every 0.5 s ([live-test-2623570.json](live-test-2623570.json)):

| Control | Result |
| --- | --- |
| Charger page charging power | Range shown; 3500 W gave 67 A; fresh readback matched, no EEPROM write |
| AC input current limit 50 → 16 → 50 A | Each confirmed by the inverter within 1.5 s |
| Mode On → Charger only → On | Each confirmed within 1.5 s; AC-out uninterrupted |
| Ignore AC | Islanded within 1.2 s (563: 2.1 s); RAM 0x0B ignore bit 0x10 as on 563; loads uninterrupted |
| PV disable while islanded | Flag 0x0008 set in 0.6 s, restored after the 60 s duration |
| Return to grid | Relay closed 6.3 s after release (563 with Venus: 14.3 s); ESS resumed after the 3 s confirmation |

Equalize, VE.Bus restart/redetect and PowerAssist changes were not exercised.

## Opened for every simulated firmware

After the 2623570 live test, console-preview-20261129.4 enables live controls, Ignore AC and the stored charger
profile on all 18 firmware revisions in the table above. Ignore AC follows the live-write qualification instead of
the 48/5000 family; its reconnect voltage range follows the model's battery voltage (24 V models need a 24 V
reconnect setting before Ignore AC starts). Legacy 2628459 keeps settings-only access until it has its own
live-controls simulation.
