#!/usr/bin/env python3
#File: check_plt_copy.py
#Description: checks the PLT copies (.plt*.katana) in an executable that
#             katana saved after patching: every GOT operand of a
#             jmp or push must point into the GOT copies (.got*.katana)
#Usage: check_plt_copy.py PATCHED_EXECUTABLE

import re,subprocess,sys

def sections(path):
  result={}
  out=subprocess.run(["readelf","-SW",path],capture_output=True,text=True,check=True).stdout
  for m in re.finditer(r"\]\s+(\S+)\s+\S+\s+([0-9a-f]+)\s+[0-9a-f]+\s+([0-9a-f]+)",out):
    result[m.group(1)]=(int(m.group(2),16),int(m.group(3),16))
  return result

def gotOperands(path,scn):
  #objdump shows "jmp *0x804c000" and "push 0x804bff8" on i386, and
  #"jmp *0x2fe2(%rip)  # 404018" on x86-64
  out=subprocess.run(["objdump","-d","-j",scn,path],capture_output=True,text=True,check=True).stdout
  for line in out.splitlines():
    m=re.match(r"\s*([0-9a-f]+):\s+(?:[0-9a-f]{2} )+\s*(?:bnd )?(jmp|push)\s+(\*?)(0x[0-9a-f]+)(\(%rip\))?(?:\s+#\s+([0-9a-f]+))?",line)
    if not m:
      continue
    addr,op,star,value,rip,ripTarget=m.groups()
    if op=="jmp" and not star:
      continue #relative jmp to PLT0
    yield int(addr,16),op,int(ripTarget,16) if rip else int(value,16)

def main(path):
  scns=sections(path)
  gots=[v for k,v in scns.items() if k.startswith(".got") and k.endswith(".katana")]
  plts=[k for k in scns if k.startswith(".plt") and k.endswith(".katana")]
  if not plts:
    return 0 #a program built with -fno-plt has no PLT to copy
  bad=0
  for scn in plts:
    for addr,op,target in gotOperands(path,scn):
      if not any(lo<=target<lo+size for lo,size in gots):
        print("%s: %s at 0x%x refers to 0x%x, outside the GOT copies"%(scn,op,addr,target))
        bad+=1
  return 1 if bad else 0

if __name__=="__main__":
  sys.exit(main(sys.argv[1]))
