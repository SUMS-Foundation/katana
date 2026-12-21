SUBDIRS= src tests doc


TESTS_ENVIRONMENT=PATH=$(PWD):$(PATH) CC="$(CC)"
TESTS=tests/code/listsort tests/code/lebtest tests/code/configtest tests/code/peektest tests/config/config_files_test.sh tests/shell/shell_test.sh tests/dwarfscript/round_trip_test.py tests/patch/patch_test.py ./run_dwarf_tests.sh  ./patch_unit_tests

EXTRA_DIST=LICENSE KNOWN_BUGS $(TESTS) validator.py tests/hotpatch/check_plt_copy.py tests/patch/case.h tests/patch/cases

all-local : src/katana
	if [ ! -x katana ]; then ln -s src/katana katana ;fi

SIGFILES_GZ=$(DIST_ARCHIVES:.gz=.gz.sig)
SIGFILES_BZ=$(SIGFILES_GZ:.bz2=.bz2.sig)
SIGFILES=$(SIGFILES_BZ) 

release : dist
	stat=`git status -uno -s`; if [[ $$stat ]]; then echo "commit your changes first"; exit 1; fi
	gpg -b $(DIST_ARCHIVES)
	git tag $(PACKAGE_VERSION)
	scp $(DIST_ARCHIVES) $(SIGFILES) electron@dl.sv.nongnu.org:/releases/katana/
	scp $(DIST_ARCHIVES) $SIGFILES) electron100@frs.sourceforge.net:/home/frs/project/katana-patcher/
#TODO: if anyone else ever gains admin rights on the project the
#name above will not always be electron

