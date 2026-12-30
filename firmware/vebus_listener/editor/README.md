# Local inverter editor

The standard listener serves this editor under the Remote Console session at `/configure`. The discovery switch only controls the VictronConnect shortcut. This static page uses the same-origin controller API. The original file, draft and review stay in the tab.

The editor checks the stand-alone profile and field definitions before displaying controls. On Apply it re-reads the current inverter, checks the full configuration, compares the controller's proposed changes to the review and checks the final readback. The controller enforces its own limits. Grid controls are decoded only in profiles where they are active. Unsupported schemas stop at the file tools. Assistant compilation and program changes are outside this editor.

## Maintaining the bundle

Regular PlatformIO builds verify the source and compressed page digest in `build_console.py` and need no Node toolchain. To regenerate after changing the editor, from this directory with Node 22 or later:

```sh
npm ci
npm run build
```

Commit the sources, `editor.html.gz` and `editor.sha256` together. The gzip contains only the bundled client code and markup. Never bundle a settings capture, authorisation file, Wi-Fi configuration or credentials.

The local browser regression uses installed Chrome, a private 2623563 G99 simulator read and its JSON edit plan (batches of `name`, `set` and `rows`). All HTTP requests are intercepted. No device is required. Keep fixtures outside the repository.

```sh
npm test -- /path/to/simulator.rvsc /path/to/plan.json
```

The firmware test `test/vc_discovery_test.cpp` exercises per-device identifiers, LAN boundaries, search packets and the short-lived browser handoff. Build it from the listener directory with a C++17 compiler and `-Isrc`.
