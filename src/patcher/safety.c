/*
  File: safety.c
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
  Description: Determines when it is safe to patch and sets a breakpoint at the next safe point
*/

#include "register.h"
#include "fderead.h"
#include "dwarfvm.h"
#include "target.h"
#include <math.h>
#include "symbol.h"
#include <libunwind.h> //for determining the backtrace
#include <libunwind-ptrace.h>
#include "util/logging.h"
#include "constants.h"
#include <unistd.h>
#include <sys/wait.h>
#include "safety.h"
#include "katana_config.h"
#include "elfutil.h"

static const int MAX_WAIT_SECONDS_BEFORE_TRY_CURRENT_FRAME = 2;

//libunwind-ptrace finds unwind information by opening the file behind
//each mapping, so it cannot unwind through the vDSO, which has no
//file. A target stopped in a system call made through the vDSO (always
//on i386, via __kernel_vsyscall) then gives no frames at all. We read
//the vDSO's .eh_frame_hdr from the target and hand its search table to
//libunwind ourselves.
extern int UNW_OBJ(dwarf_search_unwind_table)(unw_addr_space_t as,unw_word_t ip,
                                              unw_dyn_info_t* di,unw_proc_info_t* pi,
                                              int needUnwindInfo,void* arg);
static unw_accessors_t unwindAccessors;
static unw_dyn_info_t vdsoUnwindInfo;

static int findProcInfoWithVdso(unw_addr_space_t as,unw_word_t ip,unw_proc_info_t* pi,
                                int needUnwindInfo,void* arg)
{
  if(ip>=vdsoUnwindInfo.start_ip && ip<vdsoUnwindInfo.end_ip)
  {
    return UNW_OBJ(dwarf_search_unwind_table)(as,ip,&vdsoUnwindInfo,pi,needUnwindInfo,arg);
  }
  return _UPT_find_proc_info(as,ip,pi,needUnwindInfo,arg);
}

//the start of .eh_frame_hdr, followed by the search table
typedef struct __attribute__((packed))
{
  uint8_t version;
  uint8_t ehFramePtrEnc;
  uint8_t fdeCountEnc;
  uint8_t tableEnc;
  int32_t ehFramePtr;
  uint32_t fdeCount;
} EhFrameHdr;

//fill vdsoUnwindInfo from the target's vDSO. Only the common
//.eh_frame_hdr encodings (pcrel sdata4 eh_frame_ptr, udata4 count,
//datarel sdata4 table) are understood; with anything else the vDSO
//has no unwind information
static void findVdsoUnwindInfo(int pid)
{
  memset(&vdsoUnwindInfo,0,sizeof(vdsoUnwindInfo));
  //the kernel passes the vDSO's address as AT_SYSINFO_EHDR
  char auxvPath[64];
  snprintf(auxvPath,sizeof(auxvPath),"/proc/%i/auxv",pid);
  FILE* auxvFile=fopen(auxvPath,"r");
  if(!auxvFile)
  {
    return;
  }
  addr_t low=0,high=0;
  addr_t auxv[2];
  while(2==fread(auxv,sizeof(addr_t),2,auxvFile) && AT_NULL!=auxv[0])
  {
    if(AT_SYSINFO_EHDR==auxv[0])
    {
      low=auxv[1];
    }
  }
  fclose(auxvFile);
  if(!low)
  {
    return;
  }
  ElfXX_Ehdr ehdr;
  if(!memcpyFromTargetNoDeath((byte*)&ehdr,low,sizeof(ehdr)) ||
     memcmp(ehdr.e_ident,ELFMAG,SELFMAG))
  {
    return;
  }
  addr_t loadBias=0;
  addr_t ehFrameHdr=0;
  for(int i=0;i<ehdr.e_phnum;i++)
  {
    ElfXX_Phdr phdr;
    if(!memcpyFromTargetNoDeath((byte*)&phdr,low+ehdr.e_phoff+i*ehdr.e_phentsize,sizeof(phdr)))
    {
      return;
    }
    if(PT_LOAD==phdr.p_type && !high)
    {
      loadBias=low-(phdr.p_vaddr-phdr.p_offset);
      high=low+phdr.p_memsz;
    }
    else if(PT_GNU_EH_FRAME==phdr.p_type)
    {
      ehFrameHdr=phdr.p_vaddr;
    }
  }
  if(!high || !ehFrameHdr)
  {
    return;
  }
  ehFrameHdr+=loadBias;
  EhFrameHdr hdr;
  if(!memcpyFromTargetNoDeath((byte*)&hdr,ehFrameHdr,sizeof(hdr)))
  {
    return;
  }
  if(1!=hdr.version || (DW_EH_PE_pcrel|DW_EH_PE_sdata4)!=hdr.ehFramePtrEnc ||
     DW_EH_PE_udata4!=hdr.fdeCountEnc || (DW_EH_PE_datarel|DW_EH_PE_sdata4)!=hdr.tableEnc)
  {
    logprintf(ELL_WARN,ELS_SAFETY,"Unsupported vDSO .eh_frame_hdr encoding, not unwinding through the vDSO\n");
    return;
  }
  vdsoUnwindInfo.format=UNW_INFO_FORMAT_REMOTE_TABLE;
  vdsoUnwindInfo.start_ip=low;
  vdsoUnwindInfo.end_ip=high;
  vdsoUnwindInfo.u.rti.segbase=ehFrameHdr;
  vdsoUnwindInfo.u.rti.table_data=ehFrameHdr+sizeof(hdr);
  //each table entry is two 4-byte values; table_len counts words
  vdsoUnwindInfo.u.rti.table_len=hdr.fdeCount*2*sizeof(int32_t)/sizeof(unw_word_t);
}

unw_addr_space_t unwindAddrSpace;
void* unwindUPTHandle;
unw_cursor_t unwindCursor;
void startLibUnwind(int pid)
{
  findVdsoUnwindInfo(pid);
  unwindAccessors=_UPT_accessors;
  unwindAccessors.find_proc_info=findProcInfoWithVdso;
  unwindAddrSpace=unw_create_addr_space(&unwindAccessors,__LITTLE_ENDIAN);
  unwindUPTHandle=_UPT_create(pid);
  if(!unwindUPTHandle)
  {
    death("failed to initialize UPT in libunwind\n");
  }
  unw_init_remote(&unwindCursor,unwindAddrSpace,unwindUPTHandle);
}

void endLibUnwind()
{
  _UPT_destroy(unwindUPTHandle);
  unw_destroy_addr_space(unwindAddrSpace);
}

typedef struct
{
  addr_t pc;
  idx_t symIdx;
} ActivationFrame;

//returns list with data type ActivationFrame. This list will be a list
//of stack frames relevant to the target it will be ordered oldest
//(further up the stack) to newest (further down the stack). This
//ordering may be counter-intuitive, but makes sense because if we
//find a safety conflict in something up the stack, it invalidates
//everything further down the stack too
DList* findActivationFrames(ElfInfo* elf,int pid)
{
  DList* activationFramesHead=NULL;
  startLibUnwind(pid);
  unw_word_t ip;
  GElf_Shdr shdr;
  //todo: should support multiple text sections for applying
  //patches to already patched executables
  if(!gelf_getshdr(getSectionByERS(elf,ERS_TEXT),&shdr))
  {
    death("gelf_getshdr failed\n");
  }
  addr_t lowpc=shdr.sh_addr;
  addr_t highpc=lowpc+shdr.sh_size;
  
  while (unw_step(&unwindCursor) > 0)
  {
    unw_get_reg(&unwindCursor, UNW_REG_IP, &ip);
    if(lowpc<=ip && ip<=highpc)
    {
      //we found an activation frame that's in the text section for our program
      //(i.e. as opposed to in libc or something)
      //now we try to find its symbol.
      idx_t symIdx=findSymbolContainingAddress(elf,ip,STT_FUNC,SHN_UNDEF);
      if(STN_UNDEF!=symIdx)
      {
        logprintf(ELL_INFO_V1,ELS_SAFETY,"Found activation frame at 0x%x\n",ip);
        DList* li=zmalloc(sizeof(DList));
        li->value=zmalloc(sizeof(ActivationFrame));
        ((ActivationFrame*)li->value)->pc=ip;
        ((ActivationFrame*)li->value)->symIdx=symIdx;
        //push the frame (which will be further up the stack) onto the front
        //of the list. This gives us a list ordered from old to new
        //this is because rejecting an older frame will reject all newer ones
        dlistPush(&activationFramesHead,NULL,li);
      }
      //of if is STB_UNDEF, might be _start or something we don't care about
    }
  }
  endLibUnwind();
  return activationFramesHead;
}

//find a location in the target where nothing that's being patched is being used.
addr_t findSafeBreakpointForPatch(ElfInfo* targetBin,ElfInfo* patch,int pid,
                                  bool avoidCurrentFrame)
{
  DList* activationFrames=findActivationFrames(targetBin,pid);
  Elf_Data* unsafeFunctionsData=getDataByERS(patch,ERS_UNSAFE_FUNCTIONS);
  if(!unsafeFunctionsData)
  {
    death("Patch object does not contain any unsafe functions data. This should not be\n");
  }
  size_t numUnsafeFunctions=unsafeFunctionsData->d_size/sizeof(idx_t);
  //have to go through and reindex them all
  idx_t* unsafeFunctions=zmalloc(numUnsafeFunctions*sizeof(idx_t));
  for(int i=0;i<numUnsafeFunctions;i++)
  {
    idx_t symIdxPatch=((idx_t*)unsafeFunctionsData->d_buf)[i];
    idx_t symIdxTarget=reindexSymbol(patch,targetBin,symIdxPatch,ESFF_VERSIONED_SECTIONS_OK);
    if(STN_UNDEF==symIdxTarget)
    {
      death("Failed to reindex symbol for unsafe function\n");
    }
    unsafeFunctions[i]=symIdxTarget;
  }
  DList* deepestGoodFrameLi=NULL;
  DList* li=activationFrames;
  for(;li;li=li->next)
  {
    ActivationFrame* frame=li->value;
    idx_t symIdx=frame->symIdx;
    bool unsafe=false;
    for(int i=0;i<numUnsafeFunctions;i++)
    {
      if(symIdx==unsafeFunctions[i])
      {
        unsafe=true;
        break;
      }
    }
    if(unsafe)
    {
      logprintf(ELL_INFO_V1,ELS_SAFETY,"Activation frame at 0x%x (%s) failed safety check\n",frame->pc,getFunctionNameAtPC(targetBin,frame->pc));
      if(li->prev)
      {
        li->prev->next=NULL;
      }
      deleteDList(li,free);
      li=NULL;
      break;
    }
    else
    {
      deepestGoodFrameLi=li;
      logprintf(ELL_INFO_V1,ELS_SAFETY,"Activation frame at 0x%x (%s) passed safety check\n",((ActivationFrame*)deepestGoodFrameLi->value)->pc,getFunctionNameAtPC(targetBin,frame->pc));
    }
  }
  if(!deepestGoodFrameLi)
  {
    printBacktrace(targetBin,pid);
    death("All functions with activation frames on the stack require patching. The application will never be in a patchable state!");
  }

  if(deepestGoodFrameLi->prev && avoidCurrentFrame)
  {
    //never break in the current function if possible
    deepestGoodFrameLi = deepestGoodFrameLi->prev;
  }
  
  return ((ActivationFrame*)deepestGoodFrameLi->value)->pc;
}


void bringTargetToSafeState(ElfInfo* targetBin,ElfInfo* patch,int pid)
{
  bool avoidCurrentFrame = true;
  addr_t safeBreakpointSpot=findSafeBreakpointForPatch(targetBin,patch,pid, avoidCurrentFrame);
  logprintf(ELL_INFO_V2,ELS_PATCHAPPLY,"Setting breakpoint to apply patch at 0x%x\n",
            safeBreakpointSpot);
  setBreakpoint(safeBreakpointSpot);
  continuePtrace();
  logprintf(ELL_INFO_V2,ELS_PATCHAPPLY,"Continuing until we reach safe spot to patch. . .\n");
  bool breakpointReached=false;
  int numIterations = config.maxWaitForPatching*1e6/WAIT_FOR_SAFE_PATCHING_USLEEP;
  for(int i=0;i<numIterations;i++)
  {
    if(avoidCurrentFrame &&
       i * WAIT_FOR_SAFE_PATCHING_USLEEP > (MAX_WAIT_SECONDS_BEFORE_TRY_CURRENT_FRAME*1e6))
    {
      logprintf(ELL_INFO_V2, ELS_PATCHAPPLY,
                "Program still waiting for breakpoint, relaxing restriction on current function\n");
      kill(pid,SIGSTOP);
      waitpid(pid, NULL, WUNTRACED);
      removeBreakpoint(safeBreakpointSpot);
      avoidCurrentFrame = false;
      safeBreakpointSpot = findSafeBreakpointForPatch(targetBin, patch, pid, avoidCurrentFrame);
      setBreakpoint(safeBreakpointSpot);
      continuePtrace();
    }
    logprintf(ELL_INFO_V3,ELS_PATCHAPPLY,"Iterating waiting for breakpoint to be hit\n");
    if(0!=waitpid(-1,NULL,WNOHANG))
    {
      logprintf(ELL_INFO_V2,ELS_PATCHAPPLY,"Reached breakpoint\n");
      breakpointReached=true;
      break;
    }
    usleep(WAIT_FOR_SAFE_PATCHING_USLEEP);
  }
  if(breakpointReached)
  {
    removeBreakpoint(safeBreakpointSpot);
  }
  else
  {
    death("Program does not seem to be reaching safe state, aborting patching\n");
  }
}


void printBacktrace(ElfInfo* elf,int pid)
{
  startLibUnwind(pid);
  unw_word_t ip;
  GElf_Shdr shdr;
  //todo: should support multiple text sections for applying
  //patches to already patched executables
  if(!gelf_getshdr(getSectionByERS(elf,ERS_TEXT),&shdr))
  {
    death("gelf_getshdr failed\n");
  }
  addr_t lowpc=shdr.sh_addr;
  addr_t highpc=lowpc+shdr.sh_size;
  
  while (unw_step(&unwindCursor) > 0)
  {
    unw_get_reg(&unwindCursor, UNW_REG_IP, &ip);
    if(lowpc<=ip && ip<=highpc)
    {
      printf("0x%lx: %s\n",(unsigned long)ip,getFunctionNameAtPC(elf,ip));
    }
  }
  endLibUnwind();
}

