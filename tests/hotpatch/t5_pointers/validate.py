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
    r"printThings (?P<version>old|new) version starting",
    r"name is (alpha|beta|gamma)(\.other)*",
    r"layout is \{.*\}",
    #alpha.other points to beta and gamma.other to alpha
    r"(alpha|gamma\.other) lives at 0x(?P<alpha>[0-9a-f]+)",
    r"(beta|alpha\.other|gamma\.other\.other) lives at 0x(?P<beta>[0-9a-f]+)",
    r"gamma lives at 0x(?P<gamma>[0-9a-f]+)",
    r"(alpha|gamma\.other): 1, 2, 3",
    r"(beta|alpha\.other|gamma\.other\.other): 33, 22, 11",
    r"gamma: 44, 55, 66",
    r"(beta|alpha\.other|gamma\.other\.other) has no other member",
  ],changed={"version":("old","new"),"alpha":None,"beta":None,"gamma":None},optional=[
    #Only t5_pointers_gnuhash prints these. gamma is on the heap, so
    #Katana moves it into memory it allocates with malloc in the target:
    #that must be the program's malloc
    r"gamma allocator: program",
    r"(alpha|beta|gamma\.other)(\.other)* allocator: (program|other)",
  ])
