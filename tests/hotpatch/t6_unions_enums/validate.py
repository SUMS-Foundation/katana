#File: validate.py
#Author: James Oakley
#Copyright (C): 2010 Dartmouth College
#License: GNU General Public License
#Date, March, 2010
#Description: validate the output of a single unit test for katana

from validate_common import checkLog

def validate(logname):
  return checkLog(logname,[
    r"has pid \d+",
    r"alpha is 42",
    r"beta lives at 0x(?P<beta>[0-9a-f]+)",
    r"beta: 43, 44",
    r"gamma idx is 45",
    r"gamma\.foo lives at 0x(?P<gamma>[0-9a-f]+)",
    r"gamma\.foo: 43, 46",
    #delta is new
    r"delta idx is 1",
    r"delta\.foo1 lives at 0x(?P<delta1>[0-9a-f]+)",
    r"delta\.foo1: NULL, 2",
    r"delta\.foo2 lives at 0x(?P<delta2>[0-9a-f]+)",
    r"delta\.foo2: NULL, 3",
    r"sizeof\(Baz\) is (?P<size>\d+)",
  ],changed={"beta":None,"gamma":None,"size":("12|24","20|40")})#i386 or x86-64
