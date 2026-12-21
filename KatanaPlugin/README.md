# KatanaPlugin

KatanaPlugin is a Ghidra extension for Katana. It adds a panel that runs Katana on the program open in Ghidra, emits its `.eh_frame` as Dwarfscript for editing, compiles the edited Dwarfscript and replaces the exception-handling sections, and opens a Katana shell.

Katana itself is built from the top of this repository and is not bundled with the extension. The plugin runs `katana` from `PATH`, or the path set in Edit > Tool Options > Katana.

Build it with Gradle against a Ghidra installation (Ghidra 12.0 or later):

```
gradle -PGHIDRA_INSTALL_DIR=<absolute path to Ghidra>
```

Then install the zip from `dist/` with File > Install Extensions in Ghidra.

Run the tests with:

```
gradle -PGHIDRA_INSTALL_DIR=<absolute path to Ghidra> test
```

`KatanaRoundTripTest` patches a C and a C++ program with Katana and runs them. It needs `katana` on `PATH` (or its path in the `KATANA` environment variable), `cc` and `c++`, and is skipped without them.

`KatanaPluginGhidraTest` loads the plugin into a Ghidra tool and drives its buttons. It needs `katana` on `PATH`, `cc`, `c++` and a display; `xvfb-run -a gradle ... test` works. It is skipped without `katana` and left out on Linux when `DISPLAY` is not set. Its Ghidra settings and temporary files go to `build/test-tmp`.

KatanaPlugin is licensed under the Apache License 2.0 (see `LICENSE`). Katana itself is under the GNU GPL version 2 or later, with Dartmouth College's terms (see `../COPYING`).
