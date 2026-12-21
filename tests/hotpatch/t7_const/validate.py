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
    r"alpha: (?P<alpha>.*)",
    r"beta: (?P<beta>.*)",
  ],changed={"alpha":("2","3"),"beta":("42,43,44","45,43,46")})
