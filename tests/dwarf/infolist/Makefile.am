check_PROGRAMS=ctest cpptest crelocs
ctest_CFLAGS=-Wall -g
ctest_SOURCES=ctest.c
cpptest_CXXFLAGS=-Wall -g
cpptest_SOURCES=cpptest.cpp
#keeps relocation sections in the program, like the hot-patch tests
crelocs_CFLAGS=-Wall -g
crelocs_LDFLAGS=-Wl,--emit-relocs
crelocs_SOURCES=ctest.c
