/*
  File: shell/dwarfscript/dwarfscript.l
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
    
  Project:  Katana
  Date: December 2010
  Description: Variable type in the Katana shell which holds an Elf object
  
*/

%option noyywrap
%option nounput
%option noinput
 //different prefix to avoid conflicting with our other parser
%option prefix="yydw"
%x POUND_COMMENT
%x IN_STRING
%option header-file="dwarfscript.yy.h"
%option outfile="dwarfscript.yy.c"


%top{
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include "types.h"   
#include "shell/dwarfscript/dwarfscript.tab.h"
#include "shell/dwarfscript/parse_helper.h"
#include "eh_pe.h"
   
extern int dwLineNumber;
//values saved for the parser
extern char* savedString;
extern int savedRegisterNumber;
extern word_t savedInt;
extern PartialInstruction savedInstruction;
int lookUpInstruction(char* name);
void accumulateText(char* text);
char* finishAccumulateText();
}

POS_INT [1-9][0-9]*
NONNEG_INT [0-9]+
INT       -?[0-9]+
HEX        0[Xx][0-9a-fA-F]+
REGISTER  r[0-9]+
IDENTIFIER [a-zA-Z_][a-zA-Z_0-9]*
%%

"#"        BEGIN(POUND_COMMENT);
"\""        BEGIN(IN_STRING);
"begin" return T_BEGIN;
"end" return T_END;
":" return ':';
"index" return T_INDEX;
"data_align" return T_DATA_ALIGN;
"code_align" return T_CODE_ALIGN;
"return_addr_rule" return T_RET_ADDR_RULE;
"augmentation" return T_AUGMENTATION;
"augmentation_data" return T_AUGMENTATION_DATA;
"initial_location" return T_INITIAL_LOCATION;
"address_range" return T_ADDRESS_RANGE;
"length" return T_LENGTH;
"cie_index" return T_CIE_INDEX;
"version" return T_VERSION;
"address_size" return T_ADDRESS_SIZE;
"segment_size" return T_SEGMENT_SIZE;
"section_type" return T_SECTION_TYPE;
"section_addr" return T_SECTION_LOC;
"eh_hdr_addr" return T_EH_HDR_LOC;
"lpstart" return T_LPSTART;
"position" return T_POSITION;
"landing_pad" return T_LANDING_PAD;
"has_action" return T_HAS_ACTION;
"first_action" return T_FIRST_ACTION;
"type_idx" return T_TYPE_IDX;
"next" return T_NEXT;
"typeinfo" return T_TYPEINFO;
"typeinfo_enc" return T_TYPEINFO_ENC;
"none" return T_NONE;
"fde_ptr_enc" return T_FDE_PTR_ENC;
"fde_lsda_ptr_enc" return T_FDE_LSDA_PTR_ENC;
"personality" return T_PERSONALITY;
"lsda_idx" return T_LSDA_IDX;
"except_table_addr" return T_EXCEPT_TABLE_ADDR;
"personality_ptr_enc" return T_PERSONALITY_PTR_ENC;
"match_all" return T_MATCH_ALL;
"eh_hdr_table_enc" return T_EH_HDR_TABLE_ENC;

 /* section names */
"FDE"|"fde" return T_FDE;
"CIE"|"cie" return T_CIE;
"INSTRUCTIONS"|"instructions" return T_INSTRUCTIONS;
"LSDA"|"lsda" return T_LSDA_;
"CALL_SITE"|"call_site" return T_CALL_SITE;
"ACTION"|"action" return T_ACTION;

"EXPRESSION" return T_DWARF_EXPR;
DW_(CFA|OP)_[a-zA-Z0-9_]+ return lookUpInstruction(yytext);

  /*pointer encodings*/
"DW_EH_PE_absptr" savedInt=DW_EH_PE_absptr; return T_DW_PTR_ENCODING;
"DW_EH_PE_uleb128" savedInt=DW_EH_PE_uleb128; return T_DW_PTR_ENCODING;
"DW_EH_PE_udata2" savedInt=DW_EH_PE_udata2; return T_DW_PTR_ENCODING;
"DW_EH_PE_udata4" savedInt=DW_EH_PE_udata4; return T_DW_PTR_ENCODING;
"DW_EH_PE_udata8" savedInt=DW_EH_PE_udata8; return T_DW_PTR_ENCODING;
"DW_EH_PE_sleb128" savedInt=DW_EH_PE_sleb128; return T_DW_PTR_ENCODING;
"DW_EH_PE_sdata2" savedInt=DW_EH_PE_sdata2; return T_DW_PTR_ENCODING;
"DW_EH_PE_sdata4" savedInt=DW_EH_PE_sdata4; return T_DW_PTR_ENCODING;
"DW_EH_PE_sdata8" savedInt=DW_EH_PE_sdata8; return T_DW_PTR_ENCODING;
"DW_EH_PE_pcrel" savedInt=DW_EH_PE_pcrel; return T_DW_PTR_ENCODING;
"DW_EH_PE_textrel" savedInt=DW_EH_PE_textrel; return T_DW_PTR_ENCODING;
"DW_EH_PE_datarel" savedInt=DW_EH_PE_datarel; return T_DW_PTR_ENCODING;
"DW_EH_PE_funcrel" savedInt=DW_EH_PE_funcrel; return T_DW_PTR_ENCODING;
"DW_EH_PE_aligned" savedInt=DW_EH_PE_aligned; return T_DW_PTR_ENCODING;
"DW_EH_PE_indirect" savedInt=DW_EH_PE_indirect; return T_DW_PTR_ENCODING;
"DW_EH_PE_omit" savedInt=DW_EH_PE_omit; return T_DW_PTR_ENCODING;
 /*pipe to indicuate using two encodings, one of the data encodings and one of the interpreation encodings*/
"," return ',';


{POS_INT}   savedInt=strtoul(yydwtext,NULL,10); return T_POS_INT;
{NONNEG_INT}   savedInt=strtoul(yydwtext,NULL,10); return T_NONNEG_INT;
{INT}   savedInt=strtoul(yydwtext,NULL,10); return T_INT;
{HEX}   savedInt=strtoul(yydwtext,NULL,16); return T_NONNEG_INT;
"true"|"yes" return T_BOOL_TRUE;
"false"|"no"   return T_BOOL_FALSE;

{REGISTER} savedRegisterNumber=atoi(yydwtext+1); return T_REGISTER;
{IDENTIFIER} savedString=strdup(yydwtext); return T_IDENTIFIER;

<POUND_COMMENT>{
  [\n]      dwLineNumber++;BEGIN(INITIAL);
  [^\n]+   // eat comment
}

<IN_STRING>{
  "\""        accumulateText("");savedString=strdup(finishAccumulateText());BEGIN(INITIAL);return T_STRING_LITERAL;
  [^\"\n\\]*  accumulateText(yydwtext);
  \\\n        dwLineNumber++;//eat newlines
  \\\"        accumulateText(yydwtext);
  \\          accumulateText(yydwtext);
 }
[ \t\r]+  //eat whitespace

\n  dwLineNumber++;
[a-zA-Z0-9_]+|.   fprintf(stderr,"Encountered invalid token '%s' at line %i\n",yytext,dwLineNumber);return T_INVALID_TOKEN;

%%

//returns the token
int lookUpInstruction(char* name)
{
  ZERO(savedInstruction);
  savedInstruction.lineNumber=dwLineNumber;
  savedInstruction.format=getInstructionFormatByName(name,&savedInstruction.instr.type);
  if(!savedInstruction.format)
  {
    fprintf(stderr,"Encountered unknown or unsupported instruction '%s' at line %i\n",name,dwLineNumber);
    return T_INVALID_TOKEN;
  }
  if(operandAccepts(savedInstruction.format,0,VALUE_LABEL))
  {
    return T_DW_BRANCH;
  }
  return strncmp(name,"DW_OP_",6)?T_DW_CFA:T_DW_OP;
}

static char* textAccumulator=NULL;
static bool textAccumulating=false;
void accumulateText(char* text)
{
  if (!textAccumulating)
  {
    if (textAccumulator)
    {
      free(textAccumulator);
      textAccumulator = NULL;
    }
    textAccumulating = true;
    textAccumulator = (char*)malloc(2 * strlen(text) + 1);
    strcpy(textAccumulator, text);
  }
  else
  {
    int accumLen = strlen(textAccumulator);
    int newLen = strlen(text);
    textAccumulator = (char*)realloc(textAccumulator, accumLen + newLen + 1);
    if (!textAccumulating)
    {
      abort();
    }
    strcat(textAccumulator, text);
  }
}

char* finishAccumulateText()
{
  textAccumulating = false;
  return textAccumulator;
}
