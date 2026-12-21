/*
  File: saveCommand.cpp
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
  Description: Command class for the katana shell
*/

#include "saveCommand.h"
#include <string>

SaveCommand::SaveCommand(ShellParam* objectToSave,ShellParam* filename)
  :objectToSaveP(objectToSave),filenameP(filename)
{
  objectToSaveP->grab();
  filenameP->grab();
}

SaveCommand::~SaveCommand()
{
  objectToSaveP->drop();
  filenameP->drop();
}

void SaveCommand::execute()
{
  char* filename=filenameP->getString();
  if(!filename)
  {
    throw "Second parameter to save command must be a filename or variable representing a filename";
  }
  if(objectToSaveP->isCapable(SPC_ELF_VALUE))
  {
    //we are saving an elf object
    ElfInfo* e=objectToSaveP->getElfObject();
    finalizeModifiedElf(e);
    if(writeOutElf(e,filename,e->isPO?false:true))
    {
      logprintf(ELL_INFO_V2,ELS_SHELL,"Saved ELF object to \"%s\"\n",filename);
    }
    else
    {
      throw "Unable to save ELF file";
    }
  }
  else if(objectToSaveP->isCapable(SPC_RAW_DATA))
  {
    //just save a raw data file
    int dataLen;
    byte* data=objectToSaveP->getRawData(&dataLen);
    FILE* f=fopen(filename,"w");
    if(!f)
    {
      throw std::string("Unable to open file ")+filename+" for writing";
    }
    int ret=fwrite(data,dataLen,1,f);
    fclose(f);
    if(ret!=1)
    {
      throw std::string("Unable to write data to file ")+filename;
    }
    logprintf(ELL_INFO_V2,ELS_SHELL,"Saved data object to \"%s\"\n",filename);
  }
}
