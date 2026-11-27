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
#include "script.h"
#include "studio/layout.h"

#include <stdio.h>
#include <string.h>

#define PICKER_CELL_WIDTH  10
#define PICKER_CELL_HEIGHT 9
#define PICKER_PANEL_W     (PICKER_COLS * PICKER_CELL_WIDTH + 16)
#define PICKER_PANEL_X     ((TIC80_WIDTH - PICKER_PANEL_W) / 2)
#define PICKER_PANEL_Y     (STUDIO_BAR_HEIGHT + 1)
#define PICKER_TITLE_Y     (PICKER_PANEL_Y + 3)
#define PICKER_GRID_X      ((TIC80_WIDTH - PICKER_COLS * PICKER_CELL_WIDTH) / 2)
#define PICKER_GRID_Y      (PICKER_PANEL_Y + 14)
#define PICKER_INFO_Y      (PICKER_GRID_Y + (PICKER_SLOTS / PICKER_COLS) * PICKER_CELL_HEIGHT + 3)
#define PICKER_PANEL_H     (PICKER_INFO_Y + 20 - PICKER_PANEL_Y)

static u8 pickerSlot(const Picker* picker)
{
    return (u8)(0x7F + picker->index);
}

void picker_init(Picker* picker)
{
    *picker = (Picker){
        .view = {.open = false, .face = false},
        .index = 0,
    };
}

void picker_open(Picker* picker)
{
    picker->view.open = true;
    picker->index = 0;
}

bool picker_slot_enabled(const Picker* picker, const PickerDeps* deps, u8 slot)
{
    (void)picker;

    if(deps->script && deps->script->unicode && slot == 0x9E)
        return false;

    return true;
}

bool picker_slot_empty(tic_mem* tic, u8 slot)
{
    const u8* glyph = tic->ram->fontAlt.data + slot * BITS_IN_BYTE;

    for(s32 i = 0; i < BITS_IN_BYTE; i++)
        if(glyph[i])
            return false;

    return true;
}

static const char* slotCategory(u8 slot)
{
    const u32 codepoint = tic_font_codepoint(slot);

    if(codepoint < 0x0400)
        return codepoint >= 0x0390 ? "GREEK" : "LATIN";

    if(codepoint >= 0x1F000)
        return "EMOJI";

    if(codepoint < 0x2000)
        return "SYMBOLS";

    if(codepoint < 0x2200)
        return "ARROWS";

    if(codepoint < 0x2300)
        return "MATH";

    if(codepoint < 0x2500)
        return "SYMBOLS";

    if(codepoint < 0x2580)
        return "BOX DRAWING";

    if(codepoint < 0x25A0)
        return "BLOCKS";

    if(codepoint < 0x2600)
        return "SHAPES";

    return "SYMBOLS";
}

const char* picker_category(u8 slot)
{
    return slotCategory(slot);
}

const char* picker_slot_hex(const Picker* picker, char* buffer)
{
    snprintf(buffer, 8, "%02X", pickerSlot(picker));
    return buffer;
}

const char* picker_insert_text(const Picker* picker, const PickerDeps* deps, char* buffer, s32 size)
{
    const u8 slot = pickerSlot(picker);
    const struct tic_script* script = deps->script;
    char body[16] = {0};

    if(script && script->unicode)
    {
        const u32 codepoint = tic_font_codepoint(slot);

        if(codepoint)
            tic_font_utf8_encode(codepoint, body);
        else
            body[0] = '?';
    }
    else if(script && script->byteEscape)
        snprintf(body, sizeof body, script->byteEscape, slot);
    else
        body[0] = (char)slot;

    const bool inString = deps->text->state &&
                          getState(deps->text, deps->text->cursor.position)->syntax == SyntaxType_STRING;
    // NULL in the syntax model means the default quote pair, not no strings.
    const char quote = script && script->stdStringStartEnd
                           ? script->stdStringStartEnd[0]
                           : (script && (script->unicode || script->byteEscape) ? '"' : 0);

    if(inString || !quote)
        snprintf(buffer, size, "%s", body);
    else
        snprintf(buffer, size, "%c%s%c", quote, body, quote);

    return buffer;
}

static void insertSelected(Picker* picker, const PickerDeps* deps)
{
    char text[32];

    picker_insert_text(picker, deps, text, sizeof text);

    if(deps->insert)
        deps->insert(deps->host, text);

    picker->view.open = false;
}

// Moves the selection to the next enabled slot in the direction, or keeps it.
static void moveSelection(Picker* picker, const PickerDeps* deps, s32 delta)
{
    s32 index = picker->index;

    while(true)
    {
        index += delta;

        if(index < 0 || index >= PICKER_SLOTS)
            return;

        if(picker_slot_enabled(picker, deps, (u8)(0x7F + index)))
        {
            picker->index = index;
            return;
        }
    }
}

bool picker_key(Picker* picker, const PickerDeps* deps, tic_key key)
{
    switch(key)
    {
        case tic_key_left: moveSelection(picker, deps, -1); return true;
        case tic_key_right: moveSelection(picker, deps, 1); return true;
        case tic_key_up: moveSelection(picker, deps, -PICKER_COLS); return true;
        case tic_key_down: moveSelection(picker, deps, PICKER_COLS); return true;
        case tic_key_tab: picker->view.face = !picker->view.face; return true;
        case tic_key_return: insertSelected(picker, deps); return true;
        case tic_key_escape: picker->view.open = false; return true;
        default: return false;
    }
}

// The slot under the pointer, or -1 outside the grid.
static s32 gridSlot(s32 x, s32 y)
{
    const s32 column = (x - PICKER_GRID_X) / PICKER_CELL_WIDTH;
    const s32 row = (y - PICKER_GRID_Y) / PICKER_CELL_HEIGHT;

    if(x < PICKER_GRID_X || y < PICKER_GRID_Y || column < 0 || column >= PICKER_COLS ||
       row < 0 || row >= PICKER_SLOTS / PICKER_COLS)
        return -1;

    return row * PICKER_COLS + column;
}

void picker_hover(Picker* picker, const PickerDeps* deps, s32 x, s32 y)
{
    const s32 index = gridSlot(x, y);

    if(index >= 0 && picker_slot_enabled(picker, deps, (u8)(0x7F + index)))
        picker->index = index;
}

bool picker_click(Picker* picker, const PickerDeps* deps, s32 x, s32 y)
{
    const s32 index = gridSlot(x, y);

    if(index < 0)
    {
        // A click outside the grid leaves the picker without inserting.
        if(x < PICKER_PANEL_X || x >= PICKER_PANEL_X + PICKER_PANEL_W ||
           y < PICKER_PANEL_Y || y >= PICKER_PANEL_Y + PICKER_PANEL_H)
            picker->view.open = false;

        return true;
    }

    if(!picker_slot_enabled(picker, deps, (u8)(0x7F + index)))
        return true;

    picker->index = index;
    insertSelected(picker, deps);

    return true;
}

void picker_cell_rect(s32 index, tic_rect* rect)
{
    *rect = (tic_rect){
        PICKER_GRID_X + (index % PICKER_COLS) * PICKER_CELL_WIDTH,
        PICKER_GRID_Y + (index / PICKER_COLS) * PICKER_CELL_HEIGHT,
        PICKER_CELL_WIDTH,
        PICKER_CELL_HEIGHT,
    };
}

static void drawCell(const Picker* picker, const PickerDeps* deps, tic_mem* tic, u8 bg, u8 fg, u8 select, u8 dim, s32 index)
{
    const u8 slot = (u8)(0x7F + index);
    tic_rect rect;
    picker_cell_rect(index, &rect);

    const s32 x = rect.x;
    const s32 y = rect.y;
    const bool selected = index == picker->index;
    const bool enabled = picker_slot_enabled(picker, deps, slot);
    const bool empty = picker->view.face && picker_slot_empty(tic, slot);
    const s32 width = picker->view.face ? TIC_ALTFONT_WIDTH : TIC_FONT_WIDTH;
    const s32 glyphX = x + (PICKER_CELL_WIDTH - width) / 2;
    u8 color = selected ? bg : (enabled ? fg : dim);

    if(selected)
        tic_api_rect(tic, x, y - 1, PICKER_CELL_WIDTH, PICKER_CELL_HEIGHT, select);

    if(empty)
    {
        // A dimmed dot marks a cell the alt face has no glyph for.
        tic_api_rect(tic, x + PICKER_CELL_WIDTH / 2 - 1, y + TIC_FONT_HEIGHT / 2, 2, 1, dim);
        return;
    }

    tic_api_print(tic, (char[]){slot, 0}, glyphX, y, color, true, 1, picker->view.face);
}

void picker_draw(const Picker* picker, const PickerDeps* deps, tic_mem* tic, u8 bg, u8 fg, u8 select, u8 dim)
{
    char buffer[32];

    tic_api_rect(tic, PICKER_PANEL_X, PICKER_PANEL_Y, PICKER_PANEL_W, PICKER_PANEL_H, bg);
    tic_api_rectb(tic, PICKER_PANEL_X, PICKER_PANEL_Y, PICKER_PANEL_W, PICKER_PANEL_H, fg);

    tic_api_print(tic, picker->view.face ? "CHARACTERS: ALT" : "CHARACTERS", PICKER_PANEL_X + 4,
                  PICKER_TITLE_Y, fg, true, 1, true);

    for(s32 index = 0; index < PICKER_SLOTS; index++)
        drawCell(picker, deps, tic, bg, fg, select, dim, index);

    picker_slot_hex(picker, buffer);
    const char* category = picker_category((u8)(0x7F + picker->index));
    char header[32];
    snprintf(header, sizeof header, "%s %s", buffer, category);
    tic_api_print(tic, header, PICKER_PANEL_X + 4, PICKER_INFO_Y, fg, true, 1, true);

    picker_insert_text(picker, deps, buffer, sizeof buffer);
    char info[32];
    snprintf(info, sizeof info, "INSERTS %s", buffer);
    tic_api_print(tic, info, PICKER_PANEL_X + 4, PICKER_INFO_Y + 9, fg, true, 1, true);
}
