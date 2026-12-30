# SmartSolar monitoring on brain_zero

Rev C listens for Victron SmartSolar **Instant Readout** broadcasts from up to four chargers. The **SmartSolar · DC** tile on Overview shows combined PV power, today's yield, how many chargers are online and any reported faults. Tap it to inspect each charger. The receiver opens no additional Bluetooth connections and sends no commands to the chargers. Monitoring is the default.

## Connect a charger

1. Open the charger in VictronConnect. Under **Settings → Product info**, enable **Instant Readout via Bluetooth**. Select **Show** beside **Instant Readout Details**. You need the Bluetooth address and the 32-character hexadecimal key for that charger. The pairing PIN is a different value.
2. Sign in to the local Wi-Fi Remote Console. Open **System → SmartSolar → SmartSolar MPPT · Bluetooth**, or visit [the charger page](http://brain-zero.local/settings/solar). Use a trusted network. The local console uses HTTP.
3. Choose an empty slot, enter the address and key, then select **Save charger**. Disconnect VictronConnect from the charger so it can resume broadcasting. Check the last two address bytes and compare the readings with the device list in VictronConnect. Repeat for the remaining chargers.
4. To rotate a key or replace a unit, open **Replace or remove** and supply both values again. **Remove charger** clears the binding and requests removal of the corresponding MQTT discovery entries. Removing the last charger stops scanning.

Bindings are in the controller's local Preferences storage. Keys are never returned in the status response or published to MQTT. Treat the controller, physical flash and any memory dumps as sensitive. Do not share keys, photographs of the setup codes or dumps. The controller rejects duplicate addresses. The short key check and plausibility checks cannot authenticate a broadcast.

## Use DC solar after a scheduled charge reaches its target

Only enable this for chargers connected to the same battery as the MultiPlus. Verify each reading first. From the saved home Wi-Fi network, open **SmartSolar → Scheduled charging → Enable solar assistance** and confirm. Adding, replacing or removing any charger switches assistance off. Use **Disable solar assistance** to return to monitoring only.

During an ordinary scheduled hold, brain_zero can reduce grid import to cover measured AC demand with DC solar. At the target it allows up to 80% of qualified DC power, rising to 95% one percentage point above the target. Each charger contributes at most the lower of its PV watts and its measured charge current times battery voltage. The allowance is capped at AC demand and the existing inverter limit. For example, at the target with a 300 W load and 130 W of qualified solar, the allowance is 104 W and the requested import is 196 W.

Every configured charger must have advancing readings, a usable charging state, no reported error and battery voltage within 5% of the inverter battery reading. Assistance expires after five seconds without fresh readings. The ordinary hold then applies even if the tile still shows the last sample. An explicit grid hold, battery protection and existing import, discharge and feed-in limits take precedence. Below the target the existing charge schedule continues unchanged. A 100% target keeps requesting charge throughout the window and never enters a solar hold.

The allowance is an estimate. Conversion losses, other DC loads and changes between broadcasts can still discharge the battery. Keep independent battery and charger protection in place. This feature provides no coordinated current or voltage control of chargers.

Open **Solar priority and surplus · shadow only** to see two estimates. Neither changes any setpoint or switches a load.

- **Suggested grid charging** subtracts qualified solar from the scheduled grid charging component, excluding AC demand. It appears during an eligible scheduled charge.
- **DC solar left after measured AC demand** is calculated before battery charging, conversion losses and other DC loads. It cannot establish available export or detect curtailed generation.

A dash means the estimate is unavailable. A measured zero is shown explicitly.

## Home Assistant

Use the same local broker in Home Assistant and **System → MQTT and Home Assistant**. Set the broker login and enable **Home Assistant discovery** on brain_zero. Use the same discovery prefix in both. No additional custom component, YAML or Bluetooth adapter on the Home Assistant host is needed. This uses the same MQTT discovery mechanism as the Bluetooth battery sensors.

Look under **Settings → Devices & services → MQTT**. Allow the controller time to publish discovery after reconnecting. Slots have stable IDs derived from the board ID and slot number. Replacing a charger in the same slot keeps that slot's history. Each configured slot provides eight sensors.

| Reading | Unit or value |
| --- | --- |
| PV power | W |
| Yield today | kWh, resets with the charger |
| Battery voltage | V |
| Charge current | A, signed |
| Load current | A, where the controller reports it |
| Charge stage | Off, Bulk, Absorption, Float and other supported stages |
| Charger error code | Numeric Victron error, 0 means no error reported |
| Signal strength | dBm |

**SmartSolar combined** provides total PV power and today's total yield. Use individual yield sensors in the Energy dashboard. Adding the combined value as well would double-count production. The combined daily sum has no cumulative statistics because chargers may reset at different times.

The state topic is `<base>/solar`. A single non-retained JSON message holds `mppt1` through `mppt4` and the two totals `power` and `yield_today`. The publishing interval follows the broker setting up to a maximum of five seconds. Each configured input must have a fresh value for a total to be shown. A missing field only invalidates its own metric and matching total. Zero watts is a valid reading. Samples expire after 30 seconds, and sensors also expire after 35 seconds without MQTT updates.

## Troubleshooting and test status

- **Waiting or stale** — check range, Bluetooth, Instant Readout, power and active VictronConnect connections. The receiver pauses for maintenance, settings transfers and restarts. Battery connection attempts can interrupt a scan.
- **Check the key or invalid data** — confirm the correct address/key pair from the same charger. Only the Solar Charger record type is supported. An unknown layout may need a firmware change.
- **No Home Assistant sensors** — check broker access, discovery prefix and controller status. Reconnect to the broker to replay discovery. Keep discovery running while removing a charger so the broker receives the retained deletion messages.

The firmware target is `listener`. From `firmware/vebus_listener`, run `python test/ble/smartsolar_check.py` for the host test and `pio run -e listener` to build the ESP32-S3 image. The host test uses mbedTLS, one [published example](https://github.com/keshavdv/victron-ble/blob/main/tests/test_solar_charger.py), simulated broadcasts and rendered MQTT templates. See [Victron Instant Readout](https://www.victronenergy.com/media/pg/VictronConnect_app/en/stored-trends---instant-readout.html) and [the Solar Charger data format on page 3](https://communityarchive.victronenergy.com/storage/attachments/extra-manufacturer-data-2022-12-14.pdf).

Before release, use a spare Rev C and a test broker. Compare each slot against its own VictronConnect device-list values, including transitions through idle and charging. Verify a missing device withdraws its readings and the aggregate, then recovers independently. Exercise a broker restart, a power cycle, concurrent JK and PACE links, an installer session and a settings transfer. Check Bluetooth reconnects, heap, Wi-Fi stability and VE.Bus timing under load. No physical charger or live Home Assistant installation has been qualified by the host tests.
