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
    r"(?P<version>v0): I do nothing",
    r"(?P<version>v1): alpha is \{42,66\}",
    r"(?P<version>v1): beta is 24",
  ],changed={"version":("v0","v1")})
