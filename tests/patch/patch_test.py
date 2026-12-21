#!/usr/bin/env python3
#File: patch_test.py
#Author: Rodrigo Branco (BSDaemon)
#License: GNU General Public License, version 2 or later
#Description: patches a running program for each file in cases/ and checks
#the last line it prints before and after. The comments at the top of each
#case give those lines, or the error that must stop katana with the
#program unharmed.

import glob,os,re,shutil,subprocess,sys,tempfile,time

HERE=os.path.dirname(os.path.abspath(__file__))
CC=os.environ.get("CC","cc").split()
CFLAGS=["-g","-O0","-std=gnu99","-fno-pie","-no-pie","-ffunction-sections",
        "-fdata-sections","-Wl,--emit-relocs","-I"+HERE]

class Failure(Exception):
  pass

def compile(source,version,output,*flags):
  subprocess.check_call(CC+CFLAGS+["-DVERSION=%d"%version,"-o",output,source]+list(flags))

#each version gets its own directory with the object file and the program
def build(source,flags=[]):
  for version,directory in ((1,"v0"),(2,"v1")):
    shutil.rmtree(directory,ignore_errors=True)
    os.mkdir(directory)
    compile(source,version,directory+"/case.o","-c",*flags)
    compile(directory+"/case.o",version,directory+"/case")

def katana(*arguments):
  result=subprocess.run(("katana",)+arguments,stdout=subprocess.PIPE,
                        stderr=subprocess.STDOUT,universal_newlines=True)
  return result.returncode,result.stdout

def generate():
  return katana("-g","-o","case.po","v0","v1","case")

def lastLine():
  with open("output") as f:
    return (f.read().splitlines() or [""])[-1]

#waits for the program to print the line, and for it to keep running
def expect(program,line):
  deadline=time.time()+5
  while lastLine()!=line and time.time()<deadline:
    time.sleep(0.02)
  time.sleep(0.1)
  if program.poll() is not None:
    raise Failure("the program died with status %d"%program.returncode)
  if lastLine()!=line:
    raise Failure("the program prints '%s' instead of '%s'"%(lastLine(),line))

def testCase(source):
  with open(source) as f:
    expected=dict(re.findall("^//(cflags|before|after|error): (.*)$",f.read(),re.M))
  build(source,expected.get("cflags","").split())
  status,log=generate()
  with open("output","w") as output:
    program=subprocess.Popen(["v0/case"],stdout=output)
  try:
    expect(program,expected["before"])
    if status==0:
      status,log=katana("-p","case.po",str(program.pid))
    if "error" in expected:
      if status==0 or not expected["error"] in log:
        raise Failure("katana did not stop with '%s':\n%s"%(expected["error"],log))
      expect(program,expected["before"])
    elif status!=0:
      raise Failure("katana failed:\n"+log)
    else:
      expect(program,expected["after"])
  finally:
    program.kill()
    program.wait()

#an object file that only one of the two trees has
def testExtraObject(tree,name,error):
  build(HERE+"/cases/call_then_change.c")
  extra=os.path.join(tree,name)
  if os.path.dirname(name):
    os.mkdir(os.path.dirname(extra))
  shutil.copy("v0/case.o",extra)
  status,log=generate()
  if error and (status==0 or not error in log):
    raise Failure("katana did not stop with '%s':\n%s"%(error,log))
  if not error and status!=0:
    raise Failure("katana failed:\n"+log)

def main():
  tests=[(os.path.basename(case),testCase,case) for case in sorted(glob.glob(HERE+"/cases/*.c"))]
  added="Cannot patch in the new object file v1/"
  tests+=[("removed object file",testExtraObject,"v0","a.o",None),
          ("object file added before",testExtraObject,"v1","a.o",added+"a.o"),
          ("object file added after",testExtraObject,"v1","z.o",added+"z.o"),
          ("object file added in a directory",testExtraObject,"v1","new/a.o",added+"new/a.o")]
  failed=0
  for name,test,*arguments in tests:
    try:
      test(*arguments)
    except Failure as failure:
      failed+=1
      print("%s: %s"%(name,failure))
  print("%d of %d patch tests passed"%(len(tests)-failed,len(tests)))
  return 1 if failed else 0

with tempfile.TemporaryDirectory(prefix="katana-patch-test-") as directory:
  os.chdir(directory)
  sys.exit(main())
