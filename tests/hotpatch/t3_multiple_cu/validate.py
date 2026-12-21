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
    r"Foo: 42,66",
    r"field 1 at addr: (?P<field1>[0-9a-f]+), field 2 at addr: (?P<field2>[0-9a-f]+)",
    r"\(Other\) Foo: 31,13",
    r"\(Other\) field 1 at addr: (?P<other1>[0-9a-f]+), field 2 at addr: (?P<other2>[0-9a-f]+)",
  ],changed={"field1":None,"field2":None,"other1":None,"other2":None})
