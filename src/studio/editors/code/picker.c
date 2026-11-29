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

#include "picker.h"
#include "fontmap.h"
#include "studio/layout.h"

#include <string.h>

#define PICKER_STEP (PICKER_SHEET_SIZE / STUDIO_ANIM_TIME)

// The sheet sits against the screen's right edge, a row under the top bar: the
// bar, the row and the 128-pixel sheet fill the screen's height.
enum
{
    PICKER_TOP = STUDIO_BAR_HEIGHT + 1,
};

static void sheetRect(const Picker* picker, tic_rect* rect)
{
    *rect = (tic_rect){
        TIC80_WIDTH - picker->slide,
        PICKER_TOP,
        PICKER_SHEET_SIZE,
        PICKER_SHEET_SIZE,
    };
}

void picker_sheet_rect(const Picker* picker, tic_rect* rect)
{
    sheetRect(picker, rect);
}

void picker_init(Picker* picker)
{
    *picker = (Picker){
        .view = {.open = false, .closing = false, .face = false},
        .index = 0,
        .slide = 0,
        .pointer = {-1, -1},
    };
}

void picker_open(Picker* picker)
{
    picker->view.open = true;
    picker->view.closing = false;
    picker->index = 0;
    picker->slide = 0;
    picker->pointer = (tic_point){-1, -1};
}

void picker_close(Picker* picker)
{
    if(picker->view.open || picker->view.closing)
    {
        picker->view.open = false;
        picker->view.closing = true;
    }
}

// Drops the map without the slide: the mode behind it is leaving.
void picker_hide(Picker* picker)
{
    picker->view.open = false;
    picker->view.closing = false;
    picker->slide = 0;
}

bool picker_active(const Picker* picker)
{
    return picker->view.open || picker->view.closing;
}

void picker_tick(Picker* picker)
{
    if(picker->view.open)
    {
        if(picker->slide < PICKER_SHEET_SIZE)
        {
            picker->slide += PICKER_STEP;

            if(picker->slide > PICKER_SHEET_SIZE)
                picker->slide = PICKER_SHEET_SIZE;
        }
    }
    else if(picker->view.closing)
    {
        picker->slide -= PICKER_STEP;

        if(picker->slide <= 0)
        {
            picker->slide = 0;
            picker->view.closing = false;
        }
    }
}

const char* picker_insert_text(const Picker* picker, char* buffer, s32 size)
{
    memset(buffer, 0, size);

    if(picker->index >= 0 && picker->index < PICKER_CELLS && size)
    {
        const u32 codepoint = tic_font_codepoint((u8)picker->index);

        if(codepoint)
            tic_font_utf8_encode(codepoint, buffer);
    }

    return buffer;
}

static void insertSelected(Picker* picker, const PickerDeps* deps)
{
    char text[8];

    picker_insert_text(picker, text, sizeof text);

    // The width/height cell draws a glyph but inserts nothing; a valid cell
    // inserts and the picker stays open for the next one.
    if(*text && deps->insert)
        deps->insert(deps->host, text);
}

static void moveSelection(Picker* picker, s32 delta)
{
    const s32 index = picker->index + delta;

    if(index >= 0 && index < PICKER_CELLS)
        picker->index = index;
}

bool picker_key(Picker* picker, const PickerDeps* deps, tic_key key)
{
    if(!picker->view.open)
        return false;

    switch(key)
    {
        case tic_key_left: moveSelection(picker, -1); return true;
        case tic_key_right: moveSelection(picker, 1); return true;
        case tic_key_up: moveSelection(picker, -PICKER_COLS); return true;
        case tic_key_down: moveSelection(picker, PICKER_COLS); return true;
        case tic_key_tab: picker->view.face = !picker->view.face; return true;
        case tic_key_return:
        case tic_key_numpadenter: insertSelected(picker, deps); return true;
        case tic_key_escape: picker_close(picker); return true;
        default: return false;
    }
}

// The font cell under the pointer, or -1 outside the sheet.
static s32 cellAt(const Picker* picker, s32 x, s32 y)
{
    tic_rect sheet;
    sheetRect(picker, &sheet);

    if(x < sheet.x || y < sheet.y ||
       x >= sheet.x + PICKER_SHEET_SIZE || y >= sheet.y + PICKER_SHEET_SIZE)
        return -1;

    return ((y - sheet.y) / PICKER_CELL_SIZE) * PICKER_COLS +
           (x - sheet.x) / PICKER_CELL_SIZE;
}

// Screen coordinates: hover moves the selection, a click on a cell inserts
// and keeps the picker open; a click outside closes it.
void picker_hover(Picker* picker, s32 x, s32 y)
{
    if(!picker->view.open)
        return;

    // Only a moving pointer takes the selection, so the keys stay free while
    // the pointer rests over the sheet.
    if(picker->pointer.x == x && picker->pointer.y == y)
        return;

    picker->pointer = (tic_point){x, y};

    const s32 cell = cellAt(picker, x, y);

    if(cell >= 0)
        picker->index = cell;
}

bool picker_click(Picker* picker, const PickerDeps* deps, s32 x, s32 y)
{
    if(!picker->view.open)
        return true;

    const s32 cell = cellAt(picker, x, y);

    if(cell < 0)
    {
        picker_close(picker);
        return true;
    }

    picker->index = cell;
    insertSelected(picker, deps);

    return true;
}

void picker_cell_rect(const Picker* picker, s32 index, tic_rect* rect)
{
    tic_rect sheet;
    sheetRect(picker, &sheet);

    *rect = (tic_rect){
        sheet.x + (index % PICKER_COLS) * PICKER_CELL_SIZE,
        sheet.y + (index / PICKER_COLS) * PICKER_CELL_SIZE,
        PICKER_CELL_SIZE,
        PICKER_CELL_SIZE,
    };
}

bool picker_contains(const Picker* picker, s32 x, s32 y)
{
    tic_rect sheet;
    sheetRect(picker, &sheet);

    return x >= sheet.x && y >= sheet.y &&
           x < sheet.x + PICKER_SHEET_SIZE && y < sheet.y + PICKER_SHEET_SIZE;
}

void picker_draw(const Picker* picker, tic_mem* tic, u8 fg, u8 select)
{
    tic_rect sheet;
    sheetRect(picker, &sheet);

    tic_api_rect(tic, sheet.x, sheet.y, PICKER_SHEET_SIZE, PICKER_SHEET_SIZE, tic_color_black);

    // The whole page is raw: the 255 glyph cells and the width/height cell.
    const tic_font_data* face = picker->view.face ? &tic->ram->fontAlt : &tic->ram->font;
    const u8* data = (const u8*)face;

    for(s32 cell = 0; cell < PICKER_CELLS; cell++)
    {
        const s32 x = sheet.x + (cell % PICKER_COLS) * PICKER_CELL_SIZE;
        const s32 y = sheet.y + (cell / PICKER_COLS) * PICKER_CELL_SIZE;

        for(s32 row = 0; row < PICKER_CELL_SIZE; row++)
        {
            const u8 bits = data[cell * BITS_IN_BYTE + row];

            for(s32 bit = 0; bit < PICKER_CELL_SIZE; bit++)
                if(bits & (1 << bit))
                    tic_api_pix(tic, x + bit, y + row, fg, false);
        }
    }

    // The selected cell: a filled square, its glyph redrawn over it.
    tic_rect selected;
    picker_cell_rect(picker, picker->index, &selected);
    tic_api_rect(tic, selected.x, selected.y, PICKER_CELL_SIZE, PICKER_CELL_SIZE, select);

    for(s32 row = 0; row < PICKER_CELL_SIZE; row++)
    {
        const u8 bits = data[picker->index * BITS_IN_BYTE + row];

        for(s32 bit = 0; bit < PICKER_CELL_SIZE; bit++)
            if(bits & (1 << bit))
                tic_api_pix(tic, selected.x + bit, selected.y + row, fg, false);
    }

    // The frame's left and top sit outside the sheet, so the selection square
    // at the first row/column stays whole.
    tic_api_rectb(tic, sheet.x - 1, sheet.y - 1, PICKER_SHEET_SIZE + 1, PICKER_SHEET_SIZE + 1, tic_color_white);
}
