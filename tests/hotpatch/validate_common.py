#File: validate_common.py
#Description: compare the log of a hot-patch test program with what it
#  should print before and after the patch

import re,sys

def fail(message):
  sys.stderr.write(message+"\n")
  return False

def checkLog(logname,patterns,changed,optional=()):
  """Check every line of a log.

  patterns: regular expressions. Every line must match one of them in
    full, and each of them must match some line. A named group gives the
    current value of something, in as many patterns as needed.
  changed: the names whose value the patch changes, each with the
    patterns of its old and new value, or None for any value. They must
    change exactly once, and all other names never.
  optional: more patterns, which do not have to match any line.
  """
  current={}
  changedNames=set()
  unmatched=set(patterns)

  def update(name,value):
    old=current.get(name)
    if old!=value:
      if old is not None and (name not in changed or name in changedNames):
        return fail("%s changed from %s to %s" % (name,old,value))
      if old is not None:
        changedNames.add(name)
      current[name]=value
    expected=changed.get(name)
    if expected:
      wanted=expected[name in changedNames]
      if not re.fullmatch(wanted,value):
        return fail("%s is %s and should be %s" % (name,value,wanted))
    return True

  with open(logname) as log:
    for number,line in enumerate(log,1):
      line=line.rstrip("\n")
      for pattern in [*patterns,*optional]:
        match=re.fullmatch(pattern,line)
        if match:
          break
      else:
        return fail("Line %i is unexpected: %s" % (number,line))
      unmatched.discard(pattern)
      if not all([update(name,value) for name,value in match.groupdict().items()]):
        return fail("Line %i is: %s" % (number,line))

  for pattern in unmatched:
    fail("No line matches: "+pattern)
  for name in set(changed)-changedNames:
    fail("The patch did not change "+name)
  return not unmatched and changedNames==set(changed)
