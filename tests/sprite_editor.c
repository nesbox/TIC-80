/* The sprite editor links without the studio: this file builds the editor
 * with the animation, keyboard, mouse, ui, clipboard and history modules and a
 * fake host that records the tooltip.
 *
 * Target sprite-editor-test in cmake/tests.cmake; `ctest -R sprite-editor`
 * runs it.
 */
#include "studio/editors/sprite/sprite.h"
#include "core/core.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static tic_mem* Tic;
static Sprite Sprite_;
static SpriteDeps Deps;
static SpriteView View;
static MouseState Mouse[3];
static char* Clipboard;

static char Tooltip[64];
static char SystemText;
static bool SystemTextOwned;

bool tic_sys_keyboard_text(char* text)
{
    if(!SystemTextOwned)
        return false;

    *text = SystemText;
    SystemText = '\0';
    SystemTextOwned = false;
    return true;
}

void tic_sys_clipboard_set(const char* text)
{
    free(Clipboard);
    Clipboard = strdup(text);
}

bool tic_sys_clipboard_has(void)
{
    return Clipboard != NULL;
}

char* tic_sys_clipboard_get(void)
{
    return Clipboard ? strdup(Clipboard) : NULL;
}

void tic_sys_clipboard_free(const char* text)
{
    free((void*)text);
}

static void tooltip(void* host, const char* text)
{
    (void)host;
    snprintf(Tooltip, sizeof Tooltip, "%s", text);
}

static void tickCore(void)
{
    tic_core_tick_start(Tic);
    tic_core_tick_io(Tic);
    tic_core_tick_end(Tic);
}

static void setup(void)
{
    memset(&Tic->cart.banks[0].tiles, 0, sizeof(tic_tiles));
    memset(&Tic->cart.banks[0].palette, 0, sizeof(tic_palettes));
    memset(&Tic->cart.banks[0].flags, 0, sizeof(tic_flags));
    memset(&Tic->ram->input, 0, sizeof Tic->ram->input);
    tickCore();

    memset(Mouse, 0, sizeof Mouse);
    memset(Tooltip, 0, sizeof Tooltip);
    SystemTextOwned = false;

    free(Clipboard);
    Clipboard = NULL;

    Deps = (SpriteDeps){
        .host = NULL,
        .tic = Tic,
        .mouse = Mouse,
        .tooltip = tooltip,
    };

    View = (SpriteView){
        .cartTiles = &Tic->cart.banks[0].tiles,
        .cartPalette = &Tic->cart.banks[0].palette.vbank0,
        .vbank0 = &Tic->cart.banks[0].palette.vbank0,
        .vbank1 = &Tic->cart.banks[0].palette.vbank1,
        .flags = &Tic->cart.banks[0].flags,
    };

    initSprite(&Sprite_, &Deps, &Tic->cart.banks[0].tiles, &Tic->cart.banks[0].palette);
    sprite_set_view(&Sprite_, &View);
}

static void frame(void)
{
    sprite_set_view(&Sprite_, &View);
    sprite_tick(&Sprite_);
    tickCore();
}

static void press(tic_key key)
{
    memset(&Tic->ram->input.keyboard, 0, sizeof Tic->ram->input.keyboard);
    Tic->ram->input.keyboard.keys[0] = key;
}

static void alsoDown(tic_key key)
{
    for(s32 i = 0; i < TIC80_KEY_BUFFER; i++)
        if(!Tic->ram->input.keyboard.keys[i])
        {
            Tic->ram->input.keyboard.keys[i] = key;
            return;
        }
}

static void pointer(s32 x, s32 y)
{
    Tic->ram->input.mouse.x = x + TIC80_OFFSET_LEFT;
    Tic->ram->input.mouse.y = y + TIC80_OFFSET_TOP;
    Tic->ram->input.mouse.relative = false;
}

static void hold(s32 x, s32 y)
{
    Mouse[tic_mouse_left] = (MouseState){.down = true, .start = {x, y}, .end = {x, y}};
}

static void holdRight(s32 x, s32 y)
{
    Mouse[tic_mouse_right] = (MouseState){.down = true, .start = {x, y}, .end = {x, y}};
}

static void click(s32 x, s32 y)
{
    Mouse[tic_mouse_left] = (MouseState){.click = true, .start = {x, y}, .end = {x, y}};
}

static void noMouse(void)
{
    memset(Mouse, 0, sizeof Mouse);
    Tic->ram->input.mouse.scrolly = 0;
}

static void scroll(s32 delta)
{
    Tic->ram->input.mouse.scrolly = delta;
}

static void typeText(char c)
{
    SystemText = c;
    SystemTextOwned = true;
}

static u8 tilePixel(s32 tile, s32 x, s32 y)
{
    return tic_tool_peek4(Tic->cart.banks[0].tiles.data[tile].data, x + y * TIC_SPRITESIZE);
}

static u8 vbank1Pixel(s32 x, s32 y)
{
    tic_core* core = (tic_core*)Tic;
    tic_vram* vram = core->state.vbank.id ? &core->memory.ram->vram : &core->state.vbank.mem;

    return tic_tool_peek4(vram->screen.data, (u32)(y * TIC80_WIDTH + x));
}

static void testDrawUndo(void)
{
    setup();

    noMouse();
    pointer(28, 24);
    hold(28, 24);
    frame();

    assert(tilePixel(1, 0, 0) == 2);

    noMouse();
    frame();

    press(tic_key_z);
    alsoDown(tic_key_ctrl);
    frame();
    assert(tilePixel(1, 0, 0) == 0);

    noMouse();
    press(tic_key_y);
    alsoDown(tic_key_ctrl);
    frame();
    assert(tilePixel(1, 0, 0) == 2);

    SpriteClipboard.undo(&Sprite_);
    assert(tilePixel(1, 0, 0) == 0);

    SpriteClipboard.redo(&Sprite_);
    assert(tilePixel(1, 0, 0) == 2);

    puts("draw undo ok");
}

static void testFill(void)
{
    setup();

    spriteSetMode(&Sprite_, SPRITE_FILL_MODE);

    noMouse();
    pointer(28, 24);
    click(28, 24);
    frame();

    assert(tilePixel(1, 0, 0) == 2);
    assert(tilePixel(1, 7, 7) == 2);

    puts("fill ok");
}

static void testTools(void)
{
    setup();

    // Paint pixel (0,0) through the editor so the history commits it.
    Sprite_.color = 5;
    noMouse();
    pointer(28, 24);
    hold(28, 24);
    frame();
    noMouse();
    frame();
    assert(tilePixel(1, 0, 0) == 5);

    spriteToolAction(&Sprite_, SPRITE_TOOL_FLIP_HORZ);
    assert(tilePixel(1, 7, 0) == 5);
    assert(tilePixel(1, 0, 0) == 0);

    SpriteClipboard.undo(&Sprite_);
    assert(tilePixel(1, 0, 0) == 5);

    puts("tools ok");
}

static void testPaletteHex(void)
{
    setup();

    Sprite_.palette.edit = true;
    Sprite_.palette.focus = 0;
    Sprite_.color = 0;

    noMouse();
    press(tic_key_unknown);
    typeText('F');
    frame();
    assert(View.vbank0->data[0] == 0xF0);

    View.frame.captured = true;
    press(tic_key_unknown);
    typeText('A');
    frame();
    assert(View.vbank0->data[0] == 0xF0);

    puts("palette hex ok");
}

static void testPaletteUndo(void)
{
    setup();

    Sprite_.palette.edit = true;
    Sprite_.palette.focus = 0;
    Sprite_.color = 0;

    noMouse();
    press(tic_key_unknown);
    typeText('F');
    frame();
    assert(View.vbank0->data[0] == 0xF0);

    // Ctrl+Z and Ctrl+Y reach the palette history while the hex field has focus.
    noMouse();
    press(tic_key_z);
    alsoDown(tic_key_ctrl);
    frame();
    assert(View.vbank0->data[0] == 0);

    noMouse();
    press(tic_key_y);
    alsoDown(tic_key_ctrl);
    frame();
    assert(View.vbank0->data[0] == 0xF0);

    SpriteClipboard.undo(&Sprite_);
    assert(View.vbank0->data[0] == 0);

    SpriteClipboard.redo(&Sprite_);
    assert(View.vbank0->data[0] == 0xF0);

    // The menu's presets record through the same entry point.
    View.vbank1->data[0] = 0xAB;
    spritePaletteChanged(&Sprite_);
    SpriteClipboard.undo(&Sprite_);
    assert(View.vbank1->data[0] == 0);

    puts("palette undo ok");
}

static void testPaletteSliderUndo(void)
{
    setup();

    Sprite_.palette.edit = true;
    Sprite_.palette.focus = -1;
    Sprite_.color = 0;

    noMouse();
    pointer(24 + 32, 90);
    hold(24 + 32, 90);
    frame();
    assert(View.vbank0->data[0] != 0);

    noMouse();
    frame();

    SpriteClipboard.undo(&Sprite_);
    assert(View.vbank0->data[0] == 0);

    puts("palette slider ok");
}

static void testPaletteClipboard(void)
{
    setup();

    for(s32 i = 0; i < (s32)sizeof(tic_palette); i++)
        View.vbank0->data[i] = (u8)(i + 1);

    Sprite_.palette.edit = true;

    SpriteClipboard.copy(&Sprite_);
    assert(Clipboard);
    assert(strlen(Clipboard) == sizeof(tic_palette) * 2);

    memset(View.vbank0->data, 0, sizeof(tic_palette));

    SpriteClipboard.paste(&Sprite_);
    for(s32 i = 0; i < (s32)sizeof(tic_palette); i++)
        assert(View.vbank0->data[i] == (u8)(i + 1));

    SpriteClipboard.undo(&Sprite_);
    assert(View.vbank0->data[0] == 0);

    // CUT in palette mode copies and leaves the palette alone.
    View.vbank0->data[0] = 7;
    SpriteClipboard.cut(&Sprite_);
    assert(View.vbank0->data[0] == 7);
    assert(Clipboard[0] == '0' && Clipboard[1] == '7');

    // An exact color clipboard replaces one color; a wrong size changes nothing.
    free(Clipboard);
    Clipboard = strdup("123456");
    Sprite_.color = 0;
    memset(View.vbank0->data, 0, sizeof(tic_palette));
    SpriteClipboard.paste(&Sprite_);
    assert(View.vbank0->data[0] == 0x12);
    assert(View.vbank0->data[1] == 0x34);
    assert(View.vbank0->data[2] == 0x56);
    assert(View.vbank0->data[3] == 0);

    free(Clipboard);
    Clipboard = strdup("1234");
    View.vbank0->data[0] = 9;
    SpriteClipboard.paste(&Sprite_);
    assert(View.vbank0->data[0] == 9);

    puts("palette clipboard ok");
}

static void testScroll(void)
{
    setup();

    assert(Sprite_.canvasSize == TIC_SPRITESIZE);
    assert(Sprite_.brush.size == 1);

    // The wheel resizes the canvas wherever the pointer is, and never the brush.
    noMouse();
    pointer(50, 50);
    scroll(1);
    frame();
    assert(Sprite_.canvasSize == TIC_SPRITESIZE * 2);
    assert(Sprite_.brush.size == 1);

    noMouse();
    pointer(50, 50);
    scroll(1);
    frame();
    assert(Sprite_.canvasSize == TIC_SPRITESIZE * 4);
    assert(Sprite_.brush.size == 1);

    noMouse();
    pointer(30, 118);
    scroll(1);
    frame();
    assert(Sprite_.canvasSize == TIC_SPRITESIZE * 8);

    noMouse();
    pointer(30, 118);
    scroll(1);
    frame();
    assert(Sprite_.canvasSize == TIC_SPRITESIZE * 8);

    noMouse();
    pointer(150, 50);
    scroll(-1);
    frame();
    assert(Sprite_.canvasSize == TIC_SPRITESIZE * 4);
    assert(Sprite_.brush.size == 1);

    puts("scroll ok");
}

static void testCanvasSizeButtons(void)
{
    setup();

    assert(Sprite_.canvasSize == TIC_SPRITESIZE);
    assert(Sprite_.brush.size == 1);

    // The buttons under the canvas resize it and stop at the ends.
    noMouse();
    pointer(82, 89);
    click(82, 89);
    frame();
    assert(Sprite_.canvasSize == TIC_SPRITESIZE);

    noMouse();
    pointer(86, 89);
    click(86, 89);
    frame();
    assert(Sprite_.canvasSize == TIC_SPRITESIZE * 2);

    for(s32 i = 0; i < 2; i++)
    {
        noMouse();
        pointer(86, 89);
        click(86, 89);
        frame();
    }
    assert(Sprite_.canvasSize == TIC_SPRITESIZE * 8);

    noMouse();
    pointer(86, 89);
    click(86, 89);
    frame();
    assert(Sprite_.canvasSize == TIC_SPRITESIZE * 8);

    noMouse();
    pointer(82, 89);
    click(82, 89);
    frame();
    assert(Sprite_.canvasSize == TIC_SPRITESIZE * 4);

    // The buttons stay available outside DRAW mode and never touch the brush.
    spriteSetMode(&Sprite_, SPRITE_PICK_MODE);
    noMouse();
    pointer(86, 89);
    click(86, 89);
    frame();
    assert(Sprite_.canvasSize == TIC_SPRITESIZE * 8);
    assert(Sprite_.brush.size == 1);

    puts("canvas size buttons ok");
}

static void testBrushMarker(void)
{
    setup();

    assert(Sprite_.mode == SPRITE_DRAW_MODE);
    assert(Sprite_.brush.size == 1);

    // Clicking the brush tool again cycles its size and keeps the mode.
    for(s32 size = 2; size <= 4; size++)
    {
        noMouse();
        pointer(16, 100);
        click(16, 100);
        frame();
        assert(Sprite_.mode == SPRITE_DRAW_MODE);
        assert(Sprite_.brush.size == size);
    }

    // The marker is a 4x4 square under the brush tile, left-aligned with it.
    assert(vbank1Pixel(12, 105) == tic_color_white);
    assert(vbank1Pixel(15, 108) == tic_color_white);
    assert(vbank1Pixel(12, 109) == tic_color_black);
    assert(vbank1Pixel(16, 105) == tic_color_grey);

    noMouse();
    pointer(16, 100);
    click(16, 100);
    frame();
    assert(Sprite_.brush.size == 1);
    assert(Sprite_.canvasSize == TIC_SPRITESIZE);

    // Coming from another mode, the first click only selects the brush.
    spriteSetMode(&Sprite_, SPRITE_PICK_MODE);
    noMouse();
    pointer(16, 100);
    click(16, 100);
    frame();
    assert(Sprite_.mode == SPRITE_DRAW_MODE);
    assert(Sprite_.brush.size == 1);

    noMouse();
    pointer(16, 100);
    click(16, 100);
    frame();
    assert(Sprite_.brush.size == 2);

    // Key 1 changes the size while DRAW is active, and selects DRAW otherwise.
    noMouse();
    press(tic_key_1);
    frame();
    assert(Sprite_.mode == SPRITE_DRAW_MODE);
    assert(Sprite_.brush.size == 3);

    // A release frame lets the same key press again.
    noMouse();
    press(tic_key_unknown);
    frame();

    spriteSetMode(&Sprite_, SPRITE_PICK_MODE);
    noMouse();
    press(tic_key_1);
    frame();
    assert(Sprite_.mode == SPRITE_DRAW_MODE);
    assert(Sprite_.brush.size == 3);

    noMouse();
    press(tic_key_unknown);
    frame();

    noMouse();
    press(tic_key_1);
    frame();
    assert(Sprite_.brush.size == 4);

    puts("brush marker ok");
}

static void testCanvasJump(void)
{
    setup();

    assert(Sprite_.spritePos.x == 1);

    noMouse();
    press(tic_key_right);
    alsoDown(tic_key_ctrl);
    frame();
    assert(Sprite_.spritePos.x == 2);

    // The step follows the canvas: 16 px is two tiles, 64 px is eight.
    spriteSetSize(&Sprite_, TIC_SPRITESIZE * 2);
    noMouse();
    press(tic_key_unknown);
    frame();

    press(tic_key_right);
    alsoDown(tic_key_ctrl);
    frame();
    assert(Sprite_.spritePos.x == 4);

    spriteSetSize(&Sprite_, TIC_SPRITESIZE * 8);
    noMouse();
    press(tic_key_unknown);
    frame();

    press(tic_key_right);
    alsoDown(tic_key_ctrl);
    frame();
    assert(Sprite_.spritePos.x == 8);

    // The sheet edge stops the canvas whole, not half past it.
    noMouse();
    press(tic_key_unknown);
    frame();
    press(tic_key_right);
    alsoDown(tic_key_ctrl);
    frame();
    assert(Sprite_.spritePos.x == 8);

    press(tic_key_down);
    alsoDown(tic_key_ctrl);
    frame();
    assert(Sprite_.spritePos.y == 8);

    // A jump at the edge still drops the selection, like a plain step.
    Sprite_.mode = SPRITE_SELECT_MODE;
    Sprite_.select.rect = (tic_rect){0, 0, 1, 1};

    noMouse();
    press(tic_key_unknown);
    frame();
    press(tic_key_right);
    alsoDown(tic_key_ctrl);
    frame();
    assert(Sprite_.select.rect.w == 0);

    puts("canvas jump ok");
}

static void testSheetPages(void)
{
    setup();

    spriteSetBpp(&Sprite_, tic_bpp_2);
    assert(Sprite_.blit.pages == 2);
    assert(Sprite_.blit.page == 0);

    // Ctrl+arrows move the cursor; the page takes Ctrl+Shift.
    noMouse();
    press(tic_key_right);
    alsoDown(tic_key_ctrl);
    frame();
    assert(Sprite_.blit.page == 0);

    noMouse();
    press(tic_key_unknown);
    frame();

    press(tic_key_right);
    alsoDown(tic_key_ctrl);
    alsoDown(tic_key_shift);
    frame();
    assert(Sprite_.blit.page == 1);

    // The page animation has to finish before the next switch.
    for(s32 i = 0; i < 10; i++)
    {
        noMouse();
        press(tic_key_unknown);
        frame();
    }

    press(tic_key_left);
    alsoDown(tic_key_ctrl);
    alsoDown(tic_key_shift);
    frame();
    assert(Sprite_.blit.page == 0);

    puts("sheet pages ok");
}

static void testSheetEdgeWalk(void)
{
    setup();

    spriteSetBpp(&Sprite_, tic_bpp_2);
    assert(Sprite_.blit.pages == 2);

    // Right at the page's right edge lands on the next page's first sprite.
    Sprite_.spritePos = (tic_point){TIC_SPRITESHEET_COLS - 1, 3};
    noMouse();
    press(tic_key_right);
    frame();
    assert(Sprite_.blit.page == 1);
    assert(Sprite_.spritePos.x == 0);
    assert(Sprite_.spritePos.y == 3);

    // The page animation has to finish before the next step.
    for(s32 i = 0; i < 10; i++)
    {
        noMouse();
        press(tic_key_unknown);
        frame();
    }

    // Left at the page's left edge lands on the previous page's last sprite.
    press(tic_key_left);
    frame();
    assert(Sprite_.blit.page == 0);
    assert(Sprite_.spritePos.x == TIC_SPRITESHEET_COLS - 1);
    assert(Sprite_.spritePos.y == 3);

    // A canvas leaves the page whole: the edge is where it still fits.
    setup();
    spriteSetBpp(&Sprite_, tic_bpp_2);
    spriteSetSize(&Sprite_, TIC_SPRITESIZE * 2);
    Sprite_.spritePos = (tic_point){TIC_SPRITESHEET_COLS - 2, 0};
    noMouse();
    press(tic_key_right);
    frame();
    assert(Sprite_.blit.page == 1);
    assert(Sprite_.spritePos.x == 0);

    // Walking back lands where the whole canvas still fits on the page.
    for(s32 i = 0; i < 10; i++)
    {
        noMouse();
        press(tic_key_unknown);
        frame();
    }

    press(tic_key_left);
    frame();
    assert(Sprite_.blit.page == 0);
    assert(Sprite_.spritePos.x == TIC_SPRITESHEET_COLS - 2);

    // 1bpp has four pages; the edge wraps both ways.
    setup();
    spriteSetBpp(&Sprite_, tic_bpp_1);
    assert(Sprite_.blit.pages == 4);
    Sprite_.spritePos = (tic_point){0, 4};
    noMouse();
    press(tic_key_left);
    frame();
    assert(Sprite_.blit.page == 3);
    assert(Sprite_.spritePos.x == TIC_SPRITESHEET_COLS - 1);

    for(s32 i = 0; i < 10; i++)
    {
        noMouse();
        press(tic_key_unknown);
        frame();
    }

    press(tic_key_right);
    frame();
    assert(Sprite_.blit.page == 0);
    assert(Sprite_.spritePos.x == 0);

    // 4bpp has a single page, so the edge still stops the cursor.
    setup();
    Sprite_.spritePos = (tic_point){TIC_SPRITESHEET_COLS - 1, 0};
    noMouse();
    press(tic_key_right);
    frame();
    assert(Sprite_.blit.page == 0);
    assert(Sprite_.spritePos.x == TIC_SPRITESHEET_COLS - 1);

    puts("sheet edge walk ok");
}

static void testSheetKeys(void)
{
    setup();

    Sprite_.spritePos = (tic_point){5, 5};

    noMouse();
    press(tic_key_home);
    frame();
    assert(Sprite_.spritePos.x == 0);
    assert(Sprite_.spritePos.y == 5);

    noMouse();
    press(tic_key_end);
    frame();
    assert(Sprite_.spritePos.x == TIC_SPRITESHEET_COLS - 1);
    assert(Sprite_.spritePos.y == 5);

    noMouse();
    press(tic_key_pageup);
    frame();
    assert(Sprite_.spritePos.y == 0);
    assert(Sprite_.spritePos.x == TIC_SPRITESHEET_COLS - 1);

    noMouse();
    press(tic_key_pagedown);
    frame();
    assert(Sprite_.spritePos.y == TIC_SPRITESHEET_COLS - 1);
    assert(Sprite_.spritePos.x == TIC_SPRITESHEET_COLS - 1);

    // A bigger canvas ends where the whole canvas still fits.
    spriteSetSize(&Sprite_, TIC_SPRITESIZE * 2);
    Sprite_.spritePos = (tic_point){1, 2};

    noMouse();
    press(tic_key_end);
    frame();
    assert(Sprite_.spritePos.x == TIC_SPRITESHEET_COLS - 2);
    assert(Sprite_.spritePos.y == 2);

    noMouse();
    press(tic_key_pagedown);
    frame();
    assert(Sprite_.spritePos.y == TIC_SPRITESHEET_COLS - 2);

    puts("sheet keys ok");
}

static void testCtrlRightPick(void)
{
    setup();

    tic_tool_poke4(Tic->cart.banks[0].tiles.data[1].data, 0, 5);

    Sprite_.color = 1;
    Sprite_.color2 = 9;

    noMouse();
    pointer(28, 24);
    holdRight(28, 24);
    alsoDown(tic_key_ctrl);
    frame();

    assert(Sprite_.color == 5);
    assert(Sprite_.color2 == 9);
    assert(tilePixel(1, 0, 0) == 5);

    // Without Ctrl the right button paints the second color as before.
    noMouse();
    press(tic_key_unknown);
    frame();

    pointer(36, 24);
    holdRight(36, 24);
    frame();

    assert(tilePixel(1, 1, 0) == 9);

    puts("ctrl right pick ok");
}

static void selectBlock(s32 w, s32 h)
{
    noMouse();
    pointer(24, 20);
    hold(24, 20);
    frame();

    pointer(24 + (w - 1) * TIC_SPRITESIZE, 20 + (h - 1) * TIC_SPRITESIZE);
    frame();

    noMouse();
    frame();
}

static void testSelectionClipboard(void)
{
    setup();

    tic_tool_poke4(Tic->cart.banks[0].tiles.data[1].data, 0, 5);
    tic_tool_poke4(Tic->cart.banks[0].tiles.data[1].data, 1, 6);
    tic_tool_poke4(Tic->cart.banks[0].tiles.data[1].data, 8, 0);
    tic_tool_poke4(Tic->cart.banks[0].tiles.data[1].data, 9, 7);

    spriteSetMode(&Sprite_, SPRITE_SELECT_MODE);
    selectBlock(2, 2);

    assert(Sprite_.select.rect.w == 2 && Sprite_.select.rect.h == 2);

    SpriteClipboard.copy(&Sprite_);
    assert(Clipboard);

    {
        u8 data[64];
        tic_tool_str2buf(Clipboard, (s32)strlen(Clipboard), data, true);

        assert(data[0] == 'T' && data[1] == 'S' && data[2] == 'E' && data[3] == 'L');
        assert(data[4] == 2 && data[5] == 2);
        assert(data[6] == Sprite_.color2);
    }

    // The destination is filled first, so a skipped background pixel is visible.
    for(s32 y = 3; y < 5; y++)
        for(s32 x = 4; x < 6; x++)
            tic_tool_poke4(Tic->cart.banks[0].tiles.data[1].data, x + y * TIC_SPRITESIZE, 9);

    // Paste from another mode still starts a floating selection.
    Sprite_.mode = SPRITE_DRAW_MODE;

    noMouse();
    pointer(24 + 4 * TIC_SPRITESIZE, 20 + 3 * TIC_SPRITESIZE);
    SpriteClipboard.paste(&Sprite_);

    assert(Sprite_.mode == SPRITE_SELECT_MODE);
    assert(Sprite_.select.rect.x == 4 && Sprite_.select.rect.y == 3);
    assert(Sprite_.select.rect.w == 2 && Sprite_.select.rect.h == 2);
    assert(Sprite_.select.transparent);

    assert(tilePixel(1, 4, 3) == 5);
    assert(tilePixel(1, 5, 3) == 6);
    assert(tilePixel(1, 4, 4) == 9);
    assert(tilePixel(1, 5, 4) == 7);

    // Copying the floating selection keeps the background it was pasted with.
    Sprite_.color2 = 3;
    SpriteClipboard.copy(&Sprite_);
    {
        u8 data[64];
        tic_tool_str2buf(Clipboard, (s32)strlen(Clipboard), data, true);

        assert(data[6] == 0);
    }
    Sprite_.color2 = 0;

    // A move restores the canvas under the floating selection.
    noMouse();
    press(tic_key_right);
    frame();

    assert(Sprite_.select.rect.x == 5);
    assert(tilePixel(1, 4, 3) == 9);
    assert(tilePixel(1, 5, 3) == 5);
    assert(tilePixel(1, 6, 3) == 6);
    assert(tilePixel(1, 5, 4) == 9);
    assert(tilePixel(1, 6, 4) == 7);

    // Cut copies the selection and erases what it covers; the canvas under
    // its background stays.
    SpriteClipboard.cut(&Sprite_);
    assert(Sprite_.select.rect.w == 0 && Sprite_.select.rect.h == 0);
    assert(tilePixel(1, 5, 3) == 0);
    assert(tilePixel(1, 6, 3) == 0);
    assert(tilePixel(1, 5, 4) == 9);
    assert(tilePixel(1, 6, 4) == 0);

    // A paste near the edge keeps the whole selection on the canvas.
    noMouse();
    pointer(24 + 7 * TIC_SPRITESIZE, 20 + 7 * TIC_SPRITESIZE);
    SpriteClipboard.paste(&Sprite_);
    assert(Sprite_.select.rect.x == 6 && Sprite_.select.rect.y == 6);

    puts("selection clipboard ok");
}

static void testSelectionFlip(void)
{
    setup();

    tic_tool_poke4(Tic->cart.banks[0].tiles.data[1].data, 0, 5);
    tic_tool_poke4(Tic->cart.banks[0].tiles.data[1].data, 1, 6);
    tic_tool_poke4(Tic->cart.banks[0].tiles.data[1].data, 9, 7);

    spriteSetMode(&Sprite_, SPRITE_SELECT_MODE);
    selectBlock(2, 2);

    spriteToolAction(&Sprite_, SPRITE_TOOL_FLIP_HORZ);

    assert(tilePixel(1, 0, 0) == 6);
    assert(tilePixel(1, 1, 0) == 5);
    assert(tilePixel(1, 0, 1) == 7);
    assert(tilePixel(1, 1, 1) == 0);

    spriteToolAction(&Sprite_, SPRITE_TOOL_FLIP_VERT);

    assert(tilePixel(1, 0, 0) == 7);
    assert(tilePixel(1, 1, 0) == 0);
    assert(tilePixel(1, 0, 1) == 6);
    assert(tilePixel(1, 1, 1) == 5);

    spriteToolAction(&Sprite_, SPRITE_TOOL_ROTATE);

    assert(tilePixel(1, 0, 0) == 6);
    assert(tilePixel(1, 1, 0) == 7);
    assert(tilePixel(1, 0, 1) == 5);
    assert(tilePixel(1, 1, 1) == 0);

    puts("selection flip ok");
}

static void testSelectionUndo(void)
{
    setup();

    tic_tool_poke4(Tic->cart.banks[0].tiles.data[1].data, 0, 5);

    spriteSetMode(&Sprite_, SPRITE_SELECT_MODE);
    selectBlock(2, 2);

    SpriteClipboard.copy(&Sprite_);

    noMouse();
    pointer(24 + 4 * TIC_SPRITESIZE, 20 + 3 * TIC_SPRITESIZE);
    SpriteClipboard.paste(&Sprite_);
    assert(tilePixel(1, 4, 3) == 5);

    // Undo must drop the floating buffers along with the paste, or the next
    // selection move brings the undone pixels back.
    SpriteClipboard.undo(&Sprite_);
    assert(Sprite_.select.rect.w == 0 && Sprite_.select.rect.h == 0);
    assert(tilePixel(1, 4, 3) == 0);

    noMouse();
    press(tic_key_right);
    frame();
    assert(tilePixel(1, 4, 3) == 0);
    assert(tilePixel(1, 5, 3) == 0);

    // Redo brings the paste back with no floating buffers to restamp it.
    SpriteClipboard.redo(&Sprite_);
    assert(tilePixel(1, 4, 3) == 5);
    assert(Sprite_.select.rect.w == 0 && Sprite_.select.rect.h == 0);

    noMouse();
    press(tic_key_unknown);
    frame();
    press(tic_key_right);
    frame();
    assert(tilePixel(1, 5, 3) == 0);

    puts("selection undo ok");
}

static void testSelectionToolSwitch(void)
{
    setup();

    tic_tool_poke4(Tic->cart.banks[0].tiles.data[1].data, 0, 5);

    spriteSetMode(&Sprite_, SPRITE_SELECT_MODE);
    selectBlock(2, 2);
    assert(Sprite_.select.rect.w == 2);

    // Leaving the selection tool drops the floating buffers: switching back
    // to SELECT must not move the old content again.
    noMouse();
    press(tic_key_1);
    frame();
    assert(Sprite_.mode == SPRITE_DRAW_MODE);
    assert(Sprite_.select.rect.w == 0 && Sprite_.select.rect.h == 0);

    noMouse();
    press(tic_key_unknown);
    frame();
    press(tic_key_3);
    frame();
    assert(Sprite_.mode == SPRITE_SELECT_MODE);
    assert(Sprite_.select.rect.w == 0 && Sprite_.select.rect.h == 0);

    puts("selection tool switch ok");
}

static void testClipboardShape(void)
{
    setup();

    // A whole-sprite copy whose first bytes spell the selection magic must
    // still paste as a whole sprite when the rest of the header is invalid.
    static const u8 first[] = {4, 5, 3, 5, 5, 4, 12, 4, 0, 0};

    for(s32 i = 0; i < COUNT_OF(first); i++)
        tic_tool_poke4(Tic->cart.banks[0].tiles.data[1].data, i, first[i]);

    SpriteClipboard.copy(&Sprite_);

    memset(Tic->cart.banks[0].tiles.data[1].data, 0, sizeof(tic_tile));
    SpriteClipboard.paste(&Sprite_);

    assert(Sprite_.mode == SPRITE_DRAW_MODE);
    assert(tilePixel(1, 0, 0) == 4);
    assert(tilePixel(1, 1, 0) == 5);
    assert(tilePixel(1, 2, 0) == 3);
    assert(tilePixel(1, 3, 0) == 5);

    puts("clipboard shape ok");
}

static void testFlagsOnly4bpp(void)
{
    setup();

    Sprite_.flags.show = true;
    Sprite_.flags.edit = true;

    spriteSetBpp(&Sprite_, tic_bpp_2);
    assert(!Sprite_.flags.show);
    assert(!Sprite_.flags.edit);

    puts("flags 4bpp ok");
}

static void testFlagsHex(void)
{
    setup();

    Sprite_.flags.edit = true;
    Sprite_.flags.pos = 0;
    View.flags->data[1] = 0xAB;

    noMouse();
    press(tic_key_unknown);
    typeText('0');
    frame();
    assert(View.flags->data[1] == 0x0B);

    View.frame.captured = true;
    press(tic_key_unknown);
    typeText('A');
    frame();
    assert(View.flags->data[1] == 0x0B);

    puts("flags hex ok");
}

static void testGesture(void)
{
    setup();

    tic_tool_poke4(Tic->cart.banks[0].tiles.data[1].data, 0, 5);
    View.flags->data[1] = 0xA;

    noMouse();

    // The host says copy while the keys say cut: only the view may decide.
    View.frame.clipboard = TIC_CLIPBOARD_COPY;
    press(tic_key_x);
    alsoDown(tic_key_ctrl);
    frame();
    View.frame.clipboard = TIC_CLIPBOARD_NONE;
    assert(Clipboard != NULL);
    assert(tilePixel(1, 0, 0) == 5);

    // The host says cut while the keys say copy.
    View.frame.clipboard = TIC_CLIPBOARD_CUT;
    press(tic_key_c);
    alsoDown(tic_key_ctrl);
    frame();
    View.frame.clipboard = TIC_CLIPBOARD_NONE;
    assert(tilePixel(1, 0, 0) == 0);
    assert(View.flags->data[1] == 0);

    View.frame.clipboard = TIC_CLIPBOARD_PASTE;
    press(tic_key_v);
    alsoDown(tic_key_ctrl);
    frame();
    View.frame.clipboard = TIC_CLIPBOARD_NONE;
    assert(tilePixel(1, 0, 0) == 5);
    assert(View.flags->data[1] == 0xA);

    puts("gesture ok");
}

static void testPointerOwned(void)
{
    setup();

    View.frame.pointerOwned = true;

    noMouse();
    pointer(28, 24);
    hold(28, 24);
    frame();

    assert(tilePixel(1, 0, 0) == 0);

    puts("pointer owned ok");
}

static void testTooltip(void)
{
    setup();

    noMouse();
    pointer(28, 24);
    frame();
    assert(strcmp(Tooltip, "[x=00 y=00]") == 0);

    Tooltip[0] = '\0';
    View.frame.pointerOwned = true;
    pointer(28, 24);
    frame();
    assert(Tooltip[0] == '\0');

    puts("tooltip ok");
}

static void testScanline(void)
{
    setup();

    View.vbank0->data[0] = 9;
    View.vbank1->data[0] = 7;

    Sprite_.palette.vbank1 = true;
    sprite_scanline(Tic, 0, &Sprite_);
    assert(Tic->ram->vram.palette.data[0] == 7);

    Sprite_.palette.vbank1 = false;
    sprite_scanline(Tic, 0, &Sprite_);
    assert(Tic->ram->vram.palette.data[0] == 9);

    puts("scanline ok");
}

static tic_bpp ReportedBpp;

static void onBppChanged(void* host, tic_bpp bpp)
{
    (void)host;
    ReportedBpp = bpp;
}

static void testBpp(void)
{
    setup();
    assert(Sprite_.blit.mode == tic_bpp_4);

    // The host's depth is where a new editor starts.
    Deps.bpp = tic_bpp_2;
    initSprite(&Sprite_, &Deps, &Tic->cart.banks[0].tiles, &Tic->cart.banks[0].palette);
    sprite_set_view(&Sprite_, &View);
    assert(Sprite_.blit.mode == tic_bpp_2);

    // Ctrl+Tab cycles the depth and reports the new one to the host.
    Deps.bppChanged = onBppChanged;
    ReportedBpp = tic_bpp_4;
    initSprite(&Sprite_, &Deps, &Tic->cart.banks[0].tiles, &Tic->cart.banks[0].palette);
    sprite_set_view(&Sprite_, &View);

    noMouse();
    press(tic_key_tab);
    alsoDown(tic_key_ctrl);
    frame();

    assert(Sprite_.blit.mode == tic_bpp_1);
    assert(ReportedBpp == tic_bpp_1);

    // The menu goes through the same setter and reports as well.
    spriteSetBpp(&Sprite_, tic_bpp_2);
    assert(Sprite_.blit.mode == tic_bpp_2);
    assert(ReportedBpp == tic_bpp_2);

    // A value the config never wrote keeps the default.
    Deps.bpp = (tic_bpp)0;
    initSprite(&Sprite_, &Deps, &Tic->cart.banks[0].tiles, &Tic->cart.banks[0].palette);
    assert(Sprite_.blit.mode == tic_bpp_4);

    puts("bpp ok");
}

int main(void)
{
    Tic = tic_core_create(TIC80_SAMPLERATE, TIC80_PIXEL_COLOR_RGBA8888);
    assert(Tic);

    testDrawUndo();
    testFill();
    testTools();
    testPaletteHex();
    testPaletteUndo();
    testPaletteSliderUndo();
    testPaletteClipboard();
    testScroll();
    testCanvasSizeButtons();
    testBrushMarker();
    testCanvasJump();
    testSheetPages();
    testSheetEdgeWalk();
    testSheetKeys();
    testCtrlRightPick();
    testSelectionClipboard();
    testSelectionFlip();
    testSelectionUndo();
    testSelectionToolSwitch();
    testClipboardShape();
    testFlagsOnly4bpp();
    testFlagsHex();
    testGesture();
    testPointerOwned();
    testTooltip();
    testScanline();
    testBpp();

    free(Clipboard);
    tic_core_close(Tic);

    return 0;
}
