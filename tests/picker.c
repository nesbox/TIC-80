/* The character picker links with the text model alone: its grid, keys,
 * pointer and insertion text are driven with no editor and no studio, over the
 * core's two faces.
 *
 * Target picker-test in cmake/tests.cmake; `ctest -R picker` runs it.
 */
#include "studio/editors/code/picker.h"
#include "script.h"
#include "core/core.h"
#include "tools.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char Buffer[TIC_CODE_SIZE];
static Text Text_;
static tic_mem* Tic;

static char Inserted[64];
static s32 Inserts;

static void insert(void* host, const char* text)
{
    (void)host;
    snprintf(Inserted, sizeof Inserted, "%s", text);
    Inserts++;
}

static const tic_script UnicodeScript =
    {
        .name = "js",
        .singleComment = "//",
        .stdStringStartEnd = "\"",
        .unicode = true,
        .byteEscape = NULL,
};

static const tic_script ByteScript =
    {
        .name = "lua",
        .singleComment = "--",
        .stdStringStartEnd = "'",
        .unicode = false,
        .byteEscape = "\\x%02X",
};

// A language that leaves stdStringStartEnd NULL prints Unicode: the editor's
// syntax model reads NULL as the default quote pair.
static const tic_script NullQuoteScript =
    {
        .name = "js-like",
        .singleComment = "//",
        .stdStringStartEnd = NULL,
        .unicode = true,
        .byteEscape = NULL,
};

static const tic_script RawScript =
    {
        .name = "forth",
        .singleComment = "\\",
        .stdStringStartEnd = NULL,
        .unicode = false,
        .byteEscape = NULL,
};

static void setup(const char* initial, const tic_script* script)
{
    text_free(&Text_);
    memset(Buffer, 0, sizeof Buffer);
    strncpy(Buffer, initial, MAX_CODE);

    text_init(&Text_, Buffer, (TextOptions){.script = script, .tabSize = 4}, NULL, NULL);
    parseSyntaxColor(&Text_);

    Inserts = 0;
    Inserted[0] = '\0';
}

static PickerDeps deps(const tic_script* script)
{
    return (PickerDeps){
        .host = NULL,
        .text = &Text_,
        .script = script,
        .insert = insert,
    };
}

static void testNavigation(void)
{
    Picker picker;
    picker_init(&picker);

    assert(!picker.view.open && !picker.view.face && picker.index == 0);

    picker_open(&picker);
    assert(picker.view.open && picker.index == 0);

    PickerDeps uni = deps(&UnicodeScript);

    assert(picker_key(&picker, &uni, tic_key_right));
    assert(picker.index == 1);

    assert(picker_key(&picker, &uni, tic_key_down));
    assert(picker.index == 1 + PICKER_COLS);

    assert(picker_key(&picker, &uni, tic_key_left));
    assert(picker.index == PICKER_COLS);

    assert(picker_key(&picker, &uni, tic_key_up));
    assert(picker.index == 0);

    // The edges keep the selection.
    assert(picker_key(&picker, &uni, tic_key_up));
    assert(picker.index == 0);

    assert(picker_key(&picker, &uni, tic_key_tab));
    assert(picker.view.face);
    assert(picker_key(&picker, &uni, tic_key_tab));
    assert(!picker.view.face);

    // A key the picker does not know stays with the editor.
    assert(!picker_key(&picker, &uni, tic_key_a));

    // 0x9E is the duplicate square of 0xFE: a Unicode language skips it.
    picker.index = 0x9E - 0x7F - 1;
    assert(picker_key(&picker, &uni, tic_key_right));
    assert(picker.index == 0x9F - 0x7F);

    PickerDeps bytes = deps(&ByteScript);
    picker.index = 0x9E - 0x7F - 1;
    assert(picker_key(&picker, &bytes, tic_key_right));
    assert(picker.index == 0x9E - 0x7F);

    puts("navigation ok");
}

static void testInsertUnicode(void)
{
    setup("", &UnicodeScript);

    Picker picker;
    picker_init(&picker);
    picker_open(&picker);

    // Slot 0x80 is U+2190, the left arrow.
    picker.index = 0x80 - 0x7F;

    PickerDeps uni = deps(&UnicodeScript);
    char text[32];

    assert(strcmp(picker_insert_text(&picker, &uni, text, sizeof text), "\"\xE2\x86\x90\"") == 0);

    assert(picker_key(&picker, &uni, tic_key_return));
    assert(Inserts == 1);
    assert(strcmp(Inserted, "\"\xE2\x86\x90\"") == 0);
    assert(!picker.view.open);

    // A script with no quote set uses the default pair.
    setup("", &NullQuoteScript);

    picker_open(&picker);
    picker.index = 0x80 - 0x7F;

    PickerDeps quotes = deps(&NullQuoteScript);
    assert(strcmp(picker_insert_text(&picker, &quotes, text, sizeof text), "\"\xE2\x86\x90\"") == 0);

    setup("\"\"", &NullQuoteScript);
    Text_.cursor.position = Buffer + 1;

    picker_open(&picker);
    picker.index = 0x80 - 0x7F;

    quotes = deps(&NullQuoteScript);
    assert(strcmp(picker_insert_text(&picker, &quotes, text, sizeof text), "\xE2\x86\x90") == 0);

    // Inside a string the character stands alone.
    setup("\"\"", &UnicodeScript);
    Text_.cursor.position = Buffer + 1;

    picker_open(&picker);
    picker.index = 0x80 - 0x7F;

    uni = deps(&UnicodeScript);
    assert(strcmp(picker_insert_text(&picker, &uni, text, sizeof text), "\xE2\x86\x90") == 0);

    puts("unicode insert ok");
}

static void testInsertByteEscape(void)
{
    setup("", &ByteScript);

    Picker picker;
    picker_init(&picker);
    picker_open(&picker);

    // Slot 0xB3 is the vertical box line.
    picker.index = 0xB3 - 0x7F;

    PickerDeps bytes = deps(&ByteScript);
    char text[32];

    assert(strcmp(picker_insert_text(&picker, &bytes, text, sizeof text), "'\\xB3'") == 0);

    // Inside a string only the escape goes in.
    setup("''", &ByteScript);
    Text_.cursor.position = Buffer + 1;

    picker_open(&picker);
    picker.index = 0xB3 - 0x7F;

    bytes = deps(&ByteScript);
    assert(strcmp(picker_insert_text(&picker, &bytes, text, sizeof text), "\\xB3") == 0);

    // A language with no escape takes the raw byte, and wraps nothing.
    setup("", &RawScript);

    picker_open(&picker);
    picker.index = 0xB3 - 0x7F;

    PickerDeps raw = deps(&RawScript);
    picker_insert_text(&picker, &raw, text, sizeof text);
    assert(text[0] == (char)0xB3 && text[1] == '\0');

    puts("byte escape ok");
}

static void testEscape(void)
{
    setup("", &UnicodeScript);

    Picker picker;
    picker_init(&picker);
    picker_open(&picker);

    PickerDeps uni = deps(&UnicodeScript);

    assert(picker_key(&picker, &uni, tic_key_escape));
    assert(!picker.view.open);
    assert(Inserts == 0);

    puts("escape ok");
}

static void testMouse(void)
{
    setup("", &UnicodeScript);

    Picker picker;
    picker_init(&picker);
    picker_open(&picker);

    PickerDeps uni = deps(&UnicodeScript);
    tic_rect rect;

    picker_cell_rect(0x9E - 0x7F - 1, &rect);
    picker_hover(&picker, &uni, rect.x + 2, rect.y + 2);
    assert(picker.index == 0x9D - 0x7F);

    // A hover over the disabled duplicate leaves the selection where it was.
    picker_cell_rect(0x9E - 0x7F, &rect);
    picker_hover(&picker, &uni, rect.x + 2, rect.y + 2);
    assert(picker.index == 0x9D - 0x7F);

    // A click on it inserts nothing and keeps the picker open.
    assert(picker_click(&picker, &uni, rect.x + 2, rect.y + 2));
    assert(Inserts == 0 && picker.view.open);

    // A click on a live cell inserts and closes.
    picker_cell_rect(0x80 - 0x7F, &rect);
    assert(picker_click(&picker, &uni, rect.x + 2, rect.y + 2));
    assert(Inserts == 1 && !picker.view.open);
    assert(strcmp(Inserted, "\"\xE2\x86\x90\"") == 0);

    // A click outside closes without inserting.
    picker_open(&picker);
    assert(picker_click(&picker, &uni, 0, TIC80_HEIGHT - 1));
    assert(!picker.view.open);
    assert(Inserts == 1);

    puts("mouse ok");
}

static void testEmptyAltCells(void)
{
    assert(!picker_slot_empty(Tic, 0x7F)); // the alt face draws the house
    assert(picker_slot_empty(Tic, 0x91));  // no alt glyph for the heart

    setup("", &UnicodeScript);

    Picker picker;
    picker_init(&picker);
    picker_open(&picker);
    picker.view.face = true;

    PickerDeps uni = deps(&UnicodeScript);
    tic_api_cls(Tic, tic_color_black);
    picker_draw(&picker, &uni, Tic, tic_color_black, tic_color_white, tic_color_red, tic_color_green);

    // The empty cell carries the dimmed dot in the middle of its alt cell.
    tic_rect rect;
    picker_cell_rect(0x91 - 0x7F, &rect);
    const u8 pixel = tic_tool_peek4(Tic->ram->vram.screen.data,
                                    (rect.y + TIC_FONT_HEIGHT / 2) * TIC80_WIDTH + rect.x + 4);
    assert(pixel == tic_color_green);

    puts("empty alt cells ok");
}

static void testLabels(void)
{
    Picker picker;
    picker_init(&picker);
    picker.index = 0x80 - 0x7F;

    char hex[8];
    assert(strcmp(picker_slot_hex(&picker, hex), "80") == 0);

    assert(strcmp(picker_category(0x80), "ARROWS") == 0);
    assert(strcmp(picker_category(0xB3), "BOX DRAWING") == 0);
    assert(strcmp(picker_category(0x7F), "SYMBOLS") == 0);
    assert(strcmp(picker_category(0xFE), "SHAPES") == 0);
    assert(strcmp(picker_category(0xA0), "BLOCKS") == 0);
    assert(strcmp(picker_category(0xE0), "GREEK") == 0);

    puts("labels ok");
}

int main(void)
{
    Tic = tic_core_create(TIC80_SAMPLERATE, TIC80_PIXEL_COLOR_RGBA8888);
    assert(Tic);

    testNavigation();
    testInsertUnicode();
    testInsertByteEscape();
    testEscape();
    testMouse();
    testEmptyAltCells();
    testLabels();

    text_free(&Text_);
    tic_core_close(Tic);

    return 0;
}
