# Katana

Katana is an ELF and DWARF manipulation tool for Linux userland programs. It has two uses:

1. Hot patching. Katana builds a patch object from the old and new object trees of a program and applies it to the running process with ptrace.
2. Exception-handling editing. Katana emits a program's `.eh_frame` and `.gcc_except_table` sections as Dwarfscript (a text form of the DWARF call frame information and exception tables), compiles edited Dwarfscript back, and replaces the sections in the ELF file.

Katana works on object files and executables and needs no access to source code. Its shell follows the style of [ERESI](https://github.com/thorkill/eresi), and it is built as a general ELF manipulation framework that can be extended for other uses.

The `KatanaPlugin/` directory holds a Ghidra extension that runs Katana from inside Ghidra. See [KatanaPlugin/README.md](KatanaPlugin/README.md).

## Building

Katana needs a C and C++ compiler, flex, bison, libelf, libdwarf, libunwind and libreadline. On Ubuntu 24.04:

```sh
sudo apt-get install build-essential flex bison libelf-dev libdwarf-dev libunwind-dev libreadline-dev
./configure CPPFLAGS=-I/usr/include/libdwarf
make LIBS=-lm
```

Ubuntu installs `dwarf.h` under `/usr/include/libdwarf`, hence the `CPPFLAGS` setting. `LIBS=-lm` is needed to link the LEB128 unit test. The binary is `src/katana`.

## Usage

Generate a patch from two object trees, where `EXEC` is the executable whose process will be patched:

```sh
katana -g [-o PATCH_FILE] OLD_OBJECT_TREE NEW_OBJECT_TREE EXEC
```

Apply a patch to a running process. Katana needs the `cap_sys_ptrace` capability or root for this step:

```sh
katana -p PATCH_FILE PID
```

List the contents of a patch:

```sh
katana -l PATCH_FILE
```

Run the Katana shell interactively with `katana`, or run a shell script with `katana SCRIPT`. This script emits a program's exception-handling data as Dwarfscript, compiles it back and saves the result:

```
$e=load "test"
dwarfscript emit ".eh_frame" $e "test.dws"
$ehframe=dwarfscript compile "test.dws"
replace section $e ".eh_frame" $ehframe[0]
replace section $e ".eh_frame_hdr" $ehframe[1]
replace section $e ".gcc_except_table" $ehframe[2]
save $e "test_mod"
```

The shell commands and the Dwarfscript language are described in [doc/katana.org](doc/katana.org) (also as [HTML](doc/katana.html) and [PDF](doc/katana.pdf)), in [doc/language.org](doc/language.org) and in the man page [doc/katana.man](doc/katana.man).

## Testing

```sh
make check LIBS=-lm
```

`make check` runs the LEB128 and list unit tests, the DWARF round-trip tests in `tests/dwarf` and the hot-patching tests in `tests/hotpatch`. The hot-patching tests also need `cap_sys_ptrace` (see `setcap_katana.sh`). With GCC 13.3.0 on Ubuntu 24.04, the unit tests pass, and the DWARF and hot-patching tests fail.

## History and changes

[ChangeLog](ChangeLog) lists every change and release, from 0.1.0b (2010) to the current version.

## References

1. Ashwin Ramaswamy, Sergey Bratus, Sean W. Smith and Michael E. Locasto. "Katana: A Hot Patching Framework for ELF Executables". ARES 2010.
2. Sergey Bratus, James Oakley, Ashwin Ramaswamy, Sean W. Smith and Michael E. Locasto. "Katana: Towards Patching as a Runtime Part of the Compiler-Linker-Loader Toolchain". International Journal of Secure Software Engineering, 2010.
3. James Oakley and Sergey Bratus. "Exploiting the Hard-Working DWARF: Trojan and Exploit Techniques with No Native Executable Code". USENIX WOOT 2011.
4. Rodrigo Rubira Branco, James Oakley and Sergey Bratus. "Overwriting the Exception Handling Cache Pointer: Dwarf Oriented Programming". DEF CON 20, 2012. The slides, the paper and the demos are at [rrbranco/defcon2012](https://github.com/rrbranco/defcon2012).

## Authors and license

See [AUTHORS](AUTHORS). Katana is free software under the GNU General Public License, version 2 or (at your option) any later version, with the Dartmouth College attribution terms. [LICENSE](LICENSE) and [COPYING](COPYING) hold both. KatanaPlugin is under the Apache License 2.0, in [KatanaPlugin/LICENSE](KatanaPlugin/LICENSE).
