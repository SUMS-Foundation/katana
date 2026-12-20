#!/bin/sh
#katana -l must list C and C++ programs built by current compilers,
#which emit .eh_frame but no .debug_frame, also when linked with
#--emit-relocs

for prog in ctest cpptest cpp20test crelocs; do
  for opt in "" "-H"; do
    ../../../katana -l $opt $prog > infolist.out 2>&1 || exit 1
    grep -q "Call Frame Information" infolist.out || exit 1
    grep -q "FDE" infolist.out || exit 1
  done
done
exit 0
