# WebServer, patched for brain_zero

Copy of the WebServer library of Arduino-ESP32 2.0.17 (dcc1105b), LGPL-2.1-or-later, copyright Ivan
Grokhotkov and contributors (see the file headers). Being in the project's `lib`, it replaces the
framework's copy. Changed on 22 November 2026:

| Issue | Change |
|---|---|
| CVE-2026-42854 (GHSA-8cmm-3887-r32j, critical): stack overflow before authentication | Boundary limited to 70 characters, fixed-size buffer |
| CVE-2025-53007 (GHSA-5476-9jjq-563m): response splitting | `sendHeader` refuses CR and LF |
| Lines, headers, bodies and argument counts were unbounded | Limits in `Parsing.cpp` |
| A stalled or cut-off form could hold the loop forever | Idle and total deadlines on every read |
| A non-multipart POST to an upload route dereferenced a null upload | The raw-body path is no longer used |
| Upload bodies were read before the password check | `onUploadRequest()` is asked first |

On 30 November 2026, client selection was changed to keep up to three idle browser connections while serving the oldest readable client. Waiting sockets expire after the existing first-data timeout and are released when the listener closes. Request parsing and dispatch remain serial.

Not patched because the firmware does not use them: `authenticate()` (GHSA-w887-pg2w-mfj2,
CVE-2026-42855) and `serveStatic()` (GHSA-vqp8-ppw3-8mc7). `test/security_check.py` fails if either
appears in the firmware source, and fuzzes the parser.
