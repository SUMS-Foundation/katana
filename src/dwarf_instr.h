/*
  File: dwarf_instr.h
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

#ifndef dwarf_instr_h
#define dwarf_instr_h

#include <stdbool.h>
#include "util/util.h"
#include "util/growingBuffer.h"
#include "libdwarf_inc.h"
#include <dwarf.h>
#include "register.h"

struct DwarfInstruction;

//representation of a DWARF expression
typedef struct
{
  struct DwarfInstruction* instructions;//of the DW_OP_* kind
  int numInstructions;
  int byteLength;//only maintained by addToDwarfExpression
} DwarfExpr;

#define MAX_DWARF_OPERANDS 3

//a single call frame instruction (DW_CFA_*) or a single instruction in
//a DWARF expression (DW_OP_*). An operand is found at its own index in
//args if it is a number and in regs if it is a register
typedef struct DwarfInstruction
{
  int type;//one of DW_CFA_* or DW_OP_*
  word_t args[MAX_DWARF_OPERANDS];
  PoReg regs[MAX_DWARF_OPERANDS];
  DwarfExpr expr;//only used for DW_CFA_expression and similar
} DwarfInstruction;

//how an operand is encoded and written in Dwarfscript
typedef enum
{
  OPERAND_NONE=0,
  OPERAND_UDATA1,
  OPERAND_SDATA1,
  OPERAND_UDATA2,
  OPERAND_SDATA2,
  OPERAND_BRANCH,//like OPERAND_SDATA2, may be written as a label
  OPERAND_UDATA4,
  OPERAND_SDATA4,
  OPERAND_UDATA8,
  OPERAND_SDATA8,
  OPERAND_ADDRESS,
  OPERAND_ULEB,
  OPERAND_SLEB,
  OPERAND_IN_OPCODE,//a number in the low 6 bits of the opcode
  OPERAND_REG_IN_OPCODE,
  OPERAND_REG,
  OPERAND_FDE,//the index of an FDE. Only in patches, not in Dwarfscript
  OPERAND_EXPR
} OperandKind;

//what a Dwarfscript operand can be
typedef enum
{
  VALUE_UNSIGNED=1,
  VALUE_NEGATIVE=2,
  VALUE_REGISTER=4,
  VALUE_EXPR=8,
  VALUE_LABEL=16
} OperandValue;

typedef struct
{
  int opcode;
  const char* name;
  OperandKind operands[MAX_DWARF_OPERANDS];
  int familySize;//if not 0, this stands for the instructions with this
                 //many consecutive opcodes, named name0, name1...
} InstructionFormat;

//returns NULL if there is no such instruction or it is not supported
const InstructionFormat* getInstructionFormatByName(const char* name,int* opcode);

//whether the operand with the given index can be written as value
bool operandAccepts(const InstructionFormat* format,int operandIdx,OperandValue value);

//e.g. DW_CFA_offset REGISTER UNSIGNED
void printInstructionUsage(FILE* file,const InstructionFormat* format);

typedef enum _DwarfInstructionPrintFlags
{
  DWIPF_NO_REG_NAMES=1,
  DWIPF_DWARFSCRIPT=2 //we're printing things for purposes of dwarfscript
} DwarfInstructionPrintFlags;

//prints a call frame instruction
//printFlags should be OR'd DwarfInstructionPrintFlags
void printInstruction(FILE* file,DwarfInstruction* instr,int printFlags);

//reads call frame instructions, except for DW_CFA_nop, which is padding
//addrEncoding is the DW_EH_PE encoding of the addresses in the FDEs
//the returned memory should be freed
DwarfInstruction* parseFDEInstructions(byte* bytes,int len,
                                       byte addrEncoding,int* numInstrs);

//adds the binary form of call frame instructions to the buffer
//addrEncoding is the DW_EH_PE encoding of the addresses in the FDEs
void serializeFDEInstructions(GrowingBuffer* buf,DwarfInstruction* instrs,int numInstrs,
                              byte addrEncoding);

//returns the index of the instruction that's been added
int addToDwarfExpression(DwarfExpr* expr,DwarfInstruction instr);

//some versions of dwarf.h have a misspelling
#if !DW_CFA_lo_user
#define DW_CFA_lo_user DW_CFA_low_user
#endif
//specifies that the value for the given register should be computed
//by applying the fixups in the given FDE It therefore takes three
//LEB128 operands, the first is a register number to be assigned, the
//second is a register to use as the "CURR_TARG_OLD" during the fixup,
//and the third is an FDE number (index of the FDE to use for fixups)
#define DW_CFA_KATANA_fixups (DW_CFA_lo_user+0x5)

//same thing except it is understood that the register to be assigned actually
//corresponds to a pointer to a type given by the index of the FDE
#define DW_CFA_KATANA_fixups_pointer (DW_CFA_lo_user+0x6)

#endif
