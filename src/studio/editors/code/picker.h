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

#include "api.h"
#include "text.h"

#include <stdbool.h>

struct tic_script;

// The character picker: the 160 collection glyphs in a 20x8 grid, both faces.
// The editor reads the keys and the pointer; the module owns selection, text, drawing.

typedef struct
{
    void* host;
    Text* text;
    const struct tic_script* script;
    void (*insert)(void* host, const char* text);

} PickerDeps;

typedef struct
{
    bool open;
    bool face; // the alt face

} PickerView;

typedef struct
{
    PickerView view;
    s32 index; // the collection index; collection i<32 is cell i, else 0x7F+i-32

} Picker;

#define PICKER_COLS  20
#define PICKER_SLOTS 160

void picker_init(Picker*);
void picker_open(Picker*);

// A key the editor read this frame; true when the picker used it.
bool picker_key(Picker*, const PickerDeps*, tic_key key);

// Screen coordinates: hover moves the selection, a click inserts and closes.
void picker_hover(Picker*, const PickerDeps*, s32 x, s32 y);
bool picker_click(Picker*, const PickerDeps*, s32 x, s32 y);

// The text the selected glyph would insert now. Inside a string the character
// stands alone; otherwise the language's primary quotes wrap it.
const char* picker_insert_text(const Picker*, const PickerDeps*, char* buffer, s32 size);
const char* picker_slot_hex(const Picker*, char* buffer);
const char* picker_category(u8 cell);

// The alt face has no glyph for the cell.
bool picker_slot_empty(tic_mem* tic, u8 cell);

// The cell a collection index is drawn in, for the pointer.
void picker_cell_rect(s32 index, tic_rect* rect);

void picker_draw(const Picker*, const PickerDeps*, tic_mem* tic, u8 bg, u8 fg, u8 select, u8 dim);
