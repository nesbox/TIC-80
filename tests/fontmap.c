/* The font's 160-character table: both lookups against the regular face, the
 * UTF-8 helpers and the font() byte escape, with no runtime. */
#include "core/core.h"
#include "fontmap.h"
#include "tools.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void testTable(tic_mem* tic)
{
    s32 count = 0;
    const tic_font_symbol* symbols = tic_font_symbols(&count);

    assert(symbols);
    assert(count == 160);

    // The forward table is sorted, unique and inside the collection cells.
    bool used[TIC_FONT_CHARS] = {0};

    for(s32 i = 0; i < count; i++)
    {
        const u32 codepoint = symbols[i].codepoint;
        const u8 slot = symbols[i].slot;

        assert((slot < 32) || (slot >= 0x7F && slot < TIC_FONT_SLOT_NONE));
        assert(!used[slot]);
        used[slot] = true;

        if(i)
            assert(symbols[i - 1].codepoint < codepoint);

        // Both lookups answer for the entry.
        assert(tic_font_slot(codepoint) == slot);
        assert(tic_font_codepoint(slot) == codepoint);

        // Every forward cell has ink in the regular face.
        const u8* glyph = &tic->ram->font.data[slot * BITS_IN_BYTE];
        bool ink = false;

        for(s32 row = 0; row < BITS_IN_BYTE; row++)
            ink = ink || glyph[row];

        assert(ink);
    }

    // The 32 control cells and the 128 extension cells are all used.
    for(s32 slot = 0; slot < 32; slot++)
        assert(used[slot]);

    for(s32 slot = 0x7F; slot < TIC_FONT_SLOT_NONE; slot++)
        assert(used[slot]);

    // ASCII is its own cell; the control code points and 0xFF have none.
    assert(tic_font_slot('A') == 'A');
    assert(tic_font_slot(0x20) == 0x20);
    assert(tic_font_slot(0x0A) == TIC_FONT_SLOT_NONE);
    assert(tic_font_slot(0x09) == TIC_FONT_SLOT_NONE);
    assert(tic_font_slot(0xFF) == TIC_FONT_SLOT_NONE);
    assert(tic_font_codepoint('A') == 'A');
    assert(tic_font_codepoint(0x20) == 0x20);
    assert(tic_font_codepoint(0xFF) == 0);

    // Samples of each collection category, in list order.
    assert(tic_font_slot(0x2500) == 0);     // light horizontal
    assert(tic_font_slot(0x2502) == 1);     // light vertical
    assert(tic_font_slot(0x2554) == 13);    // double top-left
    assert(tic_font_slot(0x2588) == 0x9D);  // full block
    assert(tic_font_slot(0x2596) == 0xA7);  // quadrant
    assert(tic_font_slot(0x2190) == 0xB1);  // left arrow
    assert(tic_font_slot(0x25A0) == 0xC1);  // filled square
    assert(tic_font_slot(0x1F511) == 0xD5); // key
    assert(tic_font_slot(0x1F512) == 0xF2); // lock
    assert(tic_font_slot(0x00B1) == 0xF3);  // plus-minus
    assert(tic_font_slot(0x00B7) == 0xFE);  // middle dot

    assert(tic_font_codepoint(0) == 0x2500);
    assert(tic_font_codepoint(13) == 0x2554);
    assert(tic_font_codepoint(0x9D) == 0x2588);
    assert(tic_font_codepoint(0xFE) == 0x00B7);

    // A code point the collection does not draw.
    assert(tic_font_slot(0x00B3) == TIC_FONT_SLOT_NONE);
    assert(tic_font_slot(0x0400) == TIC_FONT_SLOT_NONE);
    assert(tic_font_slot(0x1F600) == TIC_FONT_SLOT_NONE);
}

// The byte-level decoder, length and encoder the editor, console and picker share.
static void testDecode(void)
{
    char out[8];
    u32 codepoint = 0;

    assert(tic_font_utf8_next("A", 1, &codepoint) == 1 && codepoint == 'A');
    assert(tic_font_utf8_next("\xE2\x94\x82", 4, &codepoint) == 3 && codepoint == 0x2502);
    assert(tic_font_utf8_next("\xF0\x9F\x94\x91", 4, &codepoint) == 4 && codepoint == 0x1F511);
    assert(tic_font_utf8_next("\x80", 1, &codepoint) == 1 && codepoint == 0xFFFD);
    assert(tic_font_utf8_next("\xE2\x94", 2, &codepoint) == 1 && codepoint == 0xFFFD);

    assert(tic_font_utf8_length("A") == 1);
    assert(tic_font_utf8_length("\xC2\xB3") == 2);
    assert(tic_font_utf8_length("\xE2\x94\x82") == 3);
    assert(tic_font_utf8_length("\xF0\x9F\x94\x91") == 4);
    assert(tic_font_utf8_length("\x80") == 1);
    assert(tic_font_utf8_length("\xE2\x94") == 1);
    assert(tic_font_utf8_length("\xC0\xB3") == 1);
    assert(tic_font_utf8_length("\xED\xA0\x80") == 1);

    assert(tic_font_utf8_encode('A', out) == 1 && out[0] == 'A');
    assert(tic_font_utf8_encode(0x00B1, out) == 2 && memcmp(out, "\xC2\xB1", 2) == 0);
    assert(tic_font_utf8_encode(0x2502, out) == 3 && memcmp(out, "\xE2\x94\x82", 3) == 0);
    assert(tic_font_utf8_encode(0x1F511, out) == 4 && memcmp(out, "\xF0\x9F\x94\x91", 4) == 0);
}

// font()'s byte string: a Latin-1 code point becomes its byte; other text passes.
static void testFontBytes(void)
{
    char* bytes = tic_tool_utf8_latin1("\xC2\xB3");
    assert(bytes && (u8)bytes[0] == 0xB3 && bytes[1] == 0);
    free(bytes);

    bytes = tic_tool_utf8_latin1("A\xC3\xA9");
    assert(bytes && bytes[0] == 'A' && (u8)bytes[1] == 0xE9 && bytes[2] == 0);
    free(bytes);

    bytes = tic_tool_utf8_latin1("\xE2\x94\x82");
    assert(bytes && memcmp(bytes, "\xE2\x94\x82", 3) == 0 && bytes[3] == 0);
    free(bytes);

    bytes = tic_tool_utf8_latin1(NULL);
    assert(!bytes);
}

int main(void)
{
    tic_mem* tic = tic_core_create(TIC80_SAMPLERATE, TIC80_PIXEL_COLOR_RGBA8888);
    assert(tic);

    testTable(tic);
    puts("fontmap table ok");

    testDecode();
    puts("fontmap decode ok");

    testFontBytes();
    puts("fontmap font bytes ok");

    tic_core_close(tic);
    puts("fontmap ok");
    return 0;
}
