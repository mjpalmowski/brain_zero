# mDNS, patched for brain_zero

ESP-IDF 4.4.6 `components/mdns` (Apache-2.0, Espressif Systems; see the file headers), linked in
place of the SDK's prebuilt `libmdns.a`.

CVE-2026-64860 (GHSA-7fpr-vjw5-2c86): one crafted multicast packet could exhaust the 4 KiB mDNS
task stack through nested compression pointers. They are now followed at most 16 deep, as upstream
1.11.2 does, and the second pointer byte is bounds-checked. `test/security_check.py` tests this.
