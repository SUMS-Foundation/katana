#File: validate.py
#Author: James Oakley
#Copyright (C): 2010 Dartmouth College
#License: GNU General Public License
#Date, February, 2010
#Description: validate the output of a single unit test for katana

from validate_common import checkLog

def validate(logname):
  return checkLog(logname,[
    r"has pid \d+",
    r"alpha: 42,\(foo: 111,128\),69",
    r"(?P<version>v[01]): field 1 at addr: (?P<field1>[0-9a-f]+), "
      r"foo\.field1 at (?P<foo>[0-9a-f]+), field 2 at (?P<field2>[0-9a-f]+)",
    r"v1: foo\.field_extra is 0 and field3 is 0",
  ],changed={"version":("v0","v1"),"field1":None,"foo":None,"field2":None})
