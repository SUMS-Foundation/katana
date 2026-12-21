%{
#include "shell/dwarfscript/parse_helper.h"
#include "callFrameInfo.h"
#include "util/logging.h"
CallFrameInfo cfi;
CallFrameInfo* parsedCallFrameInfo=&cfi; 
FDE* currentFDE;
CIE* currentCIE;
LSDA* currentLSDA;
CallSiteRecord* currentCallSite;
ActionRecord* currentAction; 
//used when reading a DWARF expression 
DwarfExpr currentExpr;
 
#define YYSTYPE ParseNode
#define YYDEBUG 1

extern int yydwlex();

int dwLineNumber=1;
 //values saved by the lexer
char* savedString;
int savedRegisterNumber;
word_t savedInt;
PartialInstruction savedInstruction;

//labels keyed by name
Dictionary* labels;

//how many branches wait for their label
int numOpenReferences;

int yyerror(char *s);
Label* getLabel(char* name);
void deleteLabel(Label* lbl);
word_t getBranchOffset(int branchByteLocation,int labelByteLocation);
word_t referenceLabel(char* name);
bool addOperand(PartialInstruction* instruction,Operand* operand);
bool isComplete(PartialInstruction* instruction);

 %}

//different prefix to avoid conflicting with our other parser
%name-prefix "yydw"

 ////////////////////
//token definitions

//literals
%token T_BOOL_TRUE T_BOOL_FALSE T_STRING_LITERAL
%token T_POS_INT T_NONNEG_INT T_INT T_REGISTER
%token T_DW_PTR_ENCODING T_NONE
%token T_IDENTIFIER

// basic structure
%token T_BEGIN T_END T_INVALID_TOKEN
// section types
%token T_FDE T_CIE T_INSTRUCTIONS
%token T_LSDA_ T_CALL_SITE T_ACTION T_TYPE 
//properties
%token T_INDEX T_DATA_ALIGN T_CODE_ALIGN T_RET_ADDR_RULE T_AUGMENTATION
%token T_INITIAL_LOCATION  T_ADDRESS_RANGE T_OFFSET T_LENGTH T_CIE_INDEX
%token T_VERSION T_ADDRESS_SIZE T_SEGMENT_SIZE 
%token T_AUGMENTATION_DATA T_SECTION_TYPE T_SECTION_LOC T_EH_HDR_LOC T_EXCEPT_TABLE_ADDR
%token T_LPSTART T_POSITION T_LANDING_PAD T_HAS_ACTION T_FIRST_ACTION
%token T_TYPE_IDX T_NEXT T_TYPEINFO T_TYPEINFO_ENC T_LSDA_IDX
%token T_FDE_PTR_ENC T_FDE_LSDA_PTR_ENC T_PERSONALITY_PTR_ENC T_PERSONALITY
%token T_EH_HDR_TABLE_ENC
//special values
%token T_MATCH_ALL
// DWARF instructions
%token T_DW_CFA T_DW_OP T_DW_BRANCH T_DWARF_EXPR
%%


dwarfscript : top_property_stmt_list section_list
{}

section_list : section_list fde_section
{}
| section_list cie_section {}
| section_list lsda_section {}
| /*empty*/ {}

fde_section : fde_begin_stmt fde_property_stmt_list instruction_section fde_property_stmt_list fde_end_stmt
{}

cie_section : cie_begin_stmt cie_property_stmt_list instruction_section cie_property_stmt_list cie_end_stmt
{}

instruction_section : T_BEGIN T_INSTRUCTIONS instruction_stmt_list T_END T_INSTRUCTIONS
{
  $$=$3;
}

expr_begin_stmt : T_BEGIN T_DWARF_EXPR
{
  memset(&currentExpr,0,sizeof(currentExpr));
  //todo: don't use arbitrary dictionary size
  labels=dictCreate(100);
  numOpenReferences=0;
}

expression_section : expr_begin_stmt expr_stmt_list T_END T_DWARF_EXPR
{
  $$.expr=currentExpr;
  dictDelete(labels,(DictDataDelete)deleteLabel);
  if(numOpenReferences)
  {
    fprintf(stderr,"Expression that ends at line %i branches to a label it does not have\n",dwLineNumber);
    YYERROR;
  }
}

fde_begin_stmt : T_BEGIN T_FDE
{
  cfi.fdes=realloc(cfi.fdes,(cfi.numFDEs+1)*sizeof(FDE));
  currentFDE=cfi.fdes+cfi.numFDEs;
  memset(currentFDE,0,sizeof(FDE));
  currentFDE->idx=cfi.numFDEs;
  cfi.numFDEs++;
}

fde_end_stmt : T_END T_FDE
{
  //do a sanity check on the FDE
  if(!currentFDE->cie)
  {
    fprintf(stderr,"FDE section must specify the CIE associated with the FDE\n");
    YYERROR;
  }
  currentFDE=NULL;
}

cie_begin_stmt : T_BEGIN T_CIE
{
  cfi.cies=realloc(cfi.cies,(cfi.numCIEs+1)*sizeof(CIE));
  currentCIE=cfi.cies+cfi.numCIEs;
  memset(currentCIE,0,sizeof(CIE));
  currentCIE->idx=cfi.numCIEs;
  cfi.numCIEs++;
}

cie_end_stmt : T_END T_CIE
{
  if(currentCIE->addressSize==0)
  {
    if(cfi.isEHFrame)
    {
      //todo: this is based on empirical observation. It is not based
      //on my knowledge of any standard, therefore it is probably
      //wrong in certain circumstances
      currentCIE->addressSize=4;
    }
    else
    {
      currentCIE->addressSize=sizeof(addr_t);
    }
  }
  currentCIE=NULL;
}


lsda_begin_stmt : T_BEGIN T_LSDA_
{
  if(!cfi.exceptTable)
  {
    cfi.exceptTable=zmalloc(sizeof(ExceptTable));
  }
  cfi.exceptTable->numLSDAs++;
  cfi.exceptTable->lsdas=realloc(cfi.exceptTable->lsdas,cfi.exceptTable->numLSDAs*sizeof(LSDA));
  currentLSDA=&cfi.exceptTable->lsdas[cfi.exceptTable->numLSDAs-1];
  memset(currentLSDA,0,sizeof(LSDA));
}

lsda_section : lsda_begin_stmt lsda_part_list T_END T_LSDA_
{
  currentLSDA=NULL;
}

call_site_begin_stmt : T_BEGIN T_CALL_SITE
{
  currentLSDA->numCallSites++;
  currentLSDA->callSiteTable=realloc(currentLSDA->callSiteTable,currentLSDA->numCallSites*sizeof(CallSiteRecord));
  currentCallSite=currentLSDA->callSiteTable+currentLSDA->numCallSites-1;
  memset(currentCallSite,0,sizeof(CallSiteRecord));
}

call_site_section : call_site_begin_stmt call_site_property_stmt_list T_END T_CALL_SITE
{
  currentCallSite=NULL;
}

action_begin_stmt : T_BEGIN T_ACTION
{
  currentLSDA->numActionEntries++;
  currentLSDA->actionTable=realloc(currentLSDA->actionTable,currentLSDA->numActionEntries*sizeof(ActionRecord));
  currentAction=currentLSDA->actionTable+currentLSDA->numActionEntries-1;
}

action_section : action_begin_stmt action_property_stmt_list T_END T_ACTION
{
  currentAction=NULL;
}

top_property_stmt_list : top_property_stmt_list top_property_stmt
{}
| /*empty*/ {}

fde_property_stmt_list : fde_property_stmt_list fde_property_stmt
{}
| /*empty*/ {}

cie_property_stmt_list : cie_property_stmt_list cie_property_stmt
{}
| /*empty*/ {}

instruction_stmt_list : instruction_stmt_list cfa_instruction
{
  if(!isComplete(&$2.instruction))
  {
    YYERROR;
  }
  DwarfInstruction** instructions;
  int* numInstrs;
  if(currentCIE)
  {
    instructions=&currentCIE->initialInstructions;
    numInstrs=&currentCIE->numInitialInstructions;
  }
  else
  {
    assert(currentFDE);
    instructions=&currentFDE->instructions;
    numInstrs=&currentFDE->numInstructions;
  }
  *instructions=realloc(*instructions,((*numInstrs) + 1)*sizeof(DwarfInstruction));
  memcpy((*instructions)+(*numInstrs),&$2.instruction.instr,sizeof(DwarfInstruction));
  (*numInstrs)++;
}
| /*empty*/ {}

expr_stmt_list : expr_stmt_list op_instruction
{
  if(!isComplete(&$2.instruction))
  {
    YYERROR;
  }
  addToDwarfExpression(&currentExpr,$2.instruction.instr);
}
| expr_stmt_list label {}
| /*empty*/
{}

lsda_part_list : lsda_part_list lsda_part
{}
| /*empty*/ {}

call_site_property_stmt_list : call_site_property_stmt_list call_site_property_stmt
{}
| /*empty*/ {}

action_property_stmt_list : action_property_stmt_list action_property_stmt
{}
| /*empty*/ {}


top_property_stmt :
section_type_prop {}
| section_location_prop {}
| eh_hdr_location_prop {}
| eh_hdr_table_enc_prop {}
| except_table_addr_prop {}

cie_property_stmt :
index_prop {}
| length_prop {}
| version_prop {}
| augmentation_prop {}
| fde_ptr_enc_prop {}
| fde_lsda_ptr_enc_prop {}
| personality_ptr_enc_prop {}
| personality_prop {}
| address_size_prop {}
| segment_size_prop {}
| data_align_prop {}
| code_align_prop {}
| return_addr_rule_prop {}


fde_property_stmt :
index_prop {}
| length_prop {}
| cie_index_prop {}
| initial_location_prop {}
| address_range_prop {}
| lsda_idx_prop {}

lsda_part :
lsda_property_stmt {}
| call_site_section {}
| action_section {}

lsda_property_stmt :
lpstart_prop {}
| typeinfo_enc_prop {}
| typeinfo_prop {}

call_site_property_stmt :
position_prop {}
| length_prop {}
| landing_pad_prop {}
| has_action_prop {}
| first_action_prop {}

action_property_stmt :
type_idx_prop {}
| next_prop {}



index_prop : T_INDEX ':' nonneg_int_lit
{
  if(currentCIE)
  {
    if($3.intval!=currentCIE->idx)
    {
      fprintf(stderr,"CIEs in dwarfscript must be listed in order of their indices\n");
      YYERROR;
    }
  }
  else
  {
    assert(currentFDE);
    if($3.intval!=currentFDE->idx)
    {
      fprintf(stderr,"FDEs in dwarfscript must be listed in order of their indices. Found index %zu when expecting %i\n",$3.intval,currentFDE->idx);
      YYERROR;
    }
  }
}

length_prop : T_LENGTH ':' nonneg_int_lit
{
  if(currentCallSite)
  {
    currentCallSite->length=$3.intval;
  }
  else if(currentCIE)
  {
    //ignoring length for now, it changes too easily and we just
    //recompute it when writing the CIE to binary
  }
  else
  {
    fprintf(stderr,"length property not recognized for this section type\n");
    YYERROR;
  }
}

cie_index_prop : T_CIE_INDEX ':' nonneg_int_lit
{
  assert(currentFDE);
  word_t idx=$3.intval;
  if(idx < cfi.numCIEs)
  {
    currentFDE->cie=&cfi.cies[idx];
  }
  else
  {
    fprintf(stderr,"cie_index specifies an index out of range. There are %i cies.\n",cfi.numCIEs);
    YYERROR;
  }
}

initial_location_prop : T_INITIAL_LOCATION ':' nonneg_int_lit
{
  assert(currentFDE);
  //the address range may have come first
  int addressRange=currentFDE->highpc-currentFDE->lowpc;
  currentFDE->lowpc=$3.intval;
  currentFDE->highpc=currentFDE->lowpc+addressRange;
}

address_range_prop : T_ADDRESS_RANGE ':' nonneg_int_lit
{
  assert(currentFDE);
  currentFDE->highpc=currentFDE->lowpc+$3.intval;
}

version_prop : T_VERSION ':' nonneg_int_lit
{
  assert(currentCIE);
  currentCIE->version=$3.intval;
}
augmentation_prop : T_AUGMENTATION ':' string_lit
{
  assert(currentCIE);
  //the other letters follow from the properties of their data
  if(strchr($3.stringval,'S'))
  {
    currentCIE->augmentationFlags|=CAF_SIGNAL_FRAME | CAF_DATA_PRESENT;
  }
  free($3.stringval);
}
| T_AUGMENTATION ':' error
{
  fprintf(stderr,"augmentation must be a string\n");
  YYERROR;
}

fde_ptr_enc_prop : T_FDE_PTR_ENC ':' dw_pe_lit
{
  assert(currentCIE);
  currentCIE->fdePointerEncoding=$3.intval;
  currentCIE->augmentationFlags|=CAF_FDE_ENC | CAF_DATA_PRESENT;
}

fde_lsda_ptr_enc_prop : T_FDE_LSDA_PTR_ENC ':' dw_pe_lit
{
  assert(currentCIE);
  currentCIE->fdeLSDAPointerEncoding=$3.intval;
  currentCIE->augmentationFlags|=CAF_FDE_LSDA | CAF_DATA_PRESENT;
}

personality_ptr_enc_prop : T_PERSONALITY_PTR_ENC ':' dw_pe_lit
{
  assert(currentCIE);
  currentCIE->personalityPointerEncoding=$3.intval;
  currentCIE->augmentationFlags|=CAF_PERSONALITY | CAF_DATA_PRESENT;
}

personality_prop : T_PERSONALITY ':' nonneg_int_lit
{
  assert(currentCIE);
  currentCIE->personalityFunction=$3.intval;
  currentCIE->augmentationFlags|=CAF_PERSONALITY | CAF_DATA_PRESENT;
}

address_size_prop : T_ADDRESS_SIZE ':' nonneg_int_lit
{
  assert(currentCIE);
  currentCIE->addressSize=$3.intval;
}
segment_size_prop : T_SEGMENT_SIZE ':' nonneg_int_lit
{
  assert(currentCIE);
  currentCIE->segmentSize=$3.intval;
}
data_align_prop : T_DATA_ALIGN ':' int_lit
{
  assert(currentCIE);
  currentCIE->dataAlign=$3.intval;
}
code_align_prop : T_CODE_ALIGN ':' nonneg_int_lit
{
  assert(currentCIE);
  currentCIE->codeAlign=$3.intval;
}
return_addr_rule_prop : T_RET_ADDR_RULE ':' nonneg_int_lit
{
  assert(currentCIE);
  currentCIE->returnAddrRuleNum=$3.intval;
}
| T_RET_ADDR_RULE ':' error
{
  fprintf(stderr,"return_addr_rule must be a non-negative integer\n");
  YYERROR;
}

section_type_prop : T_SECTION_TYPE ':' string_lit
{
  if(!strcmp($3.stringval,".eh_frame") || !strcmp($3.stringval,"eh_frame"))
  {
    cfi.isEHFrame=true;
  }
  else if(!strcmp($3.stringval,".debug_frame") || !strcmp($3.stringval,"debug_frame"))
  {
    cfi.isEHFrame=false;
  }
  else
  {
    fprintf(stderr,"Unexpected section type for dwarfscript, expected \".eh_frame\" or \".debug_frame\"\n");
    YYERROR;
  }
  free($3.stringval);
}

section_location_prop : T_SECTION_LOC ':' nonneg_int_lit
{
  cfi.ehAddress=$3.intval;
}

eh_hdr_location_prop : T_EH_HDR_LOC ':' nonneg_int_lit
{
  cfi.ehHdrAddress=$3.intval;
}

eh_hdr_table_enc_prop :  T_EH_HDR_TABLE_ENC ':' dw_pe_lit
{
  cfi.hdrTableEncoding=$3.intval;
}

except_table_addr_prop : T_EXCEPT_TABLE_ADDR ':' nonneg_int_lit
{
  cfi.exceptTableAddress=$3.intval;
}

lpstart_prop : T_LPSTART ':' nonneg_int_lit
{
  if(!currentLSDA)
  {
    fprintf(stderr,"lpstart property only applicable in LSDA section\n");
    YYERROR;
  }
  currentLSDA->lpStart=$3.intval;
}

typeinfo_enc_prop : T_TYPEINFO_ENC ':' dw_pe_lit
{
  if(!currentLSDA)
  {
    fprintf(stderr,"typeinfo_enc property only applicable in LSDA section\n");
    YYERROR;
  }
  currentLSDA->ttEncoding=$3.intval;
}

typeinfo_prop : T_TYPEINFO ':' nonneg_int_lit
{
  if(!currentLSDA)
  {
    fprintf(stderr,"typeinfo property only applicable in LSDA section\n");
    YYERROR;
  }
  currentLSDA->numTypeEntries++;
  currentLSDA->typeTable=realloc(currentLSDA->typeTable,currentLSDA->numTypeEntries*sizeof(word_t));
  currentLSDA->typeTable[currentLSDA->numTypeEntries-1]=$3.intval;
}

position_prop : T_POSITION ':' nonneg_int_lit
{
  if(!currentCallSite)
  {
    fprintf(stderr,"position property only applicable in CALL_SITE section\n");
    YYERROR;
  }
  currentCallSite->position=$3.intval;
}

landing_pad_prop : T_LANDING_PAD ':' nonneg_int_lit
{
  if(!currentCallSite)
  {
    fprintf(stderr,"landing_pad property only applicable in CALL_SITE section\n");
    YYERROR;
  }
  currentCallSite->landingPadPosition=$3.intval;
}

has_action_prop : T_HAS_ACTION ':' bool_lit
{
  if(!currentCallSite)
  {
    fprintf(stderr,"has_action property only applicable in CALL_SITE section\n");
    YYERROR;
  }
  currentCallSite->hasAction=$3.boolval;
}


first_action_prop : T_FIRST_ACTION ':' nonneg_int_lit
{
  if(!currentCallSite)
  {
    fprintf(stderr,"first_action property only applicable in CALL_SITE section\n");
    YYERROR;
  }
  currentCallSite->firstAction=$3.intval;
}

type_idx_prop : T_TYPE_IDX ':' nonneg_int_lit
{
  if(!currentAction)
  {
    fprintf(stderr,"type_idx property only applicable in ACTION section\n");
    YYERROR;
  }
  currentAction->typeFilterIndex=$3.intval;
}
| T_TYPE_IDX ':' T_MATCH_ALL
{
  if(!currentAction)
  {
    fprintf(stderr,"type_idx property only applicable in ACTION section\n");
    YYERROR;
  }
  currentAction->typeFilterIndex=TYPE_IDX_MATCH_ALL;
}

next_prop : T_NEXT ':' nonneg_int_lit
{
  if(!currentAction)
  {
    fprintf(stderr,"'next' property only applicable in ACTION section\n");
    YYERROR;
  }
  currentAction->nextAction=$3.intval;
  currentAction->hasNextAction=true;
}
| T_NEXT ':' T_NONE
{
  if(!currentAction)
  {
    fprintf(stderr,"'next' property only applicable in ACTION section\n");
    YYERROR;
  }
  currentAction->hasNextAction=false;
}

lsda_idx_prop : T_LSDA_IDX ':' nonneg_int_lit
{
  assert(currentFDE);
  currentFDE->hasLSDAPointer=true;
  currentFDE->lsdaIdx=$3.intval;
}


////////////////////////////////
//literals
///////////////////////////////

int_lit : T_INT
{
  $$.intval=savedInt;
}
| nonneg_int_lit
{
  $$=$1;
}

nonneg_int_lit : T_NONNEG_INT
{
  $$.intval=savedInt;
}
| T_POS_INT
{
  $$.intval=savedInt;
}

string_lit : T_STRING_LITERAL
{
  $$.stringval=savedString;
}



bool_lit : T_BOOL_TRUE
{
  $$.boolval=true;
}
| T_BOOL_FALSE
{
  $$.boolval=false;
}

dw_pe_lit : T_DW_PTR_ENCODING
{
  $$.intval=savedInt;
}
| dw_pe_lit ',' T_DW_PTR_ENCODING
{
  $$.intval=$1.intval | savedInt;
}




////////////////////////////////
//DWARF instructions. The lexer looks them up by name, their operands
//are checked against the format it found
///////////////////////////////

cfa_instruction : T_DW_CFA
{
  $$.instruction=savedInstruction;
}
| cfa_instruction operand
{
  $$=$1;
  if(!addOperand(&$$.instruction,&$2.operand))
  {
    YYERROR;
  }
}

op_instruction : T_DW_OP
{
  $$.instruction=savedInstruction;
}
| op_instruction operand
{
  $$=$1;
  if(!addOperand(&$$.instruction,&$2.operand))
  {
    YYERROR;
  }
}
| branch operand
{
  $$=$1;
  if(!addOperand(&$$.instruction,&$2.operand))
  {
    YYERROR;
  }
}
| branch T_IDENTIFIER
{
  $$=$1;
  Operand offset={.kind=VALUE_LABEL,.number=referenceLabel(savedString)};
  addOperand(&$$.instruction,&offset);
}

//apart from the others because its operand can be a label, which would
//be taken for the start of a label statement
branch : T_DW_BRANCH
{
  $$.instruction=savedInstruction;
}

operand : nonneg_int_lit
{
  $$.operand=(Operand){.kind=VALUE_UNSIGNED,.number=$1.intval};
}
| T_INT
{
  $$.operand=(Operand){.kind=VALUE_NEGATIVE,.number=savedInt};
}
| T_REGISTER
{
  $$.operand=(Operand){.kind=VALUE_REGISTER,.number=savedRegisterNumber};
}
| expression_section
{
  $$.operand=(Operand){.kind=VALUE_EXPR,.expr=$1.expr};
}

//labels are used for jumps/branches
label : T_IDENTIFIER ':'
{
  Label* lbl=getLabel(savedString);
  if(lbl->locationKnown)
  {
    fprintf(stderr,"Cannot redefine label '%s'\n",savedString);
    YYERROR;
  }
  free(savedString);
  lbl->byteLocation=currentExpr.byteLength;
  lbl->locationKnown=true;
  for(int i=0;i<lbl->numReferences;i++)
  {
    LabelReference* reference=&lbl->references[i];
    currentExpr.instructions[reference->instruction].args[0]=
      getBranchOffset(reference->byteLocation,lbl->byteLocation);
  }
  numOpenReferences-=lbl->numReferences;
}

%%

static bool wrongOperands(PartialInstruction* instruction)
{
  fprintf(stderr,"Wrong operands at line %i, expected '",instruction->lineNumber);
  printInstructionUsage(stderr,instruction->format);
  fprintf(stderr,"'\n");
  return false;
}

//returns false if the instruction does not take the operand
bool addOperand(PartialInstruction* instruction,Operand* operand)
{
  int idx=instruction->numOperands++;
  if(!operandAccepts(instruction->format,idx,operand->kind))
  {
    return wrongOperands(instruction);
  }
  DwarfInstruction* instr=&instruction->instr;
  switch(operand->kind)
  {
  case VALUE_REGISTER:
    instr->regs[idx].type=ERT_BASIC;
    instr->regs[idx].u.index=operand->number;
    break;
  case VALUE_EXPR:
    instr->expr=operand->expr;
    break;
  default:
    instr->args[idx]=operand->number;
  }
  return true;
}

bool isComplete(PartialInstruction* instruction)
{
  int numOperands=instruction->numOperands;
  return MAX_DWARF_OPERANDS==numOperands ||
    OPERAND_NONE==instruction->format->operands[numOperands] ||
    wrongOperands(instruction);
}

Label* getLabel(char* name)
{
  Label* lbl=dictGet(labels,name);
  if(!lbl)
  {
    lbl=zmalloc(sizeof(Label));
    dictInsert(labels,name,lbl);
  }
  return lbl;
}

void deleteLabel(Label* lbl)
{
  free(lbl->references);
  free(lbl);
}

//branches are relative to the end of the branch, which takes 3 bytes
word_t getBranchOffset(int branchByteLocation,int labelByteLocation)
{
  return labelByteLocation-(branchByteLocation+3);
}

//returns the offset for a branch at the end of the current expression
word_t referenceLabel(char* name)
{
  Label* lbl=getLabel(name);
  free(name);
  if(lbl->locationKnown)
  {
    return getBranchOffset(currentExpr.byteLength,lbl->byteLocation);
  }
  //filled in once the label is reached
  lbl->references=realloc(lbl->references,sizeof(LabelReference)*(lbl->numReferences+1));
  MALLOC_CHECK(lbl->references);
  lbl->references[lbl->numReferences++]=(LabelReference){
    .instruction=currentExpr.numInstructions,.byteLocation=currentExpr.byteLength};
  numOpenReferences++;
  return 0;
}

int yyerror(char *s)
{
  fprintf(stderr, "dwarfscript %s at line %d\n", s, dwLineNumber);
  return 0;
}
