/*
  File: leb.h
  Author: James Oakley
  Project:  katana
  Date: October 2010
  Description: utility functions for dealing with LEB-encoded numbers
*/

#ifndef leb_h
#define leb_h

#include "types.h"

//the most bytes a word can need
#define MAX_LEB_LEN ((sizeof(word_t)*8+6)/7)

//both write at most MAX_LEB_LEN bytes to out and return how many
usint encodeUlebAt(byte* out,word_t value);
usint encodeSlebAt(byte* out,sword_t value);

word_t leb128ToUWord(byte* bytes,usint* numBytesRead);
sword_t leb128ToSWord(byte* bytes,usint* numBytesRead);

//for the registers in patches, which are structures of more than a
//word written as one little-endian number. Leading zeros are kept
//writes (numBytes*8+6)/7 bytes to out and returns that number
usint encodeBytesAsLEB128At(byte* out,byte* bytes,int numBytes);
//the returned memory should be freed
byte* decodeLEB128AsBytes(byte* leb,int* numBytes,usint* numBytesRead);

#endif
