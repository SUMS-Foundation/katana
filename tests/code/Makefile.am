AUTOMAKE_OPTIONS = subdir-objects
bin_PROGRAMS=listsort lebtest configtest peektest
COMMON_CFLAGS=-Wall -g -std=c99 -D_POSIX_SOURCE -D_BSD_SOURCE -D_XOPEN_SOURCE -D_GNU_SOURCE -D_DEFAULT_SOURCE -I $(abs_top_srcdir)/src/
listsort_CFLAGS=$(COMMON_CFLAGS)
lebtest_CFLAGS=$(COMMON_CFLAGS)
configtest_CFLAGS=$(COMMON_CFLAGS) -I $(top_builddir)

listsort_SOURCES=listsort.c ../../src/util/list.c

lebtest_SOURCES=lebtest.c ../../src/leb.c ../../src/util/util.c
lebtest_LDADD=-lm

configtest_SOURCES=configtest.c ../../src/katana_config.c ../../src/util/util.c ../../src/util/logging.c

peektest_CFLAGS=$(COMMON_CFLAGS) -I $(top_builddir)
peektest_SOURCES=peektest.c ../../src/patcher/target.c ../../src/katana_config.c ../../src/util/map.c ../../src/util/hash.c ../../src/util/util.c ../../src/util/logging.c
