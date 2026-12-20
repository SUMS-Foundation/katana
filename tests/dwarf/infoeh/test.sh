#!/bin/sh

check()
{
  if [ $? -ne 0 ]; then
    exit 1
  fi
}

../../../katana infoeh.ksh > infoeh.out 2>&1
check
#the .plt FDE that the linker writes uses DW_CFA_def_cfa_expression
grep -q "DW_CFA_def_cfa_expression" infoeh.out
check
grep -q "cfa = expression" infoeh.out
check
