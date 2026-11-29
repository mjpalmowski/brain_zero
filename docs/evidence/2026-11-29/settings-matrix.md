# MultiPlus-II settings upload tests

Tested 19 inverter firmware versions using 22 simulated units with settings limits taken from genuine exports. Release 20261129.1 includes the broader settings-file support and Assistant removal fix qualified here.

| MultiPlus-II model | Inverter firmware | Variable settings per profile, including individual flag bits |
| --- | --- | --- |
| 24/3000/70-32 | 2611552 | 177 |
| 24/5000/120-50 | 2615498 | 174 |
| 48/10000/140-100 | 2627508 | 177 |
| 48/3000/35-2x32 | 2628459 | 171 |
| 48/3000/35-32 | 2629551, 2629552, 2629556, 2629558, 2699502, 2699508, 2699552, 2699562 | 175–178 |
| 48/4k5/55-32 | 2601560 | 177 |
| 48/5000/70-50 | 2623498, 2623552, 2623556, 2623558, 2623563, 2623570 | 174–178 |

## Settings files

Stock Venus uploaded a file changing every variable numeric setting and advertised writable flag bit on each profile. A direct read confirmed every changed word. On the 18 modern firmware versions, a fresh settings download also matched all 192 words. On the legacy 2628459 format the test used direct bus readback of all supported words. The simulator used its own test authorization. With incorrect authorization, Venus sent zero setting writes.

The C++ brain_zero uploader ran 18,118 individual checks. It exercised scalar limits and individual flag changes, detected acknowledgements where the value failed to stick, and refused invalid values and unauthorized edits. It also passed all 44 combined-file tests. Cases count separately for each export. The [per-setting results](settings-matrix.json) identify numeric setting IDs and flag bits.

## Assistant files

Venus installed and replaced synthetic Assistant records. On removal it disabled execution and retained the stored program. On modern profiles the next settings download showed an empty Assistant area. The legacy profile also passed a separate test replacing a longer program with a shorter one.

The existing modern upload implementation reported an interruption during removal. The bench fix disables Assistants, verifies the disabled state and compares every stored program byte with its pre-upload value. A second removal completed without another reset. Deliberately corrupting the final byte made verification fail on every modern fixture. The existing legacy disable workflow already retained the program.

## Scope

The tests cover settings-file transport, authorization, reported limits, storage and readback. The simulated inverters do not generate AC, run the Assistant program, validate a real grid installation or reproduce every physical firmware interlock. Protected changes on real units still require valid authorization. All Venus traffic used a private virtual serial port and D-Bus isolated from the live inverter.

The public ESP32-S3 build with the bench changes compiled at 33.7% static RAM and 84.2% flash. Runtime heap and the BLE build were outside this test.
