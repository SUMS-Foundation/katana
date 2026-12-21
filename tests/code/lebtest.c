/*
  File: lebtest.c
  Author: James Oakley
  Copyright (C): 2011 Dartmouth College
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
  Description: unit test for working with LEB encodings
*/


#include "../../src/leb.h"

typedef struct
{
  word_t value;
  byte leb[4];
  int length;
} Example;

//from the tables in the DWARF 4 standard, section 7.6
Example ulebExamples[]={{2,{0x02},1},{127,{0x7f},1},{128,{0x80,0x01},2},
                        {129,{0x81,0x01},2},{130,{0x82,0x01},2},{12857,{0xb9,0x64},2}};
Example slebExamples[]={{2,{0x02},1},{-2,{0x7e},1},{127,{0xff,0x00},2},{-127,{0x81,0x7f},2},
                        {128,{0x80,0x01},2},{-128,{0x80,0x7f},2},{129,{0x81,0x01},2},
                        {-129,{0xff,0x7e},2}};
//the values around every power of two are tried as well
word_t values[]={0,1,-1,4093,-4093,66000};

#define COUNT(array) (sizeof(array)/sizeof(array[0]))

void check(bool ok,char* what,word_t value)
{
  if(!ok)
  {
    fprintf(stderr,"%s failed for %zi\n",what,(sword_t)value);
    abort();
  }
}

void testRoundTrip(word_t value)
{
  byte leb[MAX_LEB_LEN];
  usint length,numBytesRead;
  length=encodeUlebAt(leb,value);
  check(value==leb128ToUWord(leb,&numBytesRead) && length==numBytesRead,"ULEB",value);
  length=encodeSlebAt(leb,value);
  check(value==(word_t)leb128ToSWord(leb,&numBytesRead) && length==numBytesRead,"SLEB",value);
}

void testBytes(int numBytes)
{
  byte bytes[16];
  byte leb[32];
  for(int i=0;i<numBytes;i++)
  {
    bytes[i]=0xf1+i;
  }
  usint length=encodeBytesAsLEB128At(leb,bytes,numBytes);
  int numBytesOut;
  usint numBytesRead;
  byte* decoded=decodeLEB128AsBytes(leb,&numBytesOut,&numBytesRead);
  check(numBytes==numBytesOut && length==numBytesRead && !memcmp(bytes,decoded,numBytes),
        "Bytes",numBytes);
  free(decoded);
}

int main(int argc,char** argv)
{
  byte leb[MAX_LEB_LEN];
  for(int i=0;i<COUNT(ulebExamples);i++)
  {
    Example* e=&ulebExamples[i];
    check(e->length==encodeUlebAt(leb,e->value) && !memcmp(leb,e->leb,e->length),"ULEB example",e->value);
  }
  for(int i=0;i<COUNT(slebExamples);i++)
  {
    Example* e=&slebExamples[i];
    check(e->length==encodeSlebAt(leb,e->value) && !memcmp(leb,e->leb,e->length),"SLEB example",e->value);
  }
  for(int i=0;i<COUNT(values);i++)
  {
    testRoundTrip(values[i]);
  }
  for(int bit=0;bit<8*sizeof(word_t);bit++)
  {
    word_t power=(word_t)1<<bit;
    testRoundTrip(power-1);
    testRoundTrip(power);
    testRoundTrip(-power);
    testRoundTrip(-power-1);
  }
  for(int numBytes=1;numBytes<=16;numBytes++)
  {
    testBytes(numBytes);
  }
}
