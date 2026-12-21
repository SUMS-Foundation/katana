/*
  File: growingBuffer.c
  Author: James Oakley
  Copyright (C): 2011 James Oakley
  License: Katana is free software: you may redistribute it and/or
  modify it under the terms of the GNU General Public License as
  published by the Free Software Foundation, either version 2 of the
  License, or (at your option) any later version.

  This file was not written while under employment by Dartmouth
  College and the attribution requirements on the rest of Katana do
  not apply to code taken from this file.
  Project:  katana
  Date: January 2011
  Description: a buffer that grows as data is added to it
*/

#include "growingBuffer.h"
#include "leb.h"

void addToGrowingBuffer(GrowingBuffer* buf,void* data,int dataLen)
{
  if(!dataLen)
  {
    return;
  }
  if(buf->len+dataLen > buf->allocated)
  {
    buf->allocated=(buf->len+dataLen)*2;
    buf->data=realloc(buf->data,buf->allocated);
  }
  memcpy(buf->data+buf->len,data,dataLen);
  buf->len+=dataLen;
}

void addUlebToGrowingBuffer(GrowingBuffer* buf,word_t data)
{
  byte leb[MAX_LEB_LEN];
  addToGrowingBuffer(buf,leb,encodeUlebAt(leb,data));
}

void addSlebToGrowingBuffer(GrowingBuffer* buf,sword_t data)
{
  byte leb[MAX_LEB_LEN];
  addToGrowingBuffer(buf,leb,encodeSlebAt(leb,data));
}
