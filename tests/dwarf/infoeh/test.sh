#!/bin/sh

../../../katana infoeh.ksh > infoeh.out 2>&1 || exit 1
#the .plt FDE that the linker writes uses DW_CFA_def_cfa_expression
grep -q "DW_CFA_def_cfa_expression" infoeh.out || exit 1
grep -q "cfa = expression" infoeh.out || exit 1
