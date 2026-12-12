/* The code editor links without the studio: this file builds the editor with
 * its three models, the keyboard, the mouse and the ui modules, and a fake
 * host that records what the editor asks for.
 *
 * Target code-editor-test in cmake/tests.cmake; `ctest -R code-editor` runs it.
 */
#include "studio/editors/code/code.h"
#include "studio/editors/code/minimap.h"
#include "script.h"
#include "core/core.h"
#include "tools.h"

#include <assert.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Code Code_;
static CodeView View;
static CodeDeps Deps;
static tic_mem* Tic;
static tic_tiles Tiles;
static MouseState Mouse[3];

static char* Clipboard;

static bool systemTextOwned = false;
static char systemText = '\0';

static struct
{
    s32 runs;
    s32 saves;
    s32 toggles;
    CodeViewToggle toggle;
    char tooltip[64];

} Calls;

static bool isAlnum(char c)
{
    return isalnum((u8)c) || c == '_';
}

static const tic_script Script =
    {
        .name = "test",
        .singleComment = "--",
        .stdStringStartEnd = "\"",
        .lang_isalnum = isAlnum,
};

static const tic_script SlashScript =
    {
        .name = "slash",
        .singleComment = "//",
        .stdStringStartEnd = "\"",
        .lang_isalnum = isAlnum,
};

bool tic_sys_keyboard_text(char* text)
{
    if(!systemTextOwned)
        return false;

    *text = systemText;
    systemText = '\0';
    systemTextOwned = false;
    return true;
}

void tic_sys_clipboard_set(const char* text)
{
    free(Clipboard);
    Clipboard = strdup(text);
}

bool tic_sys_clipboard_has()
{
    return Clipboard != NULL;
}

char* tic_sys_clipboard_get()
{
    return Clipboard ? strdup(Clipboard) : NULL;
}

void tic_sys_clipboard_free(const char* text)
{
    free((void*)text);
}

static ViMode getViMode(void* host)
{
    (void)host;
    return VI_NORMAL;
}

static void setViMode(void* host, ViMode mode)
{
    (void)host;
    (void)mode;
}

static void runGame(void* host)
{
    (void)host;
    Calls.runs++;
}

static void saveProject(void* host)
{
    (void)host;
    Calls.saves++;
}

static void viewToggle(void* host, CodeViewToggle option)
{
    (void)host;
    Calls.toggles++;
    Calls.toggle = option;
}

static void tooltip(void* host, const char* text)
{
    (void)host;
    snprintf(Calls.tooltip, sizeof Calls.tooltip, "%s", text);
}

static void tickCore(void)
{
    tic_core_tick_start(Tic);
    tic_core_tick_io(Tic);
    tic_core_tick_end(Tic);
}

static void setup(const char* initial)
{
    memset(Tic->cart.code.data, 0, TIC_CODE_SIZE);
    strncpy(Tic->cart.code.data, initial, MAX_CODE);

    memset(&Tic->ram->input, 0, sizeof Tic->ram->input);
    memset(&Tic->ram->input.mouse, 0, sizeof Tic->ram->input.mouse);
    tickCore();

    memset(&Calls, 0, sizeof Calls);
    free(Clipboard);
    Clipboard = NULL;
    systemTextOwned = false;

    Deps = (CodeDeps){
        .host = NULL,
        .tic = Tic,
        .mouse = Mouse,
        .tiles = &Tiles,
        .getViMode = getViMode,
        .setViMode = setViMode,
        .runGame = runGame,
        .saveProject = saveProject,
        .viewToggle = viewToggle,
        .tooltip = tooltip,
    };

    View = (CodeView){
        .options =
            {
                .script = &Script,
                .tabSize = 4,
                .sidebar = true,
                .statusbar = true,
            },
    };

    memset(Mouse, 0, sizeof Mouse);

    initCode(&Code_, &Deps);
    code_set_view(&Code_, &View);
    code_tick(&Code_);
}

static void press(tic_mem* tic, tic_key key)
{
    memset(&tic->ram->input.keyboard, 0, sizeof tic->ram->input.keyboard);
    tic->ram->input.keyboard.keys[0] = key;
}

static void alsoDown(tic_mem* tic, tic_key key)
{
    for(s32 i = 0; i < TIC80_KEY_BUFFER; i++)
        if(!tic->ram->input.keyboard.keys[i])
        {
            tic->ram->input.keyboard.keys[i] = key;
            return;
        }
}

static void frame(void)
{
    code_set_view(&Code_, &View);
    code_tick(&Code_);
    tickCore();
}

static void keyFrame(tic_key key)
{
    press(Tic, key);
    frame();
}

static void modFrame(tic_key mod, tic_key key)
{
    press(Tic, key);
    alsoDown(Tic, mod);
    frame();
}

static void typeFrame(char c)
{
    press(Tic, tic_key_unknown);
    systemText = c;
    systemTextOwned = true;
    frame();
}

static void idleFrames(s32 count)
{
    for(s32 i = 0; i < count; i++)
    {
        press(Tic, tic_key_unknown);
        frame();
    }
}

static void testTyping(void)
{
    setup("abc\n");

    Code_.text.cursor.position = Tic->cart.code.data + 4;

    typeFrame('X');
    assert(strcmp(Tic->cart.code.data, "abc\nX") == 0);

    modFrame(tic_key_ctrl, tic_key_z);
    assert(strcmp(Tic->cart.code.data, "abc\n") == 0);

    modFrame(tic_key_ctrl, tic_key_y);
    assert(strcmp(Tic->cart.code.data, "abc\nX") == 0);

    puts("typing ok");
}

static void testClipboard(void)
{
    setup("abc\ndef\n");

    View.frame.clipboard = TIC_CLIPBOARD_COPY;
    frame();
    View.frame.clipboard = TIC_CLIPBOARD_NONE;

    assert(Clipboard != NULL);
    assert(strcmp(Clipboard, "abc\n") == 0);

    Code_.text.cursor.position = Tic->cart.code.data + 8;

    View.frame.clipboard = TIC_CLIPBOARD_PASTE;
    frame();
    View.frame.clipboard = TIC_CLIPBOARD_NONE;

    assert(strcmp(Tic->cart.code.data, "abc\ndef\nabc\n") == 0);

    puts("clipboard ok");
}

// The editor pastes and copies UTF-8 bytes as they are: the console's table
// arrives as characters, and a copy hands the same bytes outside.
static void testUtf8Clipboard(void)
{
    static const char Table[] = "\xE2\x95\x94\xE2\x95\x90\xE2\x95\x97\n"
                                "\xE2\x95\x91 \xE2\x94\x82\n"
                                "\xE2\x95\x9A\xE2\x95\x90\xE2\x95\x9D\n";

    setup("x\n");

    Clipboard = strdup(Table);

    View.frame.clipboard = TIC_CLIPBOARD_PASTE;
    frame();
    View.frame.clipboard = TIC_CLIPBOARD_NONE;

    char expected[128];
    snprintf(expected, sizeof expected, "%s%s", Table, "x\n");
    assert(strcmp(Tic->cart.code.data, expected) == 0);
    assert(Code_.text.cursor.position == Tic->cart.code.data + strlen(Table));

    // The caret steps whole characters: one cell per code point.
    Code_.text.cursor.position = Tic->cart.code.data;
    updateColumn(&Code_.text);
    keyFrame(tic_key_right);

    assert(Code_.text.cursor.position == Tic->cart.code.data + 3);
    assert(Code_.text.cursor.column == 1);

    idleFrames(1);
    keyFrame(tic_key_right);

    assert(Code_.text.cursor.position == Tic->cart.code.data + 6);
    assert(Code_.text.cursor.column == 2);

    // Selecting all and copying hands the same UTF-8 outside.
    Code_.text.cursor.selection = Tic->cart.code.data;
    Code_.text.cursor.position = Tic->cart.code.data + strlen(expected);

    View.frame.clipboard = TIC_CLIPBOARD_COPY;
    frame();
    View.frame.clipboard = TIC_CLIPBOARD_NONE;

    assert(Clipboard && strcmp(Clipboard, expected) == 0);

    // A paste cut at the cap keeps whole characters: a three-byte one with
    // one byte of room leaves the text alone rather than half a sequence.
    Code_.text.cursor.selection = NULL;
    memset(Tic->cart.code.data, 'a', MAX_CODE - 1);
    Tic->cart.code.data[MAX_CODE - 1] = '\0';
    Code_.text.cursor.position = Tic->cart.code.data + MAX_CODE - 1;

    free(Clipboard);
    Clipboard = strdup("\xE2\x94\x82"
                       "z");

    View.frame.clipboard = TIC_CLIPBOARD_PASTE;
    frame();
    View.frame.clipboard = TIC_CLIPBOARD_NONE;

    assert(strlen(Tic->cart.code.data) == (size_t)MAX_CODE - 1);
    assert(Tic->cart.code.data[MAX_CODE - 1] == '\0');

    puts("utf8 clipboard ok");
}

static void testFind(void)
{
    setup("abc\nbcd\n");

    codeFind(&Code_);
    assert(Code_.mode == TEXT_FIND_MODE);

    typeFrame('b');
    assert(strcmp(Code_.popup.text, "b") == 0);
    assert(Code_.text.cursor.position == Tic->cart.code.data + 1);

    idleFrames(STUDIO_ANIM_TIME + 2);
    keyFrame(tic_key_return);
    assert(Code_.mode == TEXT_EDIT_MODE);

    // A selected character seeds the find text whole, and Backspace removes
    // the whole character, not one byte of it.
    setup("\xE2\x94\x82"
          "ab\n");
    Code_.text.cursor.selection = Tic->cart.code.data;
    Code_.text.cursor.position = Tic->cart.code.data + 3;

    codeFind(&Code_);
    idleFrames(STUDIO_ANIM_TIME + 2);

    assert(strcmp(Code_.popup.text, "\xE2\x94\x82") == 0);

    keyFrame(tic_key_backspace);
    assert(Code_.popup.text[0] == '\0');

    keyFrame(tic_key_return);

    puts("find ok");
}

static void testGoto(void)
{
    setup("aa\nbb\ncc\n");

    codeGoto(&Code_);
    assert(Code_.mode == TEXT_GOTO_MODE);

    typeFrame('2');
    idleFrames(STUDIO_ANIM_TIME + 2);
    keyFrame(tic_key_return);

    assert(Code_.mode == TEXT_EDIT_MODE);
    assert(Code_.text.cursor.position == Tic->cart.code.data + 3);

    puts("goto ok");
}

static void testBookmarks(void)
{
    // Ctrl+F1 inserts the marker above the line and removes it again.
    setup("aa\nbb\n");
    Code_.text.cursor.position = Tic->cart.code.data + 3;

    modFrame(tic_key_ctrl, tic_key_f1);

    assert(strcmp(Tic->cart.code.data, "aa\n-- @@@ bookmark\nbb\n") == 0);
    assert(Code_.text.cursor.position == Tic->cart.code.data + 18);
    assert(Code_.text.cursor.selection == NULL);

    idleFrames(1);

    modFrame(tic_key_ctrl, tic_key_f1);
    assert(strcmp(Tic->cart.code.data, "aa\nbb\n") == 0);

    // One undo takes the removal back.
    modFrame(tic_key_ctrl, tic_key_z);
    assert(strcmp(Tic->cart.code.data, "aa\n-- @@@ bookmark\nbb\n") == 0);

    // The list item is the note alone.
    setup("aa\n-- @@@ physics\nbb\n");
    codeBookmarks(&Code_);

    assert(Code_.sidebar.size == 1);
    assert(Code_.sidebar.items[0].pos == Tic->cart.code.data + 10);
    assert(Code_.sidebar.items[0].size == 7);

    // F1 and Shift+F1 move between the notes.
    setup("-- @@@ one\nx\n-- @@@ two\n");
    Code_.text.cursor.position = Tic->cart.code.data + 20;

    modFrame(tic_key_shift, tic_key_f1);
    assert(Code_.text.cursor.position == Tic->cart.code.data + 7);

    idleFrames(1);

    keyFrame(tic_key_f1);
    assert(Code_.text.cursor.position == Tic->cart.code.data + 20);

    // Ctrl+Shift+F1 no longer clears anything.
    setup("aa\n-- @@@ note\nbb\n");

    press(Tic, tic_key_f1);
    alsoDown(Tic, tic_key_ctrl);
    alsoDown(Tic, tic_key_shift);
    frame();

    assert(strcmp(Tic->cart.code.data, "aa\n-- @@@ note\nbb\n") == 0);

    // The marker uses the language's own comment.
    setup("aa\n");
    View.options.script = &SlashScript;
    frame();
    Code_.text.cursor.position = Tic->cart.code.data;

    modFrame(tic_key_ctrl, tic_key_f1);
    assert(strcmp(Tic->cart.code.data, "// @@@ bookmark\naa\n") == 0);

    // vi's m toggles the same marker.
    setup("aa\nbb\n");
    View.options.vi = true;
    frame();
    Code_.text.cursor.position = Tic->cart.code.data + 3;

    keyFrame(tic_key_m);
    assert(strcmp(Tic->cart.code.data, "aa\n-- @@@ bookmark\nbb\n") == 0);

    puts("bookmarks ok");
}

static void testGutterMouse(void)
{
    setup("aa\nbb\n");

    View.options.lineNumbers = true;
    frame();

    Tic->ram->input.mouse.relative = false;
    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + 2;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP;

    Mouse[tic_mouse_left] = (MouseState){
        .down = true, .click = true, .start = {2, 0}, .end = {2, 0}};

    frame();

    assert(strcmp(Calls.tooltip, "BOOKMARK LINE [ctrl+f1]") == 0);
    assert(strcmp(Tic->cart.code.data, "-- @@@ bookmark\naa\nbb\n") == 0);

    // The second click on the marker line removes it.
    Mouse[tic_mouse_left] = (MouseState){0};
    frame();

    Mouse[tic_mouse_left] = (MouseState){
        .down = true, .click = true, .start = {2, 0}, .end = {2, 0}};
    frame();

    assert(strcmp(Tic->cart.code.data, "aa\nbb\n") == 0);

    Mouse[tic_mouse_left] = (MouseState){0};

    // The bar owns the pointer: the hover draws nothing and asks no tooltip.
    memset(Calls.tooltip, 0, sizeof Calls.tooltip);
    View.frame.pointerOwned = true;
    frame();
    assert(Calls.tooltip[0] == '\0');
    View.frame.pointerOwned = false;

    puts("gutter mouse ok");
}

static void clickFrame(s32 x, s32 y)
{
    Mouse[tic_mouse_left] = (MouseState){
        .down = true, .click = true, .start = {x, y}, .end = {x, y}};

    frame();
    memset(Mouse, 0, sizeof Mouse);
}

static void testPopupDismiss(void)
{
    setup("aa\nbb\n");

    // The hide slide and the show slide that follows it both finish.
    const s32 settle = STUDIO_ANIM_TIME * 2 + 2;

    // FIND and GOTO: the top bar is the panel.
    codeFind(&Code_);
    idleFrames(STUDIO_ANIM_TIME + 2);

    clickFrame(100, 2);
    assert(Code_.mode == TEXT_FIND_MODE);

    clickFrame(100, 100);
    idleFrames(settle);
    assert(Code_.mode == TEXT_EDIT_MODE);

    codeGoto(&Code_);
    idleFrames(STUDIO_ANIM_TIME + 2);

    clickFrame(100, 2);
    assert(Code_.mode == TEXT_GOTO_MODE);

    clickFrame(100, 100);
    idleFrames(settle);
    assert(Code_.mode == TEXT_EDIT_MODE);

    // BOOKMARKS: the right panel.
    codeBookmarks(&Code_);
    idleFrames(STUDIO_ANIM_TIME + 2);

    clickFrame(TIC80_WIDTH - 20, 100);
    assert(Code_.mode == TEXT_BOOKMARK_MODE);

    clickFrame(100, 100);
    idleFrames(settle);
    assert(Code_.mode == TEXT_EDIT_MODE);

    // OUTLINE: the FUNC bar and the right panel are both the popup.
    codeOutline(&Code_);
    idleFrames(STUDIO_ANIM_TIME + 2);

    clickFrame(100, 2);
    assert(Code_.mode == TEXT_OUTLINE_MODE);

    clickFrame(TIC80_WIDTH - 20, 100);
    assert(Code_.mode == TEXT_OUTLINE_MODE);

    clickFrame(100, 100);
    idleFrames(settle);
    assert(Code_.mode == TEXT_EDIT_MODE);

    puts("popup dismiss ok");
}

static void testAsks(void)
{
    setup("aa");

    View.options.vi = true;
    frame();

    modFrame(tic_key_alt, tic_key_f);
    assert(Calls.toggles == 1 && Calls.toggle == CODE_VIEW_FONT);

    modFrame(tic_key_shift, tic_key_r);
    assert(Calls.runs == 1);

    modFrame(tic_key_shift, tic_key_w);
    assert(Calls.saves == 1);

    puts("asks ok");
}

static void testSyntax(void)
{
    setup("-- note\nx = 1\n");

    // The first real view colours the text, before any edit.
    assert(getState(&Code_.text, Tic->cart.code.data + 1)->syntax == SyntaxType_COMMENT);
    assert(getState(&Code_.text, Tic->cart.code.data + 8)->syntax == SyntaxType_FG);

    puts("syntax ok");
}

static void testJustSwitched(void)
{
    setup("aa");

    code_just_switched(&Code_);

    typeFrame('X');

    assert(strcmp(Tic->cart.code.data, "aa") == 0);
    assert(!Code_.justSwitched);

    puts("just switched ok");
}

static u8 pixelAt(s32 x, s32 y)
{
    return tic_tool_peek4(Tic->ram->vram.screen.data, y * TIC80_WIDTH + x);
}

static void setMinimapTheme(void)
{
    View.theme = (CodeTheme){
        .BG = tic_color_dark_grey,
        .FG = tic_color_white,
        .STRING = tic_color_yellow,
        .NUMBER = tic_color_cyan,
        .KEYWORD = tic_color_orange,
        .API = tic_color_light_green,
        .COMMENT = tic_color_grey,
        .SIGN = tic_color_light_grey,
        .select = tic_color_light_blue,
        .cursor = tic_color_red,
    };
}

// ALT+C opens the picker; it owns the keys and the pointer, inserts through
// the text model as one undo, and Escape leaves the text alone.
// The replace field backs over a whole character, in the find part and the
// replace part alike.
static void testReplaceBackspace(void)
{
    setup("x\n");
    Code_.mode = TEXT_REPLACE_MODE;

    snprintf(Code_.popup.text, sizeof Code_.popup.text, "\xE2\x94\x82");
    Code_.popup.offset = NULL;

    keyFrame(tic_key_backspace);
    assert(strcmp(Code_.popup.text, "") == 0);

    idleFrames(1);

    snprintf(Code_.popup.text, sizeof Code_.popup.text, "a WITH:\xE2\x94\x82");
    Code_.popup.offset = Code_.popup.text + 1; // the suffix starts after "a"

    keyFrame(tic_key_backspace);
    assert(strcmp(Code_.popup.text, "a WITH:") == 0);

    // An empty replacement: the suffix is not text to back over.
    idleFrames(1);
    keyFrame(tic_key_backspace);
    assert(strcmp(Code_.popup.text, "a WITH:") == 0);

    // A find field too long for the suffix stays in find mode instead of
    // writing past the field.
    memset(Code_.popup.text, 'a', sizeof Code_.popup.text - 2);
    Code_.popup.text[sizeof Code_.popup.text - 2] = '\0';
    Code_.popup.offset = NULL;

    keyFrame(tic_key_return);
    assert(Code_.popup.offset == NULL);

    Code_.mode = TEXT_EDIT_MODE;

    puts("replace backspace ok");
}

static void testPicker(void)
{
    setup("x\n");
    setMinimapTheme();
    View.options.altFont = false;
    frame();

    Code_.text.cursor.position = Tic->cart.code.data;

    modFrame(tic_key_alt, tic_key_c);
    assert(Code_.picker.view.open);
    assert(Code_.picker.slide == 0);
    assert(picker_active(&Code_.picker));

    // The sheet slides in from the right in the animation's frames and ends
    // against the screen's right edge, under the top bar.
    idleFrames(1);
    tic_rect sheet;
    picker_sheet_rect(&Code_.picker, &sheet);
    assert(sheet.x == TIC80_WIDTH - PICKER_SHEET_SIZE / STUDIO_ANIM_TIME);

    idleFrames(STUDIO_ANIM_TIME - 1);
    picker_sheet_rect(&Code_.picker, &sheet);
    assert(sheet.x == TIC80_WIDTH - PICKER_SHEET_SIZE);
    assert(sheet.x + sheet.w == TIC80_WIDTH);
    assert(sheet.y == STUDIO_BAR_HEIGHT + 1);
    assert(sheet.y + sheet.h <= TIC80_HEIGHT);

    // The raw page is the theme ink on black with a white 1px frame; the
    // 256th cell is the width/height pair.
    {
        const u8* font = (const u8*)&Tic->ram->font;
        const u8 bits = font[65 * BITS_IN_BYTE];
        const s32 cellX = sheet.x + (65 % PICKER_COLS) * PICKER_CELL_SIZE;
        const s32 cellY = sheet.y + (65 / PICKER_COLS) * PICKER_CELL_SIZE;

        for(s32 bit = 0; bit < PICKER_CELL_SIZE; bit++)
            assert(pixelAt(cellX + bit, cellY) ==
                   ((bits & (1 << bit)) ? tic_color_white : tic_color_black));

        assert(pixelAt(sheet.x + PICKER_SHEET_SIZE - 1, sheet.y - 1) == tic_color_white);
        assert(pixelAt(sheet.x - 1, sheet.y + PICKER_SHEET_SIZE - 1) == tic_color_white);

        const u8 params = font[(PICKER_CELLS - 1) * BITS_IN_BYTE];
        const s32 px = sheet.x + ((PICKER_CELLS - 1) % PICKER_COLS) * PICKER_CELL_SIZE;
        const s32 py = sheet.y + ((PICKER_CELLS - 1) / PICKER_COLS) * PICKER_CELL_SIZE;

        for(s32 bit = 0; bit < PICKER_CELL_SIZE - 1; bit++)
            assert(pixelAt(px + bit, py) ==
                   ((params & (1 << bit)) ? tic_color_white : tic_color_black));

        assert(pixelAt(px + PICKER_CELL_SIZE - 1, py) == tic_color_white);
    }

    // The selection is a filled square, the cell's glyph over it.
    {
        tic_rect cell;
        picker_cell_rect(&Code_.picker, 0, &cell);
        assert(pixelAt(cell.x, cell.y) == tic_color_light_blue); // the square, not the frame
        assert(pixelAt(cell.x + 4, cell.y + 2) == tic_color_white);
        assert(pixelAt(cell.x + 4, cell.y + 4) == tic_color_light_blue);
    }

    // The hand cursor over the sheet, the normal one outside it.
    Tic->ram->input.mouse.relative = false;
    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + sheet.x + 4;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + sheet.y + 4;
    idleFrames(1);
    assert(Tic->ram->vram.vars.cursor.sprite == tic_cursor_hand);
    assert(Code_.picker.index == 0);

    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + TIC80_WIDTH / 4;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + TIC80_HEIGHT / 2;
    idleFrames(1);
    assert(Tic->ram->vram.vars.cursor.sprite == tic_cursor_arrow);

    // Typing and the editor's own keys do nothing behind the map.
    typeFrame('Z');
    assert(strcmp(Tic->cart.code.data, "x\n") == 0);

    // The face switches with Tab.
    assert(!Code_.picker.view.face);
    keyFrame(tic_key_tab);
    assert(Code_.picker.view.face);

    // The keyboard selection; Enter inserts the cell's character alone and
    // keeps the map open for the next one.
    idleFrames(1);
    keyFrame(tic_key_right);
    assert(Code_.picker.index == 1);

    {
        tic_rect cell;
        picker_cell_rect(&Code_.picker, 1, &cell);
        assert(pixelAt(cell.x + 4, cell.y) == tic_color_light_blue);
    }

    keyFrame(tic_key_return);
    assert(Code_.picker.view.open && !Code_.picker.view.closing);

    const char one[] = {(char)0xE2, (char)0x94, (char)0x82, 'x', '\n', '\0'};
    assert(strcmp(Tic->cart.code.data, one) == 0);
    assert(Code_.text.cursor.position == Tic->cart.code.data + 3);

    // A second one in a row.
    idleFrames(1);
    keyFrame(tic_key_right);
    assert(Code_.picker.index == 2);
    keyFrame(tic_key_return);
    assert(Code_.picker.view.open);

    const char two[] = {(char)0xE2, (char)0x94, (char)0x82, (char)0xE2, (char)0x94, (char)0x8C,
                        'x', '\n', '\0'};
    assert(strcmp(Tic->cart.code.data, two) == 0);
    assert(Code_.text.cursor.position == Tic->cart.code.data + 6);

    // The width/height cell inserts nothing and stays open.
    idleFrames(1);
    Code_.picker.index = PICKER_CELLS - 1;
    keyFrame(tic_key_return);
    assert(Code_.picker.view.open);
    assert(strcmp(Tic->cart.code.data, two) == 0);

    // A click on a cell inserts too and keeps the map open.
    idleFrames(1);
    tic_rect cell;
    picker_cell_rect(&Code_.picker, 4, &cell);
    Tic->ram->input.mouse.relative = false;
    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + cell.x + 2;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + cell.y + 2;
    clickFrame(cell.x + 2, cell.y + 2);

    assert(Code_.picker.view.open);
    const char three[] = {(char)0xE2, (char)0x94, (char)0x82, (char)0xE2, (char)0x94, (char)0x8C,
                          (char)0xE2, (char)0x94, (char)0x94, 'x', '\n', '\0'};
    assert(strcmp(Tic->cart.code.data, three) == 0);
    assert(Code_.text.cursor.position == Tic->cart.code.data + 9);

    // A click outside closes with the slide; the closing takes no keys and
    // the editor state is untouched.
    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + TIC80_HEIGHT - 1;
    clickFrame(0, TIC80_HEIGHT - 1);

    assert(!Code_.picker.view.open && Code_.picker.view.closing);
    assert(picker_active(&Code_.picker));

    const s32 indexBefore = Code_.picker.index;
    keyFrame(tic_key_right);
    assert(Code_.picker.index == indexBefore);
    assert(strcmp(Tic->cart.code.data, three) == 0);
    assert(picker_active(&Code_.picker));

    idleFrames(STUDIO_ANIM_TIME);
    assert(!picker_active(&Code_.picker));

    // One undo per insertion.
    modFrame(tic_key_ctrl, tic_key_z);
    assert(strcmp(Tic->cart.code.data, two) == 0);

    idleFrames(1);
    modFrame(tic_key_ctrl, tic_key_z);
    assert(strcmp(Tic->cart.code.data, one) == 0);

    idleFrames(1);
    modFrame(tic_key_ctrl, tic_key_z);
    assert(strcmp(Tic->cart.code.data, "x\n") == 0);

    // Backspace takes the character just inserted back behind the open map.
    idleFrames(1);
    modFrame(tic_key_alt, tic_key_c);
    assert(Code_.picker.view.open);
    idleFrames(STUDIO_ANIM_TIME);
    Code_.picker.index = 1;
    keyFrame(tic_key_return);
    assert(strcmp(Tic->cart.code.data, one) == 0);
    keyFrame(tic_key_backspace);
    assert(strcmp(Tic->cart.code.data, "x\n") == 0);
    assert(Code_.picker.view.open);
    assert(Code_.text.cursor.position == Tic->cart.code.data);
    keyFrame(tic_key_escape);
    assert(!Code_.picker.view.open && Code_.picker.view.closing);
    idleFrames(STUDIO_ANIM_TIME);
    assert(!picker_active(&Code_.picker));

    // Escape closes without changing the text.
    modFrame(tic_key_alt, tic_key_c);
    assert(Code_.picker.view.open);
    idleFrames(STUDIO_ANIM_TIME);
    keyFrame(tic_key_escape);
    assert(!Code_.picker.view.open && Code_.picker.view.closing);
    assert(strcmp(Tic->cart.code.data, "x\n") == 0);

    idleFrames(STUDIO_ANIM_TIME);
    assert(!picker_active(&Code_.picker));

    // The width/height cell at the keyboard inserts nothing.
    modFrame(tic_key_alt, tic_key_c);
    idleFrames(STUDIO_ANIM_TIME);
    Code_.picker.index = PICKER_CELLS - 1;
    keyFrame(tic_key_return);
    assert(Code_.picker.view.open);
    assert(strcmp(Tic->cart.code.data, "x\n") == 0);

    keyFrame(tic_key_escape);
    assert(!Code_.picker.view.open && Code_.picker.view.closing);

    idleFrames(STUDIO_ANIM_TIME);
    assert(!picker_active(&Code_.picker));

    // The map opens on the face the editor draws with: tinyfont opens tiny.
    View.options.altFont = true;
    idleFrames(1);
    modFrame(tic_key_alt, tic_key_c);
    assert(Code_.picker.view.open && Code_.picker.view.face);

    keyFrame(tic_key_escape);
    idleFrames(STUDIO_ANIM_TIME);
    assert(!picker_active(&Code_.picker));
    View.options.altFont = false;

    // A popup mode replaces the map instead of leaving it active behind.
    modFrame(tic_key_alt, tic_key_c);
    assert(Code_.picker.view.open);

    codeFind(&Code_);

    assert(Code_.mode == TEXT_FIND_MODE);
    assert(!picker_active(&Code_.picker));

    // The click that closes the map is the picker's: it must not reach the
    // gutter under it and toggle a bookmark.
    setup("x\n");
    View.options.lineNumbers = true;
    frame();

    Tic->ram->input.mouse.relative = false;
    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + 2;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP;

    modFrame(tic_key_alt, tic_key_c);
    assert(Code_.picker.view.open);

    Mouse[tic_mouse_left] = (MouseState){.down = true, .click = true, .start = {2, 0}, .end = {2, 0}};
    frame();
    memset(Mouse, 0, sizeof Mouse);

    assert(!Code_.picker.view.open);
    assert(text_bookmark_note(&Code_.text, Code_.text.src, NULL) == NULL);
    assert(strcmp(Tic->cart.code.data, "x\n") == 0);

    puts("picker ok");
}

// A layout that types with Alt keeps the character: ALT+C is text, not the map.
static void testPickerAltText(void)
{
    setup("x\n");

    press(Tic, tic_key_c);
    alsoDown(Tic, tic_key_alt);
    systemText = 'c';
    systemTextOwned = true;
    frame();

    assert(!Code_.picker.view.open);
    assert(strcmp(Tic->cart.code.data, "cx\n") == 0);

    puts("picker alt text ok");
}

static u8 Screen[TIC80_WIDTH * TIC80_HEIGHT];

static void captureScreen(void)
{
    for(s32 y = 0; y < TIC80_HEIGHT; y++)
        for(s32 x = 0; x < TIC80_WIDTH; x++)
            Screen[y * TIC80_WIDTH + x] = pixelAt(x, y);
}

static void captureCell(u8* cell, s32 x0, s32 width)
{
    for(s32 y = 0; y < TIC_FONT_HEIGHT; y++)
        for(s32 x = 0; x < width; x++)
            cell[y * TIC_FONT_WIDTH + x] = pixelAt(x0 + x, y);
}

static void assertCell(const u8* cell, s32 x0, s32 width, const char* what)
{
    for(s32 y = 0; y < TIC_FONT_HEIGHT; y++)
        for(s32 x = 0; x < width; x++)
            if(cell[y * TIC_FONT_WIDTH + x] != pixelAt(x0 + x, y))
            {
                printf("utf8 cell differs at %i,%i (%s): %i vs %i\n", x, y, what, cell[y * TIC_FONT_WIDTH + x], pixelAt(x0 + x, y));
                assert(0);
            }
}

// A three-byte character draws one glyph in either face, exactly as the font's
// slot byte does; the caret and the selection cover whole cells.
static void testUtf8Display(void)
{
    static const char Utf8[] = "\xE2\x94\x82"
                               "A\nx\n";
    static u8 Expected[TIC_FONT_WIDTH * TIC_FONT_HEIGHT];

    for(s32 face = 0; face < 2; face++)
    {
        const s32 width = face ? TIC_ALTFONT_WIDTH : TIC_FONT_WIDTH;

        setup(Utf8);
        setMinimapTheme();
        View.options.altFont = face;

        // The caret is past the line, so no cursor covers the cell.
        Code_.text.cursor.position = Tic->cart.code.data + strlen(Utf8);
        frame();

        captureCell(Expected, 7, width);

        tic_api_cls(Tic, tic_color_dark_grey);
        tic_api_print(Tic, "\xE2\x94\x82", 7, 0, tic_color_white, true, 1, face);
        assertCell(Expected, 7, width, face ? "alt face" : "regular face");

        // The caret after the box is the line's second cell.
        setup(Utf8);
        setMinimapTheme();
        View.options.altFont = face;
        Code_.text.cursor.position = Tic->cart.code.data + 3;
        Code_.cursor.delay = TIC80_FRAMERATE;
        frame();

        assert(pixelAt(7 + width - 1, 0) == tic_color_red);
        assert(pixelAt(7 + 2 * width, 0) != tic_color_red);

        // A selection over the character is one cell wide: only that cell and
        // its border change.
        captureScreen();

        Code_.text.cursor.selection = Tic->cart.code.data;
        frame();

        bool changed = false;

        for(s32 y = 0; y < TIC80_HEIGHT; y++)
            for(s32 x = 0; x < TIC80_WIDTH; x++)
                if(Screen[y * TIC80_WIDTH + x] != pixelAt(x, y))
                {
                    assert(x >= 7 - 1 && x <= 7 + width);
                    changed = true;
                }

        assert(changed);
    }

    // An unknown code point draws '?' in its one cell.
    setup("A"
          "\xD0\x91"
          "B\n");
    setMinimapTheme();
    Code_.text.cursor.position = Tic->cart.code.data + strlen(Tic->cart.code.data);
    frame();

    captureCell(Expected, 7 + TIC_FONT_WIDTH, TIC_FONT_WIDTH);

    tic_api_cls(Tic, tic_color_dark_grey);
    tic_api_print(Tic, "?", 7 + TIC_FONT_WIDTH, 0, tic_color_white, true, 1, false);
    assertCell(Expected, 7 + TIC_FONT_WIDTH, TIC_FONT_WIDTH, "unknown as ?");

    // Right and Backspace step the whole character, and one undo restores it.
    setup("A"
          "\xD0\x91"
          "B\n");
    setMinimapTheme();
    Code_.text.cursor.position = Tic->cart.code.data + 1;
    keyFrame(tic_key_right);

    assert(Code_.text.cursor.position == Tic->cart.code.data + 3);

    keyFrame(tic_key_backspace);
    assert(strcmp(Tic->cart.code.data, "AB\n") == 0);

    modFrame(tic_key_ctrl, tic_key_z);
    assert(strcmp(Tic->cart.code.data, "A"
                                       "\xD0\x91"
                                       "B\n") == 0);

    puts("utf8 display ok");
}

static void buildDrawSource(char* out, size_t size)
{
    size_t len = 0;
    out[0] = '\0';

    for(s32 line = 0; line < 20; line++)
    {
        if(line == 5)
            len += snprintf(out + len, size - len, "-- c\n");
        else if(line == 6)
            len += snprintf(out + len, size - len, "\n");
        else if(line == 7)
        {
            len += snprintf(out + len, size - len, "-- ");

            for(s32 i = 0; i < 97; i++)
                out[len++] = '-';

            out[len++] = '\n';
            out[len] = '\0';
        }
        else
            len += snprintf(out + len, size - len, line + 1 < 20 ? "x\n" : "x");
    }
}

static void buildMarkedSource(char* out, size_t size)
{
    size_t len = 0;
    out[0] = '\0';

    for(s32 line = 0; line < 20; line++)
    {
        if(line == 7)
        {
            // Long enough to check the caret's horizontal place.
            for(s32 i = 0; i < 40; i++)
                out[len++] = 'x';
        }
        else
        {
            const char* text = line == 3 ? "-- @@@ note" : "x";
            len += snprintf(out + len, size - len, "%s", text);
        }

        if(line + 1 < 20)
            out[len++] = '\n';

        out[len] = '\0';
    }
}

static void buildManyLines(char* out, size_t size, s32 count, bool bookmarkFirst)
{
    size_t len = 0;
    out[0] = '\0';

    for(s32 line = 0; line < count; line++)
    {
        const char* text = bookmarkFirst && line == 0 ? "-- @@@ n" : "x";
        len += snprintf(out + len, size - len, "%s\n", text);
    }
}

static void showMinimap(void)
{
    View.options.minimap = true;
    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(Code_.anim.minimap == MINIMAP_WIDTH);
}

static void testMinimapGeometry(void)
{
    assert(minimap_map_lines(129) == 64);
    assert(minimap_map_lines(122) == 61);
    assert(minimap_map_lines(1) == 0);

    // A fitting file shows from its first line.
    assert(minimap_top(20, 129, 0, 18) == 0);
    assert(minimap_top(20, 129, 10, 18) == 0);

    // A longer file scrolls the frame across the whole map.
    assert(minimap_top(201, 129, 0, 18) == 0);
    assert(minimap_top(201, 129, 100, 18) == 75);
    assert(minimap_top(201, 129, 183, 18) == 137);
    assert(minimap_top(201, 129, 200, 18) == 137);

    MinimapFrame frame = minimap_viewport(201, 129, 100, 18);
    assert(frame.y == 50 && frame.height == 36);

    frame = minimap_viewport(201, 129, 183, 18);
    assert(frame.y == 92 && frame.height == 36);

    frame = minimap_viewport(20, 129, 0, 18);
    assert(frame.y == 0 && frame.height == 36);

    assert(minimap_line_at(0, 201, 129, 100, 18) == 75);
    assert(minimap_line_at(127, 201, 129, 100, 18) == 138);

    assert(minimap_drag_scroll(0, 0, 201, 129, 18) == 0);
    assert(minimap_drag_scroll(0, 90, 201, 129, 18) == 179);
    assert(minimap_drag_scroll(0, 118, 201, 129, 18) == 183);
    assert(minimap_drag_scroll(100, 90, 201, 129, 18) == 183);
    assert(minimap_drag_scroll(20, 0, 31, 129, 18) == 20);
    assert(minimap_drag_scroll(20, 10, 31, 129, 18) == 25);
    assert(minimap_drag_scroll(20, 118, 31, 129, 18) == 30);

    puts("minimap geometry ok");
}

static void testMinimapDraw(void)
{
    char src[1024];
    buildDrawSource(src, sizeof src);

    setup(src);
    setMinimapTheme();
    showMinimap();

    const s32 x = TIC80_WIDTH - MINIMAP_WIDTH;

    // 20 lines over the 129-pixel column: two pixels each.
    assert(pixelAt(x + 1, 10) == tic_color_grey);                  // line 5, a comment
    assert(pixelAt(x + 1, 12) == tic_color_dark_grey);             // line 6, the frame's background
    assert(pixelAt(x + MINIMAP_WIDTH - 2, 14) == tic_color_grey);  // line 7, clipped
    assert(pixelAt(x + MINIMAP_WIDTH - 1, 14) == tic_color_white); // the frame's right border

    // Outside the frame the column is black; its right edge is dark grey.
    assert(pixelAt(x, 100) == tic_color_black);
    assert(pixelAt(x + MINIMAP_WIDTH - 1, 100) == tic_color_dark_grey);

    // The long text line at screen row 49-55 does not paint into the column.
    assert(pixelAt(x, 50) == tic_color_black);
    assert(pixelAt(x + 4, 50) == tic_color_black);

    // The 18 visible lines are framed by white, full width.
    assert(pixelAt(x, 0) == tic_color_white);
    assert(pixelAt(x + MINIMAP_WIDTH - 1, 0) == tic_color_white);
    assert(pixelAt(x, 35) == tic_color_white);
    assert(pixelAt(x + MINIMAP_WIDTH - 1, 36) == tic_color_dark_grey);

    View.options.minimap = false;
    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(Code_.anim.minimap == 0);
    assert(pixelAt(x, 100) == tic_color_dark_grey);

    puts("minimap draw ok");
}

static void testMinimapMarks(void)
{
    char src[1024];
    buildMarkedSource(src, sizeof src);

    setup(src);
    setMinimapTheme();
    showMinimap();

    const s32 x = TIC80_WIDTH - MINIMAP_WIDTH;

    // The caret is solid right after an edit; keep it so while it is checked.
    Code_.cursor.delay = TIC80_FRAMERATE;

    Code_.text.cursor.position = getPosByLine(Tic->cart.code.data, 7);
    frame();

    // The bookmark line is one full-width yellow row.
    assert(pixelAt(x, 6) == tic_color_yellow);
    assert(pixelAt(x + 15, 6) == tic_color_yellow);
    assert(pixelAt(x + MINIMAP_WIDTH - 1, 6) == tic_color_yellow);
    assert(pixelAt(x + 1, 5) == tic_color_dark_grey);
    assert(pixelAt(x + 1, 7) == tic_color_dark_grey);

    assert(pixelAt(x + 1, 14) == tic_color_red);

    Code_.text.cursor.position = getPosByLine(Tic->cart.code.data, 9);
    frame();

    assert(pixelAt(x + 1, 18) == tic_color_red);
    assert(pixelAt(x + 1, 14) == tic_color_white);

    // The caret's tick follows its column, not just its line.
    Code_.text.cursor.position = getPosByLine(Tic->cart.code.data, 7) + 20;
    frame();

    assert(pixelAt(x + 11, 14) == tic_color_red);
    assert(pixelAt(x + 1, 14) == tic_color_white);

    // A text selection shows as a select-coloured segment on its line.
    Code_.text.cursor.position = getPosByLine(Tic->cart.code.data, 7) + 25;
    Code_.text.cursor.selection = getPosByLine(Tic->cart.code.data, 7) + 5;
    frame();

    assert(pixelAt(x + 2, 14) == tic_color_light_blue);
    assert(pixelAt(x + 12, 14) == tic_color_light_blue);
    assert(pixelAt(x + 1, 14) != tic_color_light_blue);

    // The caret on the map blinks with the editor's.
    Code_.text.cursor.selection = NULL;
    Code_.text.cursor.position = getPosByLine(Tic->cart.code.data, 7);
    Code_.cursor.delay = 0;
    Code_.tickCounter = 0;
    frame();

    assert(pixelAt(x + 1, 14) == tic_color_red);

    Code_.tickCounter = TIC80_FRAMERATE / 2;
    frame();

    assert(pixelAt(x + 1, 14) != tic_color_red);

    Code_.cursor.delay = TIC80_FRAMERATE;

    // The map follows the viewport when the file does not fit.
    char many[2048];
    buildManyLines(many, sizeof many, 200, true);

    setup(many);
    setMinimapTheme();
    showMinimap();

    Code_.scroll.y = 100;
    Code_.text.cursor.position = getPosByLine(Tic->cart.code.data, 100);
    frame();

    const s32 height = TIC80_HEIGHT - STUDIO_TEXT_HEIGHT;
    const s32 visible = height / STUDIO_TEXT_HEIGHT;
    const s32 lines = getLinesCount(&Code_.text) + 1;
    const s32 top = minimap_top(lines, height, Code_.scroll.y, visible);
    const s32 row = (100 - top) * MINIMAP_LINE_HEIGHT;

    assert(top == 75);
    assert(row == 50);

    // The bookmark at line 0 is out of the window.
    assert(pixelAt(x + 1, 0) != tic_color_yellow);

    // The caret's tick is at its row in the window.
    assert(pixelAt(x + 1, row) == tic_color_red);

    puts("minimap marks ok");
}

static void testMinimapSlide(void)
{
    setup("a\n");
    setMinimapTheme();

    assert(Code_.anim.minimap == 0);
    assert(!Code_.showMinimap);

    View.options.minimap = true;
    frame();

    assert(Code_.showMinimap);
    assert(Code_.anim.minimap == 0);

    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.minimap == MINIMAP_WIDTH);

    View.options.minimap = false;
    frame();

    assert(!Code_.showMinimap);
    assert(Code_.anim.minimap == MINIMAP_WIDTH);

    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.minimap == 0);

    // A reversal starts from the current width.
    View.options.minimap = true;
    frame();
    idleFrames(3);

    s32 width = Code_.anim.minimap;
    assert(width > 0 && width < MINIMAP_WIDTH);

    View.options.minimap = false;
    frame();
    assert(Code_.anim.minimap == width);

    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.minimap == 0);

    // The saved state opens without a slide.
    View.options.minimap = true;
    initCode(&Code_, &Deps);
    code_set_view(&Code_, &View);
    code_tick(&Code_);

    assert(Code_.showMinimap);
    assert(Code_.anim.minimap == MINIMAP_WIDTH);

    puts("minimap slide ok");
}

static void testMinimapMouse(void)
{
    char src[2048];
    buildManyLines(src, sizeof src, 200, false);

    setup(src);
    setMinimapTheme();
    showMinimap();

    const s32 x = TIC80_WIDTH - MINIMAP_WIDTH;
    const s32 height = TIC80_HEIGHT - STUDIO_TEXT_HEIGHT;
    const s32 visible = height / STUDIO_TEXT_HEIGHT;
    const s32 lines = getLinesCount(&Code_.text) + 1;
    const s32 clickY = 60;
    const s32 pressLine = minimap_line_at(clickY, lines, height, Code_.scroll.y, visible);

    assert(pressLine == 30);

    Tic->ram->input.mouse.relative = false;
    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + x + 4;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + clickY;

    Mouse[tic_mouse_left] = (MouseState){
        .down = true, .click = true, .start = {x + 4, clickY}, .end = {x + 4, clickY}};

    char* caret = Code_.text.cursor.position;
    frame();

    assert(Code_.scroll.y == pressLine - visible / 2);
    assert(Code_.text.cursor.position == caret);

    const s32 dragY = 80;
    const s32 dragLine = minimap_line_at(dragY, lines, height, Code_.scroll.y, visible);

    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + dragY;
    frame();

    assert(Code_.scroll.y == dragLine - visible / 2);

    Mouse[tic_mouse_left] = (MouseState){0};
    frame();

    // A press inside the frame drags it as the map's scrollbar: the scroll is
    // even over the whole file, and the screen's end is the file's end.
    Code_.scroll.y = 0;

    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + 10;
    Mouse[tic_mouse_left] = (MouseState){
        .down = true, .click = true, .start = {x + 4, 10}, .end = {x + 4, 10}};
    frame();

    assert(Code_.scroll.y == 0);

    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + 100;
    frame();

    assert(Code_.scroll.y == 179);

    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + height - 1;
    frame();

    assert(Code_.scroll.y == lines - visible);
    assert(minimap_top(lines, height, Code_.scroll.y, visible) == lines - minimap_map_lines(height));
    assert(minimap_viewport(lines, height, Code_.scroll.y, visible).y == 92);

    Mouse[tic_mouse_left] = (MouseState){0};
    frame();

    // The wheel still scrolls over the column.
    Code_.scroll.y = 50;
    Tic->ram->input.mouse.scrolly = -1;
    frame();
    Tic->ram->input.mouse.scrolly = 0;

    assert(Code_.scroll.y == 53);

    // Hidden, the column gives the press back to the text. The pointer leaves
    // the column first: hovering its strip is a peek.
    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + 100;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + 14;

    View.options.minimap = false;
    frame();
    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.minimap == 0);

    Mouse[tic_mouse_left] = (MouseState){
        .down = true, .click = true, .start = {100, 14}, .end = {100, 14}};

    caret = Code_.text.cursor.position;
    frame();

    assert(Code_.text.cursor.position != caret);

    Mouse[tic_mouse_left] = (MouseState){0};

    // Hiding the column does not snap the view back to the caret.
    View.options.minimap = true;
    frame();
    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.minimap == MINIMAP_WIDTH);

    Code_.text.cursor.position = getPosByLine(Tic->cart.code.data, 150);
    Code_.scroll.y = 10;

    View.options.minimap = false;
    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(Code_.anim.minimap == 0);
    assert(Code_.scroll.y == 10);

    puts("minimap mouse ok");
}

static void testMinimapFitDrag(void)
{
    char src[512];
    buildManyLines(src, sizeof src, 30, false);

    setup(src);
    setMinimapTheme();
    showMinimap();

    const s32 x = TIC80_WIDTH - MINIMAP_WIDTH;
    const s32 height = TIC80_HEIGHT - STUDIO_TEXT_HEIGHT;
    const s32 visible = height / STUDIO_TEXT_HEIGHT;
    const s32 lines = getLinesCount(&Code_.text) + 1;

    // Scrolled past the last full page; the frame is drawn lower.
    Code_.scroll.y = 20;
    frame();

    assert(lines == 31);
    assert(minimap_viewport(lines, height, 20, visible).y == 40);

    // Grabbing the frame does not jump: the press keeps the scroll.
    Tic->ram->input.mouse.relative = false;
    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + x + 4;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + 50;
    Mouse[tic_mouse_left] = (MouseState){
        .down = true, .click = true, .start = {x + 4, 50}, .end = {x + 4, 50}};
    frame();

    assert(Code_.scroll.y == 20);

    // The drag is line by line and stops at the editor's end.
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + 60;
    frame();

    assert(Code_.scroll.y == 25);

    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + height - 1;
    frame();

    assert(Code_.scroll.y == lines - 1);

    Mouse[tic_mouse_left] = (MouseState){0};
    frame();

    puts("minimap fit drag ok");
}

static void testViewSlide(void)
{
    char src[512];
    buildManyLines(src, sizeof src, 100, false);

    setup(src);
    setMinimapTheme();

    // A neutral pointer: hovering an edge would peek that view out.
    Tic->ram->input.mouse.relative = false;
    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + TIC80_WIDTH / 2;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + 60;

    frame();

    // The saved state opens without a slide.
    assert(Code_.showGutter);
    assert(Code_.showStatusbar);
    assert(Code_.anim.gutter > 0);
    assert(Code_.anim.statusbar == STUDIO_TEXT_HEIGHT);

    const s32 gutter = Code_.anim.gutter;
    const s32 barY = TIC80_HEIGHT - STUDIO_TEXT_HEIGHT;

    // The bar covers the bottom row; the code behind it is the background.
    assert(pixelAt(TIC80_WIDTH / 2, barY) == tic_color_white);

    View.options.statusbar = false;
    frame();

    assert(!Code_.showStatusbar);
    assert(Code_.anim.statusbar == STUDIO_TEXT_HEIGHT);

    idleFrames(STUDIO_ANIM_TIME - 1);
    assert(Code_.anim.statusbar > 0 && Code_.anim.statusbar < STUDIO_TEXT_HEIGHT);

    idleFrames(1);
    assert(Code_.anim.statusbar == 0);
    assert(pixelAt(TIC80_WIDTH / 2, barY) == tic_color_dark_grey);

    // ... and it slides back up.
    View.options.statusbar = true;
    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(Code_.anim.statusbar == STUDIO_TEXT_HEIGHT);
    assert(pixelAt(TIC80_WIDTH / 2, barY) == tic_color_white);

    // The sidebar slides left and frees its column.
    View.options.sidebar = false;
    frame();

    assert(!Code_.showGutter);
    assert(Code_.anim.gutter == gutter);

    idleFrames(STUDIO_ANIM_TIME - 1);
    assert(Code_.anim.gutter > 0 && Code_.anim.gutter < gutter);

    idleFrames(1);
    assert(Code_.anim.gutter == 0);

    // A reversal starts from the current width.
    View.options.sidebar = true;
    frame();
    idleFrames(5);

    s32 width = Code_.anim.gutter;
    assert(width > 0 && width < gutter);

    View.options.sidebar = false;
    frame();
    assert(Code_.anim.gutter == width);

    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.gutter == 0);

    // LINES widens the strip for another digit, and the slide carries it.
    View.options.sidebar = true;
    View.options.lineNumbers = true;
    frame();

    assert(Code_.showGutter);
    assert(Code_.lineNumbers);
    assert(Code_.anim.gutter == 0);

    idleFrames(STUDIO_ANIM_TIME);
    const s32 wideGutter = 1 + 3 * TIC_ALTFONT_WIDTH;
    assert(Code_.anim.gutter == wideGutter);

    View.options.lineNumbers = false;
    frame();
    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.gutter == gutter);

    // A hidden view peeks out while the pointer is over its strip.
    View.options.sidebar = false;
    View.options.statusbar = false;
    View.options.minimap = false;
    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(Code_.anim.gutter == 0);
    assert(Code_.anim.statusbar == 0);
    assert(Code_.anim.minimap == 0);

    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + 2;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + 20;
    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(!Code_.showGutter);
    assert(Code_.anim.gutter == gutter);
    assert(Code_.anim.statusbar == 0);
    assert(Code_.anim.minimap == 0);

    // LINES keeps its numbers in the peek whether the sidebar is pinned or not.
    View.options.lineNumbers = true;
    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(!Code_.showGutter);
    assert(Code_.anim.gutter == wideGutter);

    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + TIC80_WIDTH / 2;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + TIC80_HEIGHT - 1;
    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(!Code_.showStatusbar);
    assert(Code_.anim.gutter == 0);
    assert(Code_.anim.statusbar == STUDIO_TEXT_HEIGHT);
    assert(Code_.anim.minimap == 0);

    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + TIC80_WIDTH - 1;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + 20;
    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(!Code_.showMinimap);
    assert(Code_.anim.gutter == 0);
    assert(Code_.anim.statusbar == 0);
    assert(Code_.anim.minimap == MINIMAP_WIDTH);

    // Leaving the strip slides it away again.
    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + TIC80_WIDTH / 2;
    frame();
    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.minimap == 0);

    // A pointer that left the screen — the host's 255 sentinel — peeks nothing.
    Tic->ram->input.mouse.x = (u8)-1;
    Tic->ram->input.mouse.y = (u8)-1;
    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(Code_.anim.gutter == 0);
    assert(Code_.anim.statusbar == 0);
    assert(Code_.anim.minimap == 0);

    // A peek narrows the view for a moment; it must not move the scroll.
    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + TIC80_WIDTH - 1;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + 20;
    Code_.scroll.x = 30;

    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(Code_.anim.minimap == MINIMAP_WIDTH);
    assert(Code_.scroll.x == 30);

    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + TIC80_WIDTH / 2;
    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(Code_.anim.minimap == 0);
    assert(Code_.scroll.x == 30);

    Code_.scroll.x = 0;

    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + TIC80_HEIGHT - 1;
    Code_.scroll.y = 20;

    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(Code_.anim.statusbar == STUDIO_TEXT_HEIGHT);
    assert(Code_.scroll.y == 20);

    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + 60;
    frame();
    idleFrames(STUDIO_ANIM_TIME);

    assert(Code_.anim.statusbar == 0);
    assert(Code_.scroll.y == 20);

    Code_.scroll.y = 0;

    // The bar owns the pointer: no peeks under a menu or on the bar itself.
    View.frame.pointerOwned = true;

    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + TIC80_WIDTH - 1;
    frame();
    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.minimap == 0);

    View.frame.pointerOwned = false;

    frame();
    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.minimap == MINIMAP_WIDTH);

    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + TIC80_WIDTH / 2;
    frame();
    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.minimap == 0);

    // With the bar out, the strips stop above it: the bar's ends are neither
    // the minimap's column nor the gutter's.
    View.options.statusbar = true;
    frame();
    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.statusbar == STUDIO_TEXT_HEIGHT);

    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + TIC80_WIDTH - 1;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + TIC80_HEIGHT - 1;
    frame();
    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.minimap == 0);

    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + 2;
    frame();
    idleFrames(STUDIO_ANIM_TIME);
    assert(Code_.anim.gutter == 0);

    puts("view slide ok");
}

static void testErrorLine(void)
{
    setup("aa\nbb\ncc\n");

    codeGotoLine(&Code_, 1);
    assert(Code_.errorLine == 1);
    assert(Code_.text.cursor.position == Tic->cart.code.data + 3);

    frame();

    // The dashes sit on the free pixel row under the second line, after the
    // 7-pixel gutter the test's view opens with.
    s32 y = View.editorTop + STUDIO_TEXT_HEIGHT + STUDIO_TEXT_HEIGHT - 1;
    assert(pixelAt(7, y) == tic_color_red);
    assert(pixelAt(9, y) != tic_color_red);

    // The marker follows the source line when the code scrolls.
    Code_.scroll.y = 1;
    frame();
    assert(pixelAt(7, View.editorTop + STUDIO_TEXT_HEIGHT - 1) == tic_color_red);
    assert(pixelAt(7, y) != tic_color_red);

    // A host-set line draws the same marker.
    Code_.scroll.y = 0;
    codeSetErrorLine(&Code_, 2);
    frame();
    assert(pixelAt(7, View.editorTop + 2 * STUDIO_TEXT_HEIGHT + STUDIO_TEXT_HEIGHT - 1) == tic_color_red);

    // A line outside the viewport draws nothing.
    codeSetErrorLine(&Code_, 100);
    frame();
    assert(pixelAt(7, y) != tic_color_red);

    // Cleared, it draws nothing.
    Code_.scroll.y = 0;
    codeSetErrorLine(&Code_, -1);
    frame();
    assert(pixelAt(7, y) != tic_color_red);

    // A line past the end clamps to the last one and puts the caret there.
    codeGotoLine(&Code_, 99);
    assert(Code_.errorLine == getLinesCount(&Code_.text));
    assert(Code_.text.cursor.position == Tic->cart.code.data + strlen(Tic->cart.code.data));

    // A far line centres the view and stays visible.
    {
        char src[1024];
        char* ptr = src;

        for(s32 i = 0; i < 100; i++)
            ptr += sprintf(ptr, "%c\n", 'a' + i % 26);

        *ptr = '\0';

        setup(src);
        codeGotoLine(&Code_, 80);

        s32 line = 0;
        codeGetPos(&Code_, NULL, &line);

        assert(line == 80);
        assert(Code_.scroll.y > 0);

        frame();

        s32 errorY = View.editorTop + (Code_.errorLine - Code_.scroll.y) * STUDIO_TEXT_HEIGHT + STUDIO_TEXT_HEIGHT - 1;

        assert(errorY >= View.editorTop && errorY < TIC80_HEIGHT);
        assert(pixelAt(7, errorY) == tic_color_red);
    }
}

static void testSelectionDragScroll(void)
{
    char src[2048];
    buildManyLines(src, sizeof src, 200, false);

    setup(src);

    // The menubar's band above the code area; the pointer can leave the area
    // upward without wrapping the byte-sized mouse y.
    View.editorTop = 10;
    frame();

    const s32 x = 100;
    const s32 row = 10;
    const s32 height = TIC80_HEIGHT - View.editorTop - STUDIO_TEXT_HEIGHT;

    Code_.scroll.y = 100;
    frame();

    Tic->ram->input.mouse.relative = false;
    Tic->ram->input.mouse.x = TIC80_OFFSET_LEFT + x;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + View.editorTop + row * STUDIO_TEXT_HEIGHT;

    Mouse[tic_mouse_left] = (MouseState){
        .down = true,
        .click = true,
        .start = {x, View.editorTop + row * STUDIO_TEXT_HEIGHT},
        .end = {x, View.editorTop + row * STUDIO_TEXT_HEIGHT},
    };
    frame();

    // The press anchors the selection on line 110.
    assert(Code_.text.cursor.selection >= getPosByLine(Tic->cart.code.data, 100 + row));
    assert(Code_.text.cursor.selection < getPosByLine(Tic->cart.code.data, 100 + row + 1));

    // Dragging above the top edge scrolls the view and extends the selection.
    // The menubar owns the pointer up there; the drag still belongs to the
    // editor.
    View.frame.pointerOwned = true;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + 2;
    Mouse[tic_mouse_left].end = (tic_point){x, 2};
    frame();

    assert(Code_.scroll.y == 99);
    View.frame.pointerOwned = false;

    s32 line = 0;
    codeGetPos(&Code_, NULL, &line);
    assert(line == 99);

    // Dragging below the bottom edge scrolls the other way.
    memset(Mouse, 0, sizeof Mouse);
    Mouse[tic_mouse_left] = (MouseState){
        .down = true,
        .click = true,
        .start = {x, View.editorTop + 5 * STUDIO_TEXT_HEIGHT},
        .end = {x, View.editorTop + 5 * STUDIO_TEXT_HEIGHT},
    };
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + View.editorTop + 5 * STUDIO_TEXT_HEIGHT;
    frame();

    Code_.scroll.y = 100;
    Tic->ram->input.mouse.y = TIC80_OFFSET_TOP + View.editorTop + height + 3;
    Mouse[tic_mouse_left].end = (tic_point){x, View.editorTop + height + 3};
    frame();

    assert(Code_.scroll.y == 101);

    codeGetPos(&Code_, NULL, &line);
    assert(line == 117);

    memset(Mouse, 0, sizeof Mouse);
    frame();

    puts("selection drag scroll ok");
}

// The page moves count cells too: a tab-indented line pages to the same cell.
static void testPageColumns(void)
{
    char buffer[512] = "\tabc\n";

    for(s32 i = 0; i < 30; i++)
        strcat(buffer, "0123456789\n");

    setup(buffer);

    // After the tab the caret is cell 4, the first character of the line.
    Code_.text.cursor.position = Tic->cart.code.data + 1;
    updateColumn(&Code_.text);
    assert(Code_.text.cursor.column == 4);

    keyFrame(tic_key_pagedown);

    // The landing line is tab-free: the caret keeps the fourth cell.
    char* line = getLineByPos(&Code_.text, Code_.text.cursor.position);
    assert(Code_.text.cursor.position == line + 4);
}

// A tab-size change moves the stored cell: it is measured in tabs' cells.
static void testTabSizeChange(void)
{
    setup("a\tb\n0123456789\n");

    Code_.text.cursor.position = Tic->cart.code.data + 3;
    updateColumn(&Code_.text);
    assert(Code_.text.cursor.column == 5);

    View.options.tabSize = 8;
    frame();
    assert(Code_.text.options.tabSize == 8);
    assert(Code_.text.cursor.column == 9);

    keyFrame(tic_key_down);
    assert(Code_.text.cursor.position == Tic->cart.code.data + 13);
}

int main(void)
{
    Tic = tic_core_create(TIC80_SAMPLERATE, TIC80_PIXEL_COLOR_RGBA8888);
    assert(Tic);

    testTyping();
    testClipboard();
    testUtf8Clipboard();
    testFind();
    testGoto();
    testBookmarks();
    testGutterMouse();
    testPopupDismiss();
    testPicker();
    testPickerAltText();
    testReplaceBackspace();
    testAsks();
    testSyntax();
    testJustSwitched();
    testUtf8Display();
    testMinimapGeometry();
    testMinimapDraw();
    testMinimapMarks();
    testMinimapSlide();
    testMinimapMouse();
    testMinimapFitDrag();
    testViewSlide();
    testErrorLine();
    testSelectionDragScroll();
    testPageColumns();
    testTabSizeChange();

    free(Clipboard);
    tic_core_close(Tic);

    return 0;
}
