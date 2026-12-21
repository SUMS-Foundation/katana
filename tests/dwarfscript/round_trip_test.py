#!/usr/bin/env python3
#File: round_trip_test.py
#Author: Rodrigo Branco (BSDaemon)
#License: GNU General Public License, version 2 or later
#Description: Dwarfscript emitted from an ELF file and compiled back must
#give the same unwind data. Every DW_CFA and DW_OP instruction Dwarfscript
#supports is tested on its own, with operands that need all their bytes or
#their sign.

import os,re,subprocess,sys,tempfile

CC=os.environ.get("CC","cc").split()

#each instruction as the bytes given to .cfi_escape
CFA_INSTRUCTIONS={
  "DW_CFA_advance_loc":"0x40|0x3f",
  "DW_CFA_advance_loc1":"0x02,0xff",
  "DW_CFA_advance_loc2":"0x03,0x34,0x12",
  "DW_CFA_advance_loc4":"0x04,0x78,0x56,0x34,0x12",
  "DW_CFA_offset":"0x80|6,0x90,0x01",
  "DW_CFA_restore":"0xc0|3",
  "DW_CFA_offset_extended":"0x05,0x46,0x90,0x01",
  "DW_CFA_restore_extended":"0x06,0x46",
  "DW_CFA_undefined":"0x07,0x08",
  "DW_CFA_same_value":"0x08,0x03",
  "DW_CFA_register":"0x09,0x03,0x06",
  "DW_CFA_remember_state":"0x0a,0x0b",
  "DW_CFA_def_cfa":"0x0c,0x06,0x90,0x01",
  "DW_CFA_def_cfa_register":"0x0d,0x06",
  "DW_CFA_def_cfa_offset":"0x0e,0x90,0x01",
  "DW_CFA_offset_extended_sf":"0x11,0x03,0x7e",
  "DW_CFA_def_cfa_sf":"0x12,0x06,0x7e",
  "DW_CFA_def_cfa_offset_sf":"0x13,0x7e",
  "DW_CFA_val_offset":"0x14,0x03,0x90,0x01",
  "DW_CFA_val_offset_sf":"0x15,0x03,0x7e",
  "DW_CFA_val_expression":"0x16,0x03,0x01,0x30",
  "DW_CFA_def_cfa_expression":"0x0f,0x01,0x30",
  "DW_CFA_GNU_args_size":"0x2e,0x10",
}

#each expression instruction as its opcode and operand bytes
OP_INSTRUCTIONS={
  "DW_OP_deref":"0x06",
  "DW_OP_const1u":"0x08,0xf0",
  "DW_OP_const1s":"0x09,0xf0",
  "DW_OP_const2u":"0x0a,0xf0,0xf1",
  "DW_OP_const2s":"0x0b,0xf0,0xf1",
  "DW_OP_const4u":"0x0c,0xf0,0xf1,0xf2,0xf3",
  "DW_OP_const4s":"0x0d,0xf0,0xf1,0xf2,0xf3",
  "DW_OP_constu":"0x10,0x90,0x01",
  "DW_OP_consts":"0x11,0x70",
  "DW_OP_dup":"0x12",
  "DW_OP_drop":"0x13",
  "DW_OP_over":"0x14",
  "DW_OP_pick":"0x15,3",
  "DW_OP_swap":"0x16",
  "DW_OP_rot":"0x17",
  "DW_OP_xderef":"0x18",
  "DW_OP_abs":"0x19",
  "DW_OP_and":"0x1a",
  "DW_OP_div":"0x1b",
  "DW_OP_minus":"0x1c",
  "DW_OP_mod":"0x1d",
  "DW_OP_mul":"0x1e",
  "DW_OP_neg":"0x1f",
  "DW_OP_not":"0x20",
  "DW_OP_or":"0x21",
  "DW_OP_plus":"0x22",
  "DW_OP_plus_uconst":"0x23,0x90,0x01",
  "DW_OP_shl":"0x24",
  "DW_OP_shr":"0x25",
  "DW_OP_shra":"0x26",
  "DW_OP_xor":"0x27",
  "DW_OP_bra":"0x28,0,0",
  "DW_OP_eq":"0x29",
  "DW_OP_ge":"0x2a",
  "DW_OP_gt":"0x2b",
  "DW_OP_le":"0x2c",
  "DW_OP_lt":"0x2d",
  "DW_OP_ne":"0x2e",
  "DW_OP_skip":"0x2f,0,0",
  "DW_OP_lit31":"0x4f",
  "DW_OP_reg31":"0x6f",
  "DW_OP_breg7":"0x77,0x70",
  "DW_OP_regx":"0x90,5",
  "DW_OP_fbreg":"0x91,0x70",
  "DW_OP_bregx":"0x92,7,0x70",
  "DW_OP_piece":"0x93,8",
  "DW_OP_deref_size":"0x94,4",
  "DW_OP_xderef_size":"0x95,4",
  "DW_OP_nop":"0x96",
  "DW_OP_stack_value":"0x9f",
}
OP_INSTRUCTIONS_32={
  "DW_OP_addr":"0x03,0x78,0x56,0x34,0x12",
}
OP_INSTRUCTIONS_64={
  "DW_OP_addr":"0x03,0x78,0x56,0x34,0x12,1,2,3,4",
  "DW_OP_const8u":"0x0e,0xf0,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7",
  "DW_OP_const8s":"0x0f,0xf0,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7",
}

#a function with a personality function and an LSDA that sit below the
#unwind data, a null type (catch(...)) and a type filter above 63
LSDA_FUNCTION="""
personality: ret
type0: ret
.globl _start
_start:
.cfi_startproc
.cfi_personality 0x1b, personality
.cfi_lsda 0x1b, lsda
nop
ret
.cfi_endproc
.section .gcc_except_table,"a"
.balign 4
lsda:
.byte 0xff, 0x1b
.uleb128 types_end-1f
1: .byte 1
.uleb128 actions-2f
2: .uleb128 0, 1, 1, 1, 1, 1, 0, 0
actions: .sleb128 71, 0
.balign 4
.long 0
.rept 69
.long 0
.endr
.long type0-.
types_end:
"""

class Failure(Exception):
  pass

def read(name):
  with open(name) as f:
    return f.read()

def run(*command):
  return subprocess.run(command,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                        universal_newlines=True)

def link(name,assembly):
  with open(name+".s","w") as f:
    f.write(".text\n"+assembly+'\n.section .note.GNU-stack,""\n')
  subprocess.check_call(CC+["-nostdlib","-static","-no-pie","-o",name,name+".s"])

def unwindData(name):
  #the first lines name the file and list warnings
  frames=run("readelf","--debug-dump=frames",name).stdout.split("\n",3)[-1]
  return frames+run("readelf","-x",".gcc_except_table",name).stdout

#emits the section of the file before, gives the Dwarfscript to edit,
#compiles the result into the file after and emits that too. That must give
#the same Dwarfscript, or what expected makes of it
def rewrite(section,edit,expected=lambda dwarfscript: dwarfscript):
  def katana(script):
    with open("script.ksh","w") as f:
      f.write(script)
    result=run("katana","script.ksh")
    if result.returncode:
      raise Failure("katana failed:\n"+result.stdout)
  katana('$e = load "before"\ndwarfscript emit "%s" $e "before.dws"\n'%section)
  dwarfscript=edit(read("before.dws"))
  with open("before.dws","w") as f:
    f.write(dwarfscript)
  exceptTable='replace section $e ".gcc_except_table" $new[2]\n' if "LSDA" in dwarfscript else ""
  katana('$e = load "before"\n'
         '$new = dwarfscript compile "before.dws"\n'
         'replace section $e "%s" $new[0]\n'%section+exceptTable+
         'save $e "after"\n'
         '$a = load "after"\ndwarfscript emit "%s" $a "after.dws"\n'%section)
  if read("after.dws")!=expected(dwarfscript):
    raise Failure("before:\n%s\nafter:\n%s"%(dwarfscript,read("after.dws")))

def roundTrip(assembly,section=".eh_frame"):
  link("before",assembly)
  rewrite(section,lambda dwarfscript: dwarfscript)
  before,after=unwindData("before"),unwindData("after")
  if before!=after:
    raise Failure("before:\n%s\nafter:\n%s"%(before,after))

#the personality function is 2 bytes below _start, below its own pointer
def pointersBelowThemselves(assembly):
  roundTrip(assembly)
  start=int(re.search("initial_location: (.*)",read("before.dws")).group(1),16)
  if not "personality: 0x%x\n"%(start-2) in read("before.dws"):
    raise Failure("wrong personality function:\n"+read("before.dws"))

SECOND_CALL_SITE=re.compile("#call site 1\n.*?end CALL_SITE\n",re.S)

#a shorter call site table moves the type table. The null type must stay null
def shorterCallSiteTable():
  link("before",LSDA_FUNCTION)
  rewrite(".eh_frame",lambda dwarfscript: SECOND_CALL_SITE.sub("",dwarfscript))
  if not "typeinfo: 0x0\n" in read("after.dws"):
    raise Failure("the null type is lost:\n"+read("after.dws"))

#a branch forward and one back, written with labels
def labels():
  link("before",function("0x10,0x03,8,0x30,0x28,1,0,0x31,0x2f,0xf8,0xff"))
  original=[]
  def edit(dwarfscript):
    original.append(dwarfscript)
    for branch,label in (("DW_OP_bra 1","DW_OP_bra forward"),("DW_OP_skip -8","forward: DW_OP_skip back"),
                         ("DW_OP_lit0","back: DW_OP_lit0")):
      if not branch in dwarfscript:
        raise Failure("no %s in:\n%s"%(branch,dwarfscript))
      dwarfscript=dwarfscript.replace(branch,label)
    return dwarfscript
  rewrite(".eh_frame",edit,lambda dwarfscript: original[0])

#the properties of an FDE may come in any order, and the last one counts
def fdePropertyOrder():
  link("before",function("0"))
  original=[]
  def edit(dwarfscript):
    original.append(dwarfscript)
    location,addressRange=re.search("(initial_location: .*\n)(address_range: .*\n)",dwarfscript).groups()
    return dwarfscript.replace(location+addressRange,addressRange+"initial_location: 0x1\n"+location)
  rewrite(".eh_frame",edit,lambda dwarfscript: original[0])

#katana must stop with the message instead of writing wrong data
def refused(message,assembly,edit=lambda dwarfscript: dwarfscript):
  link("before",assembly)
  try:
    rewrite(".eh_frame",edit)
  except Failure as failure:
    if message in str(failure):
      return
    raise
  raise Failure("accepted")

def function(escape):
  return ".globl _start\n_start:\n.cfi_startproc\nnop\n.cfi_escape %s\nret\n.cfi_endproc"%escape

def buildCases():
  link("before",function("0"))
  is64="ELF64" in run("readelf","-h","before").stdout
  cases={name:(roundTrip,function(escape)) for name,escape in CFA_INSTRUCTIONS.items()}
  operations=dict(OP_INSTRUCTIONS)
  operations.update(OP_INSTRUCTIONS_64 if is64 else OP_INSTRUCTIONS_32)
  for name,encoded in operations.items():
    cases[name]=(roundTrip,function("0x10,0x03,%d,%s"%(encoded.count(",")+1,encoded)))
  setLoc="0x01,0x78,0x56,0x34,0x12"+(",0,0,0,0" if is64 else "")
  cases["DW_CFA_set_loc"]=(roundTrip,".cfi_sections .debug_frame\n"+function(setLoc),".debug_frame")
  cases["DW_CFA_set_loc in .eh_frame"]=(refused,"DW_CFA_set_loc is not supported",function(setLoc))
  cases["DW_CFA_offset of r64"]=(refused,"does not fit",function("0x80|6,1"),
    lambda dwarfscript: dwarfscript.replace("DW_CFA_offset r6","DW_CFA_offset r64"))
  for name,message,written,edited in (
      ("operand of the wrong kind","expected 'DW_CFA_offset REGISTER UNSIGNED'","r6 1","r6 -1"),
      ("missing operand","expected 'DW_CFA_offset REGISTER UNSIGNED'","r6 1","r6"),
      ("too many operands","expected 'DW_CFA_offset REGISTER UNSIGNED'","r6 1","r6 1 2"),
      ("unknown instruction","unsupported instruction 'DW_CFA_offsets'","offset r6","offsets r6")):
    cases[name]=(refused,message,function("0x80|6,1"),
      lambda dwarfscript,written=written,edited=edited: dwarfscript.replace(written,edited))
  cases["labels"]=(labels,)
  cases["order of FDE properties"]=(fdePropertyOrder,)
  cases["branch to a missing label"]=(refused,"a label it does not have",
    function("0x10,0x03,4,0x2f,0,0,0x30"),
    lambda dwarfscript: dwarfscript.replace("DW_OP_skip 0","DW_OP_skip nowhere"))
  cases["DW_CFA_expression cut short"]=(refused,"cut short",function("0x10,0x03,64,0x30"))
  cases["signal frame"]=(roundTrip,function("0").replace("nop","nop\n.cfi_signal_frame"))
  cases["LSDA"]=(pointersBelowThemselves,LSDA_FUNCTION)
  if is64:
    cases["8-byte pointers"]=(pointersBelowThemselves,LSDA_FUNCTION.replace("0x1b, ","0x1c, ",2))
  cases["shorter call site table"]=(shorterCallSiteTable,)
  cases["table too long for its place"]=(refused,"overlap in the file",LSDA_FUNCTION,
    lambda dwarfscript: SECOND_CALL_SITE.sub(lambda match: match.group()*64,dwarfscript))
  cases["missing LSDA"]=(refused,"LSDA 1, which does not exist",LSDA_FUNCTION,
    lambda dwarfscript: dwarfscript.replace("lsda_idx: 0x0","lsda_idx: 0x1"))
  cases["missing action"]=(refused,"Invalid next action",LSDA_FUNCTION,
    lambda dwarfscript: dwarfscript.replace("next: none","next: 1"))
  cases["exception specification"]=(refused,"Exception specifications",
    LSDA_FUNCTION.replace(".sleb128 71, 0",".sleb128 -1, 0"))
  return cases

def main():
  cases=buildCases()
  failed=0
  for name,(test,*arguments) in sorted(cases.items()):
    try:
      test(*arguments)
    except Failure as failure:
      failed+=1
      print("%s: %s"%(name,failure))
  print("%d of %d Dwarfscript round trips passed"%(len(cases)-failed,len(cases)))
  return 1 if failed else 0

with tempfile.TemporaryDirectory(prefix="katana-round-trip-") as directory:
  os.chdir(directory)
  sys.exit(main())
