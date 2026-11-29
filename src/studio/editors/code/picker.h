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

#include <stdbool.h>

// The character picker: the face's 16x16 raw font page, right-aligned and slid
// in from the right. The editor reads the keys and the pointer.

typedef struct
{
    void* host;
    void (*insert)(void* host, const char* text);

} PickerDeps;

typedef struct
{
    bool open;
    bool closing;
    bool face; // the alt face

} PickerView;

typedef struct
{
    PickerView view;
    s32 index;         // the font cell 0-255
    s32 slide;         // 0-128: the sheet's visible width; x = TIC80_WIDTH - slide
    tic_point pointer; // the last hovered pointer, -1: none yet

} Picker;

#define PICKER_COLS       16
#define PICKER_CELLS      256
#define PICKER_CELL_SIZE  8
#define PICKER_SHEET_SIZE (PICKER_COLS * PICKER_CELL_SIZE)

void picker_init(Picker*);
void picker_open(Picker*);
void picker_close(Picker*);
void picker_hide(Picker*);
bool picker_active(const Picker*);
void picker_tick(Picker*);

// A key the editor read this frame; true when the picker used it.
bool picker_key(Picker*, const PickerDeps*, tic_key key);

// Screen coordinates: a moving pointer moves the selection, a click on a cell
// inserts and keeps the picker open; a click outside closes it.
void picker_hover(Picker*, s32 x, s32 y);
bool picker_click(Picker*, const PickerDeps*, s32 x, s32 y);

// The character the selected cell inserts; empty for the width/height cell.
const char* picker_insert_text(const Picker*, char* buffer, s32 size);

void picker_sheet_rect(const Picker*, tic_rect* rect);
void picker_cell_rect(const Picker*, s32 index, tic_rect* rect);
bool picker_contains(const Picker*, s32 x, s32 y);

void picker_draw(const Picker*, tic_mem*, u8 fg, u8 select);
