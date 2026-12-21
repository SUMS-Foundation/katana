/*
  File: dwarf_instr.c
  Author: James Oakley
  Copyright (C): 2010 Dartmouth College
  License: Katana is free software: you may redistribute it and/or
    modify it under the terms of the GNU General Public License as
    published by the Free Software Foundation, either version 2 of the
    License, or (at your option) any later version. Regardless of
    which version is chose, the following stipulation also applies:
    
    Any redistribution must include copyright notice attribution to
    Dartmouth College as well as the Warranty Disclaimer below, as well as
    this list of conditions in any related documentation and, if feasible,
    on the redistributed software; Any redistribution must include the
    acknowledgment, “This product includes software developed by Dartmouth
    College,” in any related documentation and, if feasible, in the
    redistributed software; and The names “Dartmouth” and “Dartmouth
    College” may not be used to endorse or promote products derived from
    this software.  

                             WARRANTY DISCLAIMER

    PLEASE BE ADVISED THAT THERE IS NO WARRANTY PROVIDED WITH THIS
    SOFTWARE, TO THE EXTENT PERMITTED BY APPLICABLE LAW. EXCEPT WHEN
    OTHERWISE STATED IN WRITING, DARTMOUTH COLLEGE, ANY OTHER COPYRIGHT
    HOLDERS, AND/OR OTHER PARTIES PROVIDING OR DISTRIBUTING THE SOFTWARE,
    DO SO ON AN "AS IS" BASIS, WITHOUT WARRANTY OF ANY KIND, EITHER
    EXPRESSED OR IMPLIED, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
    WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
    PURPOSE. THE ENTIRE RISK AS TO THE QUALITY AND PERFORMANCE OF THE
    SOFTWARE FALLS UPON THE USER OF THE SOFTWARE. SHOULD THE SOFTWARE
    PROVE DEFECTIVE, YOU (AS THE USER OR REDISTRIBUTOR) ASSUME ALL COSTS
    OF ALL NECESSARY SERVICING, REPAIR OR CORRECTIONS.

    IN NO EVENT UNLESS REQUIRED BY APPLICABLE LAW OR AGREED TO IN WRITING
    WILL DARTMOUTH COLLEGE OR ANY OTHER COPYRIGHT HOLDER, OR ANY OTHER
    PARTY WHO MAY MODIFY AND/OR REDISTRIBUTE THE SOFTWARE AS PERMITTED
    ABOVE, BE LIABLE TO YOU FOR DAMAGES, INCLUDING ANY GENERAL, SPECIAL,
    INCIDENTAL OR CONSEQUENTIAL DAMAGES ARISING OUT OF THE USE OR
    INABILITY TO USE THE SOFTWARE (INCLUDING BUT NOT LIMITED TO LOSS OF
    DATA OR DATA BEING RENDERED INACCURATE OR LOSSES SUSTAINED BY YOU OR
    THIRD PARTIES OR A FAILURE OF THE PROGRAM TO OPERATE WITH ANY OTHER
    PROGRAMS), EVEN IF SUCH HOLDER OR OTHER PARTY HAS BEEN ADVISED OF THE
    POSSIBILITY OF SUCH DAMAGES.

      The complete text of the license may be found in the file COPYING
    which should have been distributed with this software. The GNU
    General Public License may be obtained at
    http://www.gnu.org/licenses/gpl.html

  Project: Katana
  Date: January 2010
  Description: Functions for manipulating dwarf instructions
*/

#include "dwarf_instr.h"
#include "leb.h"
#include "eh_pe.h"

#define FORMAT(instruction) instruction,#instruction

//the tables below are all that has to be known about an instruction to
//read, write, parse and print it. They end with an entry without name
static const InstructionFormat cfaFormats[]={
  {FORMAT(DW_CFA_nop)},
  {FORMAT(DW_CFA_set_loc),{OPERAND_ADDRESS}},
  {FORMAT(DW_CFA_advance_loc),{OPERAND_IN_OPCODE}},
  {FORMAT(DW_CFA_advance_loc1),{OPERAND_UDATA1}},
  {FORMAT(DW_CFA_advance_loc2),{OPERAND_UDATA2}},
  {FORMAT(DW_CFA_advance_loc4),{OPERAND_UDATA4}},
  {FORMAT(DW_CFA_offset),{OPERAND_REG_IN_OPCODE,OPERAND_ULEB}},
  {FORMAT(DW_CFA_offset_extended),{OPERAND_REG,OPERAND_ULEB}},
  {FORMAT(DW_CFA_offset_extended_sf),{OPERAND_REG,OPERAND_SLEB}},
  {FORMAT(DW_CFA_val_offset),{OPERAND_REG,OPERAND_ULEB}},
  {FORMAT(DW_CFA_val_offset_sf),{OPERAND_REG,OPERAND_SLEB}},
  {FORMAT(DW_CFA_restore),{OPERAND_REG_IN_OPCODE}},
  {FORMAT(DW_CFA_restore_extended),{OPERAND_REG}},
  {FORMAT(DW_CFA_undefined),{OPERAND_REG}},
  {FORMAT(DW_CFA_same_value),{OPERAND_REG}},
  {FORMAT(DW_CFA_register),{OPERAND_REG,OPERAND_REG}},
  {FORMAT(DW_CFA_remember_state)},
  {FORMAT(DW_CFA_restore_state)},
  {FORMAT(DW_CFA_def_cfa),{OPERAND_REG,OPERAND_ULEB}},
  {FORMAT(DW_CFA_def_cfa_sf),{OPERAND_REG,OPERAND_SLEB}},
  {FORMAT(DW_CFA_def_cfa_register),{OPERAND_REG}},
  {FORMAT(DW_CFA_def_cfa_offset),{OPERAND_ULEB}},
  {FORMAT(DW_CFA_def_cfa_offset_sf),{OPERAND_SLEB}},
  {FORMAT(DW_CFA_def_cfa_expression),{OPERAND_EXPR}},
  {FORMAT(DW_CFA_expression),{OPERAND_REG,OPERAND_EXPR}},
  {FORMAT(DW_CFA_val_expression),{OPERAND_REG,OPERAND_EXPR}},
  {FORMAT(DW_CFA_GNU_args_size),{OPERAND_ULEB}},
  {FORMAT(DW_CFA_KATANA_fixups),{OPERAND_REG,OPERAND_REG,OPERAND_FDE}},
  {FORMAT(DW_CFA_KATANA_fixups_pointer),{OPERAND_REG,OPERAND_REG,OPERAND_FDE}},
  {0}
};

static const InstructionFormat opFormats[]={
  {FORMAT(DW_OP_addr),{OPERAND_ADDRESS}},
  {FORMAT(DW_OP_deref)},
  {FORMAT(DW_OP_const1u),{OPERAND_UDATA1}},
  {FORMAT(DW_OP_const1s),{OPERAND_SDATA1}},
  {FORMAT(DW_OP_const2u),{OPERAND_UDATA2}},
  {FORMAT(DW_OP_const2s),{OPERAND_SDATA2}},
  {FORMAT(DW_OP_const4u),{OPERAND_UDATA4}},
  {FORMAT(DW_OP_const4s),{OPERAND_SDATA4}},
  {FORMAT(DW_OP_const8u),{OPERAND_UDATA8}},
  {FORMAT(DW_OP_const8s),{OPERAND_SDATA8}},
  {FORMAT(DW_OP_constu),{OPERAND_ULEB}},
  {FORMAT(DW_OP_consts),{OPERAND_SLEB}},
  {FORMAT(DW_OP_dup)},
  {FORMAT(DW_OP_drop)},
  {FORMAT(DW_OP_over)},
  {FORMAT(DW_OP_pick),{OPERAND_UDATA1}},
  {FORMAT(DW_OP_swap)},
  {FORMAT(DW_OP_rot)},
  {FORMAT(DW_OP_xderef)},
  {FORMAT(DW_OP_abs)},
  {FORMAT(DW_OP_and)},
  {FORMAT(DW_OP_div)},
  {FORMAT(DW_OP_minus)},
  {FORMAT(DW_OP_mod)},
  {FORMAT(DW_OP_mul)},
  {FORMAT(DW_OP_neg)},
  {FORMAT(DW_OP_not)},
  {FORMAT(DW_OP_or)},
  {FORMAT(DW_OP_plus)},
  {FORMAT(DW_OP_plus_uconst),{OPERAND_ULEB}},
  {FORMAT(DW_OP_shl)},
  {FORMAT(DW_OP_shr)},
  {FORMAT(DW_OP_shra)},
  {FORMAT(DW_OP_xor)},
  {FORMAT(DW_OP_bra),{OPERAND_BRANCH}},
  {FORMAT(DW_OP_eq)},
  {FORMAT(DW_OP_ge)},
  {FORMAT(DW_OP_gt)},
  {FORMAT(DW_OP_le)},
  {FORMAT(DW_OP_lt)},
  {FORMAT(DW_OP_ne)},
  {FORMAT(DW_OP_skip),{OPERAND_BRANCH}},
  {DW_OP_lit0,"DW_OP_lit",{OPERAND_NONE},32},
  {DW_OP_reg0,"DW_OP_reg",{OPERAND_NONE},32},
  {DW_OP_breg0,"DW_OP_breg",{OPERAND_SLEB},32},
  {FORMAT(DW_OP_regx),{OPERAND_ULEB}},
  {FORMAT(DW_OP_fbreg),{OPERAND_SLEB}},
  {FORMAT(DW_OP_bregx),{OPERAND_ULEB,OPERAND_SLEB}},
  {FORMAT(DW_OP_piece),{OPERAND_ULEB}},
  {FORMAT(DW_OP_deref_size),{OPERAND_UDATA1}},
  {FORMAT(DW_OP_xderef_size),{OPERAND_UDATA1}},
  {FORMAT(DW_OP_nop)},
  {FORMAT(DW_OP_push_object_address)},
  {FORMAT(DW_OP_form_tls_address)},
  {FORMAT(DW_OP_call_frame_cfa)},
  {FORMAT(DW_OP_stack_value)},
  {0}
};

static const struct
{
  int size;//in bytes, for the kinds with a fixed size
  bool isSigned;
  int accepts;//OR'd OperandValue
  const char* description;
} operandInfo[]={
  [OPERAND_UDATA1]={1,false,VALUE_UNSIGNED,"UNSIGNED"},
  [OPERAND_SDATA1]={1,true,VALUE_UNSIGNED|VALUE_NEGATIVE,"NUMBER"},
  [OPERAND_UDATA2]={2,false,VALUE_UNSIGNED,"UNSIGNED"},
  [OPERAND_SDATA2]={2,true,VALUE_UNSIGNED|VALUE_NEGATIVE,"NUMBER"},
  [OPERAND_BRANCH]={2,true,VALUE_UNSIGNED|VALUE_NEGATIVE|VALUE_LABEL,"NUMBER|LABEL"},
  [OPERAND_UDATA4]={4,false,VALUE_UNSIGNED,"UNSIGNED"},
  [OPERAND_SDATA4]={4,true,VALUE_UNSIGNED|VALUE_NEGATIVE,"NUMBER"},
  [OPERAND_UDATA8]={8,false,VALUE_UNSIGNED,"UNSIGNED"},
  [OPERAND_SDATA8]={8,true,VALUE_UNSIGNED|VALUE_NEGATIVE,"NUMBER"},
  [OPERAND_ADDRESS]={sizeof(addr_t),false,VALUE_UNSIGNED,"UNSIGNED"},
  [OPERAND_ULEB]={0,false,VALUE_UNSIGNED,"UNSIGNED"},
  [OPERAND_SLEB]={0,true,VALUE_UNSIGNED|VALUE_NEGATIVE,"NUMBER"},
  [OPERAND_IN_OPCODE]={0,false,VALUE_UNSIGNED,"UNSIGNED"},
  [OPERAND_REG_IN_OPCODE]={0,false,VALUE_REGISTER,"REGISTER"},
  [OPERAND_REG]={0,false,VALUE_REGISTER,"REGISTER"},
  [OPERAND_FDE]={0,false,0,"FDE"},
  [OPERAND_EXPR]={0,false,VALUE_EXPR,"EXPRESSION"},
};

//instructions with an operand in the low 6 bits of the opcode are told
//apart by the other two bits
#define OPCODE_MASK 0xc0
#define OPCODE_OPERAND_MASK 0x3f

static bool isInOpcode(OperandKind kind)
{
  return OPERAND_IN_OPCODE==kind || OPERAND_REG_IN_OPCODE==kind;
}

static const InstructionFormat* getInstructionFormat(const InstructionFormat* formats,int opcode)
{
  for(const InstructionFormat* format=formats;format->name;format++)
  {
    if(opcode==format->opcode ||
       (opcode>format->opcode && opcode<format->opcode+format->familySize))
    {
      return format;
    }
  }
  death("DWARF instruction 0x%x is not supported\n",opcode);
  return NULL;
}

const InstructionFormat* getInstructionFormatByName(const char* name,int* opcode)
{
  const InstructionFormat* formats=strncmp(name,"DW_OP_",6)?cfaFormats:opFormats;
  for(const InstructionFormat* format=formats;format->name;format++)
  {
    if(!format->familySize && !strcmp(name,format->name))
    {
      *opcode=format->opcode;
      return format;
    }
    for(int i=0;i<format->familySize;i++)
    {
      char member[32];
      snprintf(member,sizeof(member),"%s%i",format->name,i);
      if(!strcmp(name,member))
      {
        *opcode=format->opcode+i;
        return format;
      }
    }
  }
  return NULL;
}

bool operandAccepts(const InstructionFormat* format,int operandIdx,OperandValue value)
{
  return operandIdx<MAX_DWARF_OPERANDS &&
    (operandInfo[format->operands[operandIdx]].accepts & value);
}

void printInstructionUsage(FILE* file,const InstructionFormat* format)
{
  fprintf(file,"%s%s",format->name,format->familySize?"N":"");
  for(int i=0;i<MAX_DWARF_OPERANDS && format->operands[i];i++)
  {
    fprintf(file," %s",operandInfo[format->operands[i]].description);
  }
}

////////////////////////////////////////////////////////////
//reading

static DwarfExpr parseDwarfExpression(byte* bytes,byte* end);

static void needBytes(byte* bytes,byte* end,word_t numBytes)
{
  if(numBytes>end-bytes)
  {
    death("DWARF instructions are cut short\n");
  }
}

static void needLeb(byte* bytes,byte* end)
{
  do
  {
    needBytes(bytes,end,1);
  } while(*bytes++ & 0x80);
}

static void needWordSize(int size)
{
  if(size>sizeof(word_t))
  {
    death("%i-byte operands are not supported on 32-bit\n",size);
  }
}

static PoReg makeBasicRegister(int number)
{
  return (PoReg){.type=ERT_BASIC,.u.index=number};
}

//returns the location after the operand
static byte* readOperand(OperandKind kind,byte* bytes,byte* end,
                         DwarfInstruction* instr,int idx)
{
  usint size=operandInfo[kind].size;
  switch(kind)
  {
  case OPERAND_IN_OPCODE:
    instr->args[idx]=bytes[-1] & OPCODE_OPERAND_MASK;
    break;
  case OPERAND_REG_IN_OPCODE:
    instr->regs[idx]=makeBasicRegister(bytes[-1] & OPCODE_OPERAND_MASK);
    break;
  case OPERAND_REG:
    needLeb(bytes,end);
    instr->regs[idx]=readRegFromLEB128(bytes,&size);
    break;
  case OPERAND_SLEB:
    needLeb(bytes,end);
    instr->args[idx]=leb128ToSWord(bytes,&size);
    break;
  case OPERAND_ULEB:
  case OPERAND_FDE:
    needLeb(bytes,end);
    instr->args[idx]=leb128ToUWord(bytes,&size);
    break;
  case OPERAND_EXPR:
    {
      needLeb(bytes,end);
      word_t length=leb128ToUWord(bytes,&size);
      bytes+=size;
      needBytes(bytes,end,length);
      instr->expr=parseDwarfExpression(bytes,bytes+length);
      return bytes+length;
    }
  default:
    needWordSize(size);
    needBytes(bytes,end,size);
    memcpy(&instr->args[idx],bytes,size);
    if(operandInfo[kind].isSigned)
    {
      instr->args[idx]=sextend(instr->args[idx],size);
    }
  }
  return bytes+size;
}

//returns the location after the instruction
static byte* readInstruction(const InstructionFormat* formats,byte* bytes,byte* end,
                             DwarfInstruction* instr)
{
  int opcode=*bytes++;
  if(cfaFormats==formats && (opcode & OPCODE_MASK))
  {
    opcode&=OPCODE_MASK;
  }
  const InstructionFormat* format=getInstructionFormat(formats,opcode);
  ZERO(*instr);
  instr->type=opcode;
  //an operand in the opcode always comes first, right after the opcode
  for(int i=0;i<MAX_DWARF_OPERANDS && format->operands[i];i++)
  {
    bytes=readOperand(format->operands[i],bytes,end,instr,i);
  }
  return bytes;
}

static DwarfExpr parseDwarfExpression(byte* bytes,byte* end)
{
  DwarfExpr expr;
  ZERO(expr);
  //every instruction takes at least a byte
  expr.instructions=zmalloc(sizeof(DwarfInstruction)*(end-bytes));
  while(bytes<end)
  {
    bytes=readInstruction(opFormats,bytes,end,&expr.instructions[expr.numInstructions++]);
  }
  expr.instructions=realloc(expr.instructions,sizeof(DwarfInstruction)*expr.numInstructions);
  return expr;
}

//DW_CFA_set_loc encodes its address like the FDEs do. Dies unless that
//is as a plain address, the only encoding supported for it
static void checkSetLocEncoding(byte addrEncoding)
{
  if(addrEncoding!=DW_EH_PE_absptr)
  {
    death("DW_CFA_set_loc is not supported with address encoding 0x%x\n",addrEncoding);
  }
}

DwarfInstruction* parseFDEInstructions(byte* bytes,int len,
                                       byte addrEncoding,int* numInstrs)
{
  byte* end=bytes+len;
  //every instruction takes at least a byte
  DwarfInstruction* instrs=zmalloc(sizeof(DwarfInstruction)*len);
  *numInstrs=0;
  while(bytes<end)
  {
    if(DW_CFA_set_loc==*bytes)
    {
      checkSetLocEncoding(addrEncoding);
    }
    bytes=readInstruction(cfaFormats,bytes,end,&instrs[*numInstrs]);
    if(DW_CFA_nop!=instrs[*numInstrs].type)
    {
      (*numInstrs)++;
    }
  }
  return realloc(instrs,sizeof(DwarfInstruction)*(*numInstrs));
}

////////////////////////////////////////////////////////////
//writing

static void writeInstruction(GrowingBuffer* buf,const InstructionFormat* formats,
                             DwarfInstruction* instr);

static int getBasicRegisterNumber(PoReg reg)
{
  if(ERT_BASIC!=reg.type)
  {
    death("Only patches can use register type 0x%x\n",reg.type);
  }
  return reg.u.index;
}

static void checkFits(bool fits,const InstructionFormat* format,word_t operand)
{
  if(!fits)
  {
    death("Operand 0x%zx does not fit in the space %s has for it\n",operand,format->name);
  }
}

static byte getOperandForOpcode(const InstructionFormat* format,DwarfInstruction* instr)
{
  word_t operand=OPERAND_IN_OPCODE==format->operands[0]?instr->args[0]:
    getBasicRegisterNumber(instr->regs[0]);
  checkFits(operand<=OPCODE_OPERAND_MASK,format,operand);
  return operand;
}

static void writeExpression(GrowingBuffer* buf,DwarfExpr* expr)
{
  //the length comes first but its size is only known afterwards
  GrowingBuffer block;
  ZERO(block);
  for(int i=0;i<expr->numInstructions;i++)
  {
    writeInstruction(&block,opFormats,&expr->instructions[i]);
  }
  addUlebToGrowingBuffer(buf,block.len);
  addToGrowingBuffer(buf,block.data,block.len);
  free(block.data);
}

static void writeOperand(GrowingBuffer* buf,const InstructionFormat* format,
                         DwarfInstruction* instr,int idx)
{
  OperandKind kind=format->operands[idx];
  word_t operand=instr->args[idx];
  switch(kind)
  {
  case OPERAND_REG:
    addUlebToGrowingBuffer(buf,getBasicRegisterNumber(instr->regs[idx]));
    break;
  case OPERAND_SLEB:
    addSlebToGrowingBuffer(buf,operand);
    break;
  case OPERAND_ULEB:
  case OPERAND_FDE:
    addUlebToGrowingBuffer(buf,operand);
    break;
  case OPERAND_EXPR:
    writeExpression(buf,&instr->expr);
    break;
  default:
    {
      int size=operandInfo[kind].size;
      needWordSize(size);
      word_t written=0;
      memcpy(&written,&operand,size);
      if(operandInfo[kind].isSigned)
      {
        written=sextend(written,size);
      }
      checkFits(written==operand,format,operand);
      addToGrowingBuffer(buf,&operand,size);
    }
  }
}

static void writeInstruction(GrowingBuffer* buf,const InstructionFormat* formats,
                             DwarfInstruction* instr)
{
  const InstructionFormat* format=getInstructionFormat(formats,instr->type);
  bool inOpcode=isInOpcode(format->operands[0]);
  byte opcode=instr->type | (inOpcode?getOperandForOpcode(format,instr):0);
  addToGrowingBuffer(buf,&opcode,1);
  for(int i=inOpcode?1:0;i<MAX_DWARF_OPERANDS && format->operands[i];i++)
  {
    writeOperand(buf,format,instr,i);
  }
}

void serializeFDEInstructions(GrowingBuffer* buf,DwarfInstruction* instrs,int numInstrs,
                              byte addrEncoding)
{
  for(int i=0;i<numInstrs;i++)
  {
    if(DW_CFA_set_loc==instrs[i].type)
    {
      checkSetLocEncoding(addrEncoding);
    }
    writeInstruction(buf,cfaFormats,&instrs[i]);
  }
}

int addToDwarfExpression(DwarfExpr* expr,DwarfInstruction instr)
{
  expr->instructions=realloc(expr->instructions,(expr->numInstructions+1)*sizeof(instr));
  MALLOC_CHECK(expr->instructions);
  expr->instructions[expr->numInstructions]=instr;
  //the binary form tells how long the instruction is
  GrowingBuffer buf;
  ZERO(buf);
  writeInstruction(&buf,opFormats,&instr);
  expr->byteLength+=buf.len;
  free(buf.data);
  return expr->numInstructions++;
}

////////////////////////////////////////////////////////////
//printing

static void printOneInstruction(FILE* file,const InstructionFormat* formats,
                                DwarfInstruction* instr,int printFlags);

static void printExpression(FILE* file,DwarfExpr* expr,int printFlags)
{
  if(printFlags & DWIPF_DWARFSCRIPT)
  {
    fprintf(file,"begin EXPRESSION\n");
  }
  for(int i=0;i<expr->numInstructions;i++)
  {
    fprintf(file,"\t\t");
    printOneInstruction(file,opFormats,&expr->instructions[i],printFlags);
  }
  if(printFlags & DWIPF_DWARFSCRIPT)
  {
    fprintf(file,"end EXPRESSION\n");
  }
}

static void printOneInstruction(FILE* file,const InstructionFormat* formats,
                                DwarfInstruction* instr,int printFlags)
{
  const InstructionFormat* format=getInstructionFormat(formats,instr->type);
  fprintf(file,"%s",format->name);
  if(format->familySize)
  {
    fprintf(file,"%i",instr->type-format->opcode);
  }
  for(int i=0;i<MAX_DWARF_OPERANDS && format->operands[i];i++)
  {
    fprintf(file," ");
    switch(format->operands[i])
    {
    case OPERAND_REG:
    case OPERAND_REG_IN_OPCODE:
      printReg(file,instr->regs[i],printFlags);
      break;
    case OPERAND_FDE:
      fprintf(file,"fde#%zu",instr->args[i]);
      break;
    case OPERAND_EXPR:
      //always the last operand
      if(!(printFlags & DWIPF_DWARFSCRIPT))
      {
        fprintf(file,"\n");
      }
      printExpression(file,&instr->expr,printFlags);
      return;
    default:
      if(operandInfo[format->operands[i]].isSigned)
      {
        fprintf(file,"%zi",(sword_t)instr->args[i]);
      }
      else
      {
        fprintf(file,cfaFormats==formats?"%zu":"0x%zx",instr->args[i]);
      }
    }
  }
  fprintf(file,"\n");
}

void printInstruction(FILE* file,DwarfInstruction* instr,int printFlags)
{
  printOneInstruction(file,cfaFormats,instr,printFlags);
}
