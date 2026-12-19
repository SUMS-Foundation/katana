# KatanaPlugin

KatanaPlugin is a Ghidra extension for Katana. It adds a panel that runs Katana on the program open in Ghidra, emits its `.eh_frame` as Dwarfscript for editing, compiles the edited Dwarfscript and replaces the section, and opens a Katana shell.

Build it with Gradle against a Ghidra installation:

```
gradle -PGHIDRA_INSTALL_DIR=<absolute path to Ghidra>
```

Then install the zip from `dist/` with File > Install Extensions in Ghidra.
