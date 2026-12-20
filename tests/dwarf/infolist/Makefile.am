check_PROGRAMS=ctest cpptest cpp20test crelocs
ctest_CFLAGS=-Wall -g
ctest_SOURCES=ctest.c
cpptest_CXXFLAGS=-Wall -g
cpptest_SOURCES=cpptest.cpp
#Katana tells C++ from C by DW_AT_language. Newer standards may get
#language codes of their own
cpp20test_CXXFLAGS=-Wall -g -std=c++20
cpp20test_SOURCES=cpptest.cpp
#keeps relocation sections in the program, like the hot-patch tests
crelocs_CFLAGS=-Wall -g
crelocs_LDFLAGS=-Wl,--emit-relocs
crelocs_SOURCES=ctest.c
