/* The character map links with the text model alone: the raw 16x16 sheet,
 * its right-aligned slide, keys, pointer, the insert-and-stay flows and the
 * sampled cell are driven with no editor and no studio, over both faces.
 *
 * Target picker-test in cmake/tests.cmake; `ctest -R picker` runs it.
 */
#include "studio/editors/code/picker.h"
#include "studio/layout.h"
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

static u8 pixelAt(s32 x, s32 y)
{
    return tic_tool_peek4(Tic->ram->vram.screen.data, y * TIC80_WIDTH + x);
}

// The sheet starts off the right edge, slides to the screen's right edge in
// the animation's frames, and slides out again when closed.
static void testSheet(void)
{
    Picker picker;
    picker_init(&picker);

    assert(!picker.view.open && !picker.view.closing && !picker.view.face);
    assert(!picker_active(&picker) && picker.index == 0 && picker.slide == 0);

    tic_rect sheet;
    picker_sheet_rect(&picker, &sheet);
    assert(sheet.x == TIC80_WIDTH && sheet.y == STUDIO_BAR_HEIGHT + 1);
    assert(sheet.w == PICKER_SHEET_SIZE && sheet.h == PICKER_SHEET_SIZE);

    picker_open(&picker);
    assert(picker.view.open && !picker.view.closing && picker_active(&picker));
    assert(picker.index == 0 && picker.slide == 0);

    picker_tick(&picker);
    picker_sheet_rect(&picker, &sheet);
    assert(picker.slide == PICKER_SHEET_SIZE / STUDIO_ANIM_TIME);
    assert(sheet.x == TIC80_WIDTH - PICKER_SHEET_SIZE / STUDIO_ANIM_TIME);

    for(s32 i = 1; i < STUDIO_ANIM_TIME; i++)
        picker_tick(&picker);

    picker_sheet_rect(&picker, &sheet);
    assert(picker.slide == PICKER_SHEET_SIZE);
    assert(sheet.x == TIC80_WIDTH - PICKER_SHEET_SIZE);
    assert(sheet.x + sheet.w == TIC80_WIDTH);
    assert(sheet.y + sheet.h <= TIC80_HEIGHT);

    tic_rect cell;
    picker_cell_rect(&picker, 0, &cell);
    assert(cell.x == sheet.x && cell.y == sheet.y);
    assert(cell.w == PICKER_CELL_SIZE && cell.h == PICKER_CELL_SIZE);

    picker_cell_rect(&picker, PICKER_CELLS - 1, &cell);
    assert(cell.x == sheet.x + (PICKER_COLS - 1) * PICKER_CELL_SIZE);
    assert(cell.y == sheet.y + (PICKER_COLS - 1) * PICKER_CELL_SIZE);

    assert(picker_contains(&picker, sheet.x, sheet.y));
    assert(picker_contains(&picker, sheet.x + PICKER_SHEET_SIZE - 1, sheet.y + PICKER_SHEET_SIZE - 1));
    assert(!picker_contains(&picker, sheet.x - 1, sheet.y));
    assert(!picker_contains(&picker, sheet.x + PICKER_SHEET_SIZE, sheet.y));

    picker_close(&picker);
    assert(!picker.view.open && picker.view.closing && picker_active(&picker));

    for(s32 i = 0; i < STUDIO_ANIM_TIME; i++)
    {
        picker_tick(&picker);

        if(i + 1 < STUDIO_ANIM_TIME)
        {
            picker_sheet_rect(&picker, &sheet);
            assert(sheet.x > TIC80_WIDTH - PICKER_SHEET_SIZE);
        }
    }

    assert(!picker_active(&picker) && !picker.view.closing && picker.slide == 0);
    picker_sheet_rect(&picker, &sheet);
    assert(sheet.x == TIC80_WIDTH);

    puts("sheet slide ok");
}

// The page is the face's raw bytes on black with a white frame; the selection
// is a filled square in the select colour, the cell's glyph redrawn over it.
static void testRender(void)
{
    Picker picker;
    picker_init(&picker);
    picker_open(&picker);

    for(s32 i = 0; i < STUDIO_ANIM_TIME; i++)
        picker_tick(&picker);

    tic_rect sheet;
    picker_sheet_rect(&picker, &sheet);

    const u8* font = (const u8*)&Tic->ram->font;
    const u8 bits = font[65 * BITS_IN_BYTE];
    const s32 x = sheet.x + (65 % PICKER_COLS) * PICKER_CELL_SIZE;
    const s32 y = sheet.y + (65 / PICKER_COLS) * PICKER_CELL_SIZE;

    tic_api_cls(Tic, tic_color_black);
    picker_draw(&picker, Tic, tic_color_white, tic_color_red);

    for(s32 bit = 0; bit < PICKER_CELL_SIZE; bit++)
        assert(pixelAt(x + bit, y) == ((bits & (1 << bit)) ? tic_color_white : tic_color_black));

    // The white frame: the left/top outside the sheet, the right/bottom on its edge.
    assert(pixelAt(sheet.x + PICKER_SHEET_SIZE - 1, sheet.y - 1) == tic_color_white);
    assert(pixelAt(sheet.x - 1, sheet.y + PICKER_SHEET_SIZE - 1) == tic_color_white);

    // The selection is a filled square; the cell's glyph stays on top.
    tic_rect cell;
    picker_cell_rect(&picker, 0, &cell);
    assert(pixelAt(cell.x, cell.y) == tic_color_red);           // the square, not the frame
    assert(pixelAt(cell.x + 4, cell.y + 2) == tic_color_white); // the light line
    assert(pixelAt(cell.x + 4, cell.y + 4) == tic_color_red);

    // The 256th cell is the width/height pair, drawn raw; the frame is its
    // right column.
    const u8 params = font[(PICKER_CELLS - 1) * BITS_IN_BYTE];
    const s32 px = sheet.x + ((PICKER_CELLS - 1) % PICKER_COLS) * PICKER_CELL_SIZE;
    const s32 py = sheet.y + ((PICKER_CELLS - 1) / PICKER_COLS) * PICKER_CELL_SIZE;

    for(s32 bit = 0; bit < PICKER_CELL_SIZE - 1; bit++)
        assert(pixelAt(px + bit, py) == ((params & (1 << bit)) ? tic_color_white : tic_color_black));

    assert(pixelAt(px + PICKER_CELL_SIZE - 1, py) == tic_color_white);

    // The keyboard/pointer selection moves the square; the glyph is over it.
    picker.index = 65;
    tic_api_cls(Tic, tic_color_black);
    picker_draw(&picker, Tic, tic_color_white, tic_color_red);

    picker_cell_rect(&picker, 65, &cell);
    assert(pixelAt(cell.x, cell.y) == tic_color_red);
    assert(pixelAt(cell.x + 3, cell.y + 3) == tic_color_white); // the A's bar
    assert(pixelAt(cell.x + 4, cell.y) == tic_color_red);       // a blank of the square

    // The alt face draws the alt page.
    picker.index = 0;
    picker.view.face = true;
    tic_api_cls(Tic, tic_color_black);
    picker_draw(&picker, Tic, tic_color_white, tic_color_red);

    const u8* alt = (const u8*)&Tic->ram->fontAlt;
    const u8 altBits = alt[65 * BITS_IN_BYTE];

    for(s32 bit = 0; bit < PICKER_CELL_SIZE; bit++)
        assert(pixelAt(x + bit, y) == ((altBits & (1 << bit)) ? tic_color_white : tic_color_black));

    puts("raw sheet ok");
}

static void testInsert(void)
{
    reset();

    Picker picker;
    picker_init(&picker);
    picker_open(&picker);

    PickerDeps d = deps();
    char text[8];

    // The light vertical, the cell of U+2502; Enter inserts and stays.
    picker.index = tic_font_slot(0x2502);
    assert(picker.index == 1);
    assert(strcmp(picker_insert_text(&picker, text, sizeof text), "\xE2\x94\x82") == 0);

    assert(picker_key(&picker, &d, tic_key_return));
    assert(Inserts == 1 && strcmp(Inserted, "\xE2\x94\x82") == 0);
    assert(picker.view.open && !picker.view.closing && picker_active(&picker));

    // A second one in a row, another cell.
    picker.index = 2;
    assert(picker_key(&picker, &d, tic_key_return));
    assert(Inserts == 2 && strcmp(Inserted, "\xE2\x94\x8C") == 0);
    assert(picker.view.open);

    // Escape closes with the slide; the closing takes no keys.
    assert(picker_key(&picker, &d, tic_key_escape));
    assert(!picker.view.open && picker.view.closing && picker_active(&picker));
    assert(!picker_key(&picker, &d, tic_key_right));

    for(s32 i = 0; i < STUDIO_ANIM_TIME; i++)
        picker_tick(&picker);

    assert(!picker_active(&picker));

    // An ASCII cell inserts its character.
    reset();
    picker_open(&picker);
    picker.index = 'A';
    assert(strcmp(picker_insert_text(&picker, text, sizeof text), "A") == 0);
    assert(picker_key(&picker, &d, tic_key_return));
    assert(Inserts == 1 && strcmp(Inserted, "A") == 0);
    assert(picker.view.open);

    // The width/height cell inserts nothing and keeps the map open.
    reset();
    picker_open(&picker);
    picker.index = PICKER_CELLS - 1;
    assert(strcmp(picker_insert_text(&picker, text, sizeof text), "") == 0);
    assert(picker_key(&picker, &d, tic_key_return));
    assert(Inserts == 0);
    assert(picker.view.open);

    assert(picker_key(&picker, &d, tic_key_escape));
    for(s32 i = 0; i < STUDIO_ANIM_TIME; i++)
        picker_tick(&picker);

    puts("insertion ok");
}

static void testNavigation(void)
{
    Picker picker;
    picker_init(&picker);
    picker_open(&picker);

    PickerDeps d = deps();

    assert(picker_key(&picker, &d, tic_key_right));
    assert(picker.index == 1);

    assert(picker_key(&picker, &d, tic_key_down));
    assert(picker.index == 1 + PICKER_COLS);

    assert(picker_key(&picker, &d, tic_key_left));
    assert(picker.index == PICKER_COLS);

    assert(picker_key(&picker, &d, tic_key_up));
    assert(picker.index == 0);

    assert(picker_key(&picker, &d, tic_key_up));
    assert(picker.index == 0);

    assert(picker_key(&picker, &d, tic_key_left));
    assert(picker.index == 0);

    picker.index = PICKER_CELLS - 1;
    assert(picker_key(&picker, &d, tic_key_right));
    assert(picker.index == PICKER_CELLS - 1);
    assert(picker_key(&picker, &d, tic_key_down));
    assert(picker.index == PICKER_CELLS - 1);

    assert(picker_key(&picker, &d, tic_key_tab));
    assert(picker.view.face);
    assert(picker_key(&picker, &d, tic_key_tab));
    assert(!picker.view.face);

    assert(!picker_key(&picker, &d, tic_key_a));

    // The numpad Enter inserts too and keeps the map open.
    reset();
    picker.index = 1;
    assert(picker_key(&picker, &d, tic_key_numpadenter));
    assert(Inserts == 1 && picker.view.open);

    assert(picker_key(&picker, &d, tic_key_escape));
    assert(!picker_key(&picker, &d, tic_key_right));

    puts("navigation ok");
}

static void testMouse(void)
{
    reset();

    Picker picker;
    picker_init(&picker);
    picker_open(&picker);

    for(s32 i = 0; i < STUDIO_ANIM_TIME; i++)
        picker_tick(&picker);

    PickerDeps d = deps();
    tic_rect cell;

    picker_cell_rect(&picker, 5, &cell);
    picker_hover(&picker, cell.x + 2, cell.y + 2);
    assert(picker.index == 5);

    // The keys keep the selection while the pointer rests over the sheet; a
    // moved pointer takes it back.
    assert(picker_key(&picker, &d, tic_key_right));
    assert(picker.index == 6);
    picker_hover(&picker, cell.x + 2, cell.y + 2);
    assert(picker.index == 6);
    picker_hover(&picker, cell.x + 2 + 2 * PICKER_CELL_SIZE, cell.y + 2);
    assert(picker.index == 7);

    picker_hover(&picker, 0, 0);
    assert(picker.index == 7);

    // Clicks on cells insert and leave the map open.
    picker_cell_rect(&picker, 1, &cell);
    assert(picker_click(&picker, &d, cell.x + 2, cell.y + 2));
    assert(Inserts == 1 && strcmp(Inserted, "\xE2\x94\x82") == 0);
    assert(picker.view.open);

    picker_cell_rect(&picker, 2, &cell);
    assert(picker_click(&picker, &d, cell.x + 2, cell.y + 2));
    assert(Inserts == 2 && strcmp(Inserted, "\xE2\x94\x8C") == 0);
    assert(picker.view.open);

    // A click outside closes with the slide; the closing takes no pointer.
    assert(picker_click(&picker, &d, 0, 0));
    assert(!picker.view.open && picker.view.closing);
    assert(Inserts == 2);

    picker_hover(&picker, cell.x + 2, cell.y + 2);
    picker_click(&picker, &d, cell.x + 2, cell.y + 2);
    assert(Inserts == 2);

    for(s32 i = 0; i < STUDIO_ANIM_TIME; i++)
        picker_tick(&picker);

    puts("mouse ok");
}

int main(void)
{
    Tic = tic_core_create(TIC80_SAMPLERATE, TIC80_PIXEL_COLOR_RGBA8888);
    assert(Tic);

    testSheet();
    testRender();
    testInsert();
    testNavigation();
    testMouse();

    tic_core_close(Tic);

    return 0;
}
