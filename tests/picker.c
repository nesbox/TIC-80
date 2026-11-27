/* The character picker links with the text model alone: its 160-glyph grid,
 * keys, pointer and character insertion are driven with no editor and no
 * studio, over the core's two faces.
 *
 * Target picker-test in cmake/tests.cmake; `ctest -R picker` runs it.
 */
#include "studio/editors/code/picker.h"
#include "fontmap.h"
#include "core/core.h"
#include "tools.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static tic_mem* Tic;

static char Inserted[64];
static s32 Inserts;

static void insert(void* host, const char* text)
{
    (void)host;
    snprintf(Inserted, sizeof Inserted, "%s", text);
    Inserts++;
}

static void reset(void)
{
    Inserts = 0;
    Inserted[0] = '\0';
}

static PickerDeps deps(void)
{
    return (PickerDeps){
        .host = NULL,
        .insert = insert,
    };
}

// The collection index of a cell the table gives a code point.
static s32 indexOf(u32 codepoint)
{
    const u8 cell = tic_font_slot(codepoint);
    assert(cell != TIC_FONT_SLOT_NONE);
    return cell < 32 ? cell : cell - 95;
}

static void testNavigation(void)
{
    Picker picker;
    picker_init(&picker);

    assert(!picker.view.open && !picker.view.face && picker.index == 0);

    picker_open(&picker);
    assert(picker.view.open && picker.index == 0);

    PickerDeps js = deps();

    assert(picker_key(&picker, &js, tic_key_right));
    assert(picker.index == 1);

    assert(picker_key(&picker, &js, tic_key_down));
    assert(picker.index == 1 + PICKER_COLS);

    assert(picker_key(&picker, &js, tic_key_left));
    assert(picker.index == PICKER_COLS);

    assert(picker_key(&picker, &js, tic_key_up));
    assert(picker.index == 0);

    // The edges keep the selection.
    assert(picker_key(&picker, &js, tic_key_up));
    assert(picker.index == 0);
    assert(picker_key(&picker, &js, tic_key_left));
    assert(picker.index == 0);

    picker.index = PICKER_SLOTS - 1;
    assert(picker_key(&picker, &js, tic_key_right));
    assert(picker.index == PICKER_SLOTS - 1);

    assert(picker_key(&picker, &js, tic_key_tab));
    assert(picker.view.face);
    assert(picker_key(&picker, &js, tic_key_tab));
    assert(!picker.view.face);

    // A key the picker does not know stays with the editor.
    assert(!picker_key(&picker, &js, tic_key_a));

    // The numpad Enter inserts too.
    picker.index = indexOf(0x2502);
    assert(picker_key(&picker, &js, tic_key_numpadenter));
    assert(Inserts == 1 && !picker.view.open);

    puts("navigation ok");
}

static void testInsert(void)
{
    reset();

    Picker picker;
    picker_init(&picker);
    picker_open(&picker);

    // The left arrow, in list order.
    picker.index = indexOf(0x2190);

    PickerDeps js = deps();
    char text[32];

    assert(strcmp(picker_insert_text(&picker, text, sizeof text), "\xE2\x86\x90") == 0);

    assert(picker_key(&picker, &js, tic_key_return));
    assert(Inserts == 1);
    assert(strcmp(Inserted, "\xE2\x86\x90") == 0);
    assert(!picker.view.open);

    puts("character insert ok");
}

static void testEscape(void)
{
    reset();

    Picker picker;
    picker_init(&picker);
    picker_open(&picker);

    PickerDeps js = deps();

    assert(picker_key(&picker, &js, tic_key_escape));
    assert(!picker.view.open);
    assert(Inserts == 0);

    puts("escape ok");
}

static void testMouse(void)
{
    reset();

    Picker picker;
    picker_init(&picker);
    picker_open(&picker);

    PickerDeps js = deps();
    tic_rect rect;

    picker_cell_rect(5, &rect);
    picker_hover(&picker, &js, rect.x + 2, rect.y + 2);
    assert(picker.index == 5);

    // A click on a cell inserts and closes.
    picker_cell_rect(indexOf(0x2502), &rect);
    assert(picker_click(&picker, &js, rect.x + 2, rect.y + 2));
    assert(Inserts == 1 && !picker.view.open);
    assert(strcmp(Inserted, "\xE2\x94\x82") == 0);

    // A click outside closes without inserting.
    picker_open(&picker);
    assert(picker_click(&picker, &js, 0, TIC80_HEIGHT - 1));
    assert(!picker.view.open);
    assert(Inserts == 1);

    puts("mouse ok");
}

static void testEmptyAltCells(void)
{
    assert(!picker_slot_empty(Tic, tic_font_slot(0x2500))); // the alt draws the light line
    assert(picker_slot_empty(Tic, tic_font_slot(0x1F9EA)));  // no alt glyph for the potion

    reset();

    Picker picker;
    picker_init(&picker);
    picker_open(&picker);
    picker.view.face = true;

    tic_api_cls(Tic, tic_color_black);
    picker_draw(&picker, Tic, tic_color_black, tic_color_white, tic_color_red, tic_color_green);

    // The empty cell carries the dimmed dot in the middle of its alt cell.
    tic_rect rect;
    picker_cell_rect(indexOf(0x1F9EA), &rect);
    const u8 pixel = tic_tool_peek4(Tic->ram->vram.screen.data,
                                    (rect.y + TIC_FONT_HEIGHT / 2) * TIC80_WIDTH + rect.x + 4);
    assert(pixel == tic_color_green);

    puts("empty alt cells ok");
}

static void testLabels(void)
{
    Picker picker;
    picker_init(&picker);
    picker.index = indexOf(0x2190);

    assert(strcmp(picker_category(tic_font_slot(0x2190)), "ARROWS") == 0);
    assert(strcmp(picker_category(tic_font_slot(0x2502)), "BOX DRAWING") == 0);
    assert(strcmp(picker_category(tic_font_slot(0x2588)), "BLOCKS") == 0);
    assert(strcmp(picker_category(tic_font_slot(0x25A0)), "SHAPES") == 0);
    assert(strcmp(picker_category(tic_font_slot(0x1F511)), "ICONS") == 0);
    assert(strcmp(picker_category(tic_font_slot(0x00B1)), "MATH") == 0);

    puts("labels ok");
}

int main(void)
{
    Tic = tic_core_create(TIC80_SAMPLERATE, TIC80_PIXEL_COLOR_RGBA8888);
    assert(Tic);

    testNavigation();
    testInsert();
    testEscape();
    testMouse();
    testEmptyAltCells();
    testLabels();

    tic_core_close(Tic);

    return 0;
}
