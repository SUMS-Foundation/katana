include ../../Makefile_vars
#malloc comes from a library with DT_GNU_HASH only (see gnuhashalloc.c)
AM_CFLAGS+=-DGNUHASH_ALLOC
check_PROGRAMS=test
test_SOURCES=main.c
test_DEPENDENCIES=libgnuhashalloc.so
test_LDADD=-lgnuhashalloc
test_LDFLAGS=-L. -Wl,-rpath,'$$ORIGIN'
CLEANFILES=libgnuhashalloc.so
libgnuhashalloc.so: $(srcdir)/../gnuhashalloc.c
	$(CC) -shared -fPIC -O2 -Wl,--hash-style=gnu -o $@ $<
