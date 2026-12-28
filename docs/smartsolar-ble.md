# SmartSolar monitoring on brain_zero

This Rev C preview listens for Victron SmartSolar **Instant Readout** broadcasts from up to four chargers. It uses no additional Bluetooth connections. The charger keeps its own charge settings. Solar telemetry has no path to ESS decisions, VE.Bus writes, battery limits or charger commands.

## Connect a charger

1. Open the charger in VictronConnect. Under **Settings → Product info**, enable **Instant Readout via Bluetooth**. Select **Show** beside **Instant Readout Details**. You need the Bluetooth address and the 32-character hexadecimal key for that charger. The pairing PIN is a different value.
2. Sign in to the local Wi-Fi Remote Console. Open **System → SmartSolar → SmartSolar MPPT · Bluetooth**, or visit [the charger page](http://brain-zero.local/settings/solar). Use a trusted network. The local console uses HTTP.
3. Choose an empty slot, enter the address and key, then select **Save charger**. Disconnect VictronConnect from the charger so it can resume broadcasting. Check the last two address bytes and compare the readings with the device list in VictronConnect. Repeat for the remaining chargers.
4. To rotate a key or replace a unit, open **Replace or remove** and supply both values again. **Remove charger** clears the binding and requests removal of the corresponding MQTT discovery entries. Removing the last charger stops scanning.

Bindings are in the controller's local Preferences storage. Keys are never returned in the status response or published to MQTT. Treat the controller, physical flash and any memory dumps as sensitive. Do not share keys, photographs of the setup codes or dumps. The controller rejects duplicate addresses. The short key check and plausibility checks cannot authenticate a broadcast.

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
