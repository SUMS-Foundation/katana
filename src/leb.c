/*
  File: leb.c
  Author: James Oakley
  Copyright (C): 2010-2011 Dartmouth College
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
  Date: April, 2011
  Description: utility methods for working with LEB numbers
*/



#include "leb.h"
#include "util/util.h"

usint encodeUlebAt(byte* out,word_t value)
{
  usint len=0;
  do
  {
    out[len++]=(value&0x7f)|0x80;
    value>>=7;
  } while(value);
  out[len-1]&=0x7f;
  return len;
}

usint encodeSlebAt(byte* out,sword_t value)
{
  usint len=0;
  bool signBit;
  do
  {
    signBit=value&0x40;
    out[len++]=(value&0x7f)|0x80;
    value>>=7;
  } while(value!=(signBit?-1:0));
  out[len-1]&=0x7f;
  return len;
}

//puts the septets together and gives their number. Bits that do not fit
//in a word are dropped
static word_t readSeptets(byte* bytes,usint* numSeptets)
{
  word_t value=0;
  usint len=0;
  do
  {
    if(len==MAX_LEB_LEN)
    {
      death("LEB128 number is longer than %i bytes\n",(int)MAX_LEB_LEN);
    }
    value|=(word_t)(bytes[len]&0x7f)<<(7*len);
  } while(bytes[len++]&0x80);
  *numSeptets=len;
  return value;
}

word_t leb128ToUWord(byte* bytes,usint* numBytesRead)
{
  return readSeptets(bytes,numBytesRead);
}

sword_t leb128ToSWord(byte* bytes,usint* numBytesRead)
{
  word_t value=readSeptets(bytes,numBytesRead);
  int numBits=7**numBytesRead;
  if((bytes[*numBytesRead-1]&0x40) && numBits<8*sizeof(value))
  {
    value|=~(word_t)0<<numBits;
  }
  return value;
}

usint encodeBytesAsLEB128At(byte* out,byte* bytes,int numBytes)
{
  usint len=(numBytes*8+6)/7;
  memset(out,0x80,len);
  out[len-1]=0;
  for(int bit=0;bit<numBytes*8;bit++)
  {
    out[bit/7]|=((bytes[bit/8]>>(bit%8))&1)<<(bit%7);
  }
  return len;
}

byte* decodeLEB128AsBytes(byte* leb,int* numBytes,usint* numBytesRead)
{
  usint len=0;
  while(leb[len++]&0x80)
  {}
  int numBits=7*len;
  byte* bytes=zmalloc((numBits+7)/8);
  for(int bit=0;bit<numBits;bit++)
  {
    bytes[bit/8]|=((leb[bit/7]>>(bit%7))&1)<<(bit%8);
  }
  //a last byte that is only partly filled may be padding
  *numBytes=numBits/8;
  if(0==*numBytes || (numBits%8 && bytes[*numBytes]))
  {
    (*numBytes)++;
  }
  *numBytesRead=len;
  return bytes;
}
