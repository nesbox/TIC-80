// MIT License

// Copyright (c) 2017 Vadim Grigoruk @nesbox // grigoruk@gmail.com

// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:

// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.

// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#pragma once

#include "tic.h"

// 0xFF is the font's width/height cell, never a glyph slot.
#define TIC_FONT_SLOT_NONE 0xFF

typedef struct
{
    u32 codepoint;
    u8 slot;
} tic_font_symbol;

// The forward table in code point order: 127 entries, slot 0xFF absent.
const tic_font_symbol* tic_font_symbols(s32* count);

// The extension slot of a code point, or TIC_FONT_SLOT_NONE.
u8 tic_font_slot(u32 codepoint);

// The code point a slot draws; ASCII is its own code point and 0xFF is 0.
u32 tic_font_codepoint(u8 slot);

// The slots of a UTF-8 string, one byte each; NULL when nothing changed or
// allocation failed, so callers fall back to the original bytes.
char* tic_font_slots_from_utf8(const char* text);

// Decodes the sequence at text (size bytes at most); returns its byte length.
// ASCII is itself, an invalid sequence is U+FFFD and one byte.
s32 tic_font_utf8_next(const char* text, s32 size, u32* codepoint);

// Writes the code point as UTF-8; returns the byte count.
s32 tic_font_utf8_encode(u32 codepoint, char* out);
