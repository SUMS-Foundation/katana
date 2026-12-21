SUBDIRS= src tests doc


TESTS_ENVIRONMENT=PATH=$(PWD):$(PATH) CC="$(CC)"
TESTS=tests/code/listsort tests/code/lebtest tests/code/configtest tests/code/peektest tests/config/config_files_test.sh tests/shell/shell_test.sh tests/dwarfscript/round_trip_test.py tests/patch/patch_test.py ./run_dwarf_tests.sh  ./patch_unit_tests

all-local : src/katana
	if [ ! -x katana ]; then ln -s src/katana katana ;fi

#the archive holds every file of the repository besides the generated ones
dist-hook :
	cd $(srcdir) && git ls-files -z | tar -cf - --null -T - | tar -xf - -C $(abs_top_builddir)/$(distdir)
