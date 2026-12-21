/*
  File: write_to_dwarf.c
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
  Date: March 2010
  Description: methods for writing the dwarf information part of the patch
*/

#include "types.h"
#include "write_to_dwarf.h"
#include <dwarf.h>
#include "dwarf_instr.h"
#include "util/logging.h"
#include "leb.h"
#include "util/growingBuffer.h"
#include "dwarftypes.h"

//todo: using externs is poor form, fix this
extern Dwarf_P_Die firstCUDie;
extern Dwarf_P_Die lastCUDie;//keep track of for sibling purposes
extern Dwarf_Unsigned cie;//index of cie we're using
void writeOldTypeToDwarf(Dwarf_P_Debug dbg,TypeInfo* type,CompilationUnit* cuToWriteIn);

void writeCUToDwarf(Dwarf_P_Debug dbg,CompilationUnit* cu)
{
  Dwarf_Error err=NULL;
  assert(!cu->die);
  cu->die=dwarf_new_die(dbg,DW_TAG_compile_unit,NULL,NULL,lastCUDie,NULL,&err);
  dwarf_add_AT_name(cu->die,cu->name,&err);
  if(!firstCUDie)
  {
    firstCUDie=cu->die;
  }
  lastCUDie=cu->die;
}

void writeFuncToDwarf(Dwarf_P_Debug dbg,char* name,uint textOffset,uint funcTextSize,
                      int symIdx,CompilationUnit* cu,bool new)
{
  if(!cu->die)
  {
    writeCUToDwarf(dbg,cu);
  }
  Dwarf_Error err=NULL;
  Dwarf_P_Die parent=cu->lastDie?NULL:cu->die;
  assert(parent || cu->lastDie);
  Dwarf_P_Die die=dwarf_new_die(dbg,DW_TAG_subprogram,parent,NULL,cu->lastDie,NULL,&err);
  dwarf_add_AT_name(die,name,&err);
  //note that we add in highpc and lowpc info for the new version of
  //the function. This is so that when patching we can find it
  
  //todo: these are going to need relocation
  dwarf_add_AT_targ_address(dbg,die,DW_AT_low_pc,textOffset,symIdx,&err);
  dwarf_add_AT_targ_address(dbg,die,DW_AT_high_pc,textOffset+funcTextSize,symIdx,&err);
  if(new)
  {
    dwarf_add_AT_flag(dbg,die,DW_AT_allocated,0,&err);
  }
  cu->lastDie=die;
}

void writeTypeToDwarf(Dwarf_P_Debug dbg,TypeInfo* type)
{
  if(!type->cu->die)
  {
    writeCUToDwarf(dbg,type->cu);
  }
  
  if(type->die)
  {
    return;//already written
  }
  static char* indent=NULL;
  static int indentLevel=0;
  indentLevel++;
  indent=realloc(indent,indentLevel+1);
  for(int i=0;i<indentLevel;i++)
  {
    indent[i]='\t';
  }
  indent[indentLevel]='\0';
  logprintf(ELL_INFO_V3,ELS_DWARFWRITE,"%swriting %s %s to dwarf\n",indent,typeTypeStrings[type->type],type->name);
  int tag=0;
  switch(type->type)
  {
  case TT_STRUCT:
    tag=DW_TAG_structure_type;
    break;
  case TT_BASE:
    tag=DW_TAG_base_type;
    break;
  case TT_POINTER:
    tag=DW_TAG_pointer_type;
    break;
  case TT_ARRAY:
    tag=DW_TAG_array_type;
    break;
  case TT_UNION:
    tag=DW_TAG_union_type;
    break;
  case TT_ENUM:
    tag=DW_TAG_enumeration_type;
    break;
  case TT_CONST:
    tag=DW_TAG_const_type;
    break;
  case TT_SUBROUTINE_TYPE:
    tag=DW_TAG_subroutine_type;
    break;
  case TT_VOID:
    indentLevel--;
    return;//don't actually need to write out the void type, DWARF doesn't represent it
    break;
  default:
    death("TypeInfo has unknown type\n");
  }
  Dwarf_P_Die parent=type->cu->lastDie?NULL:type->cu->die;
  assert(parent || type->cu->lastDie);
  Dwarf_Error err=NULL;
  Dwarf_P_Die die=dwarf_new_die(dbg,tag,parent,NULL,type->cu->lastDie,NULL,&err);
  type->cu->lastDie=die;
  type->die=die;
  if(type->declaration)
  {
    dwarf_add_AT_flag(dbg,die,DW_AT_prototyped,true,&err);
  }
  if(TT_CONST!=type->type && TT_SUBROUTINE_TYPE!=type->type)
  {
    dwarf_add_AT_name(die,type->name,&err);
    dwarf_add_AT_unsigned_const(dbg,die,DW_AT_byte_size,type->length,&err);
  }
  if((TT_POINTER==type->type || TT_ARRAY==type->type || TT_CONST==type->type)
     && TT_VOID!=type->pointedType->type)
  {
    if(strEndsWith(type->name,"~"))
    {
      //writing old type
      writeOldTypeToDwarf(dbg,type->pointedType,type->cu);
    }
    else
    {
      writeTypeToDwarf(dbg,type->pointedType);
    }
    dwarf_add_AT_reference(dbg,die,DW_AT_type,type->pointedType->die,&err);
  }
  if(TT_ARRAY==type->type)
  {
    logprintf(ELL_INFO_V4,ELS_DWARFWRITE,"type is array and has depth of %i\n",type->depth);
    if(TT_VOID==type->pointedType->type)
    {
      death("array should not have void type\n");
    }
    for(int i=0;i<type->depth;i++)
    {
      Dwarf_P_Die subrangeDie=dwarf_new_die(dbg,DW_TAG_subrange_type,die,NULL,NULL,NULL,&err);
      dwarf_add_AT_signed_const(dbg,subrangeDie,DW_AT_lower_bound,type->lowerBounds[i],&err);
      dwarf_add_AT_signed_const(dbg,subrangeDie,DW_AT_upper_bound,type->upperBounds[i],&err);
    }
  }
  else if(TT_STRUCT==type->type || TT_UNION==type->type)
  {
    Dwarf_P_Die lastMemberDie=NULL;
    for(int i=0;i<type->numFields;i++)
    {
      if(strEndsWith(type->name,"~"))
      {
        writeOldTypeToDwarf(dbg,type->fieldTypes[i],type->cu);
      }
      else
      {
        writeTypeToDwarf(dbg,type->fieldTypes[i]);
      }
      parent=0==i?die:NULL;
      Dwarf_P_Die memberDie=dwarf_new_die(dbg,DW_TAG_member,parent,NULL,lastMemberDie,NULL,&err);
      dwarf_add_AT_name(memberDie,type->fields[i],&err);
      lastMemberDie=memberDie;
      //todo: do we really need to add in all the other stuff
      //remember that we're really just writing in the types
      //to identify connections to the FDEs for fixing up types.
    }
  }
  indentLevel--;
}



//generally we write only the new types,
//except we need the old types around for
//some things, such as figuring out the size
//of the old variable, which isn't always
//available (pointer issues)
//We note old types by appending a ~ to the name
void writeOldTypeToDwarf(Dwarf_P_Debug dbg,TypeInfo* type,CompilationUnit* cuToWriteIn)
{
  logprintf(ELL_INFO_V3,ELS_DWARFWRITE,"writing old type\n");
  CompilationUnit* oldCu=type->cu;
  type->cu=cuToWriteIn;
  char* oldName=type->name;
  type->name=zmalloc(strlen(type->name)+2);
  sprintf(type->name,"%s~",oldName);
  writeTypeToDwarf(dbg,type);//detects that we're doing an old type and takes care of the rest
  free(type->name);
  type->name=oldName;//restore the name
  type->cu=oldCu;

}

void writeVarToDwarf(Dwarf_P_Debug dbg,VarInfo* var,CompilationUnit* cu,bool new)
{
  assert(cu);
  logprintf(ELL_INFO_V3,ELS_DWARFWRITE,"writing var %s %s to dwarf\n",var->type->name,var->name);
  if(!cu->die)
  {
    writeCUToDwarf(dbg,cu);
  }
  Dwarf_Error err=NULL;
  writeTypeToDwarf(dbg,var->type);
  Dwarf_P_Die sibling=cu->lastDie;
  Dwarf_P_Die parent=NULL;
  if(!sibling)
  {
    parent=cu->die;
  }
  assert(parent || sibling);
  Dwarf_P_Die die=dwarf_new_die(dbg,DW_TAG_variable,parent,NULL,sibling,NULL,&err);
  dwarf_add_AT_name(die,var->name,&err);
  dwarf_add_AT_reference(dbg,die,DW_AT_type,var->type->die,&err);
  if(new)
  {
    dwarf_add_AT_flag(dbg,die,DW_AT_allocated,0,&err);
  }
  cu->lastDie=die;
}

//writes a register that stands for size bytes at offset in the variable
//being patched: the type, the size and the offset, as one number
static void addTargetRegister(GrowingBuffer* buf,E_REG_TYPE type,int size,int offset)
{
  struct
  {
    byte type;
    int size;
    int offset;
  } __attribute__((__packed__)) reg={type,size,offset};
  byte leb[sizeof(reg)*2];
  addToGrowingBuffer(buf,leb,encodeBytesAsLEB128At(leb,(byte*)&reg,sizeof(reg)));
}

//writes an instruction that says how to get size bytes at newOffset from
//those at oldOffset. The fixup instructions need the FDE that says how the
//type found there has changed
static void addTargetInstruction(GrowingBuffer* buf,byte opcode,int newSize,int newOffset,
                                 int oldSize,int oldOffset,idx_t fdeIdx)
{
  addToGrowingBuffer(buf,&opcode,1);
  addTargetRegister(buf,ERT_CURR_TARG_NEW,newSize,newOffset);
  addTargetRegister(buf,ERT_CURR_TARG_OLD,oldSize,oldOffset);
  if(DW_CFA_register!=opcode)
  {
    addUlebToGrowingBuffer(buf,fdeIdx);
  }
}

//returns the index of the FDE that has the transformation
static idx_t writeTransformationOfType(Dwarf_P_Debug dbg,TypeInfo* type)
{
  assert(type && type->transformer);
  if(!type->transformer->onDisk)
  {
    writeTransformationToDwarf(dbg,type->transformer);
  }
  return type->transformer->fdeIdx;
}

void writeTransformationToDwarf(Dwarf_P_Debug dbg,TypeTransform* trans)
{
  if(trans->onDisk)
  {
    return;
  }
  trans->onDisk=true;
  TypeInfo* from=trans->from;
  TypeInfo* to=trans->to;
  if(TT_CONST==from->type && !trans->straightCopy)
  {
    trans->fdeIdx=writeTransformationOfType(dbg,from->pointedType);
    return;
  }
  Dwarf_Error err=NULL;
  Dwarf_P_Fde fde=dwarf_new_fde(dbg,&err);
  assert(to->die);
  trans->fdeIdx=dwarf_add_frame_fde(dbg,fde,to->die,cie,0,to->length,0,&err);
  GrowingBuffer instrs;
  ZERO(instrs);
  if(trans->straightCopy)
  {
    if(from->length>to->length)
    {
      death("Cannot patch variables of type %s, which got shorter\n",from->name);
    }
    addTargetInstruction(&instrs,DW_CFA_register,to->length,0,from->length,0,0);
  }
  else if(TT_POINTER==from->type)
  {
    logprintf(ELL_INFO_V3,ELS_DWARF_FRAME,"adding pointer fixup fde\n");
    idx_t fdeIdx=writeTransformationOfType(dbg,from->pointedType);
    addTargetInstruction(&instrs,DW_CFA_KATANA_fixups_pointer,
                         sizeof(addr_t),0,sizeof(addr_t),0,fdeIdx);
  }
  else if(TT_STRUCT==from->type) //look at structure, not just straight copy
  {
    for(int i=0;i<from->numFields;i++)
    {
      if(EFTT_DELETE==trans->fieldTransformTypes[i])
      {
        logprintf(ELL_INFO_V3,ELS_DWARF_FRAME,"not adding field %i to fde\n",i);
        continue;
      }
      TypeInfo* fieldType=from->fieldTypes[i];
      byte opcode=DW_CFA_register;
      idx_t fdeIdx=0;
      if(EFTT_RECURSE==trans->fieldTransformTypes[i])
      {
        bool isPointer=TT_POINTER==fieldType->type;
        opcode=isPointer?DW_CFA_KATANA_fixups_pointer:DW_CFA_KATANA_fixups;
        fdeIdx=writeTransformationOfType(dbg,isPointer?fieldType->pointedType:fieldType);
      }
      logprintf(ELL_INFO_V3,ELS_DWARF_FRAME,"adding field %i to fde with instruction 0x%x\n",i,opcode);
      addTargetInstruction(&instrs,opcode,fieldType->length,trans->fieldOffsets[i],
                           fieldType->length,from->fieldOffsets[i],fdeIdx);
    }
  }
  else
  {
    death("unsupported TypeInfo type in writeTransformationToDwarf\n");
  }

  if(DW_DLV_OK != dwarf_insert_fde_inst_bytes(dbg,fde,instrs.len,instrs.data,&err))
  {
    dwarfErrorHandler(err,NULL);
  }
  free(instrs.data);
}
