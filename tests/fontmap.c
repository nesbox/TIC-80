/* The font's code point table: both lookups against the regular face, and the
 * UTF-8 conversion against fixed byte strings, with no runtime. */
#include "core/core.h"
#include "fontmap.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void expectSlots(const char* text, const char* expected, s32 size)
{
    char* copy = tic_font_slots_from_utf8(text);
    assert(copy);
    assert((s32)strlen(copy) == size);
    assert(memcmp(copy, expected, size) == 0);
    assert(copy[size] == 0);
    free(copy);
}

static void expectUnchanged(const char* text)
{
    assert(tic_font_slots_from_utf8(text) == NULL);
}

static void testTable(tic_mem* tic)
{
    s32 count = 0;
    const tic_font_symbol* symbols = tic_font_symbols(&count);

    assert(symbols);
    assert(count == 127);

    // The forward table is sorted, unique and inside the extension.
    bool used[TIC_FONT_CHARS] = {0};

    for(s32 i = 0; i < count; i++)
    {
        const u32 codepoint = symbols[i].codepoint;
        const u8 slot = symbols[i].slot;

        assert(slot >= 0x7F && slot < TIC_FONT_SLOT_NONE);
        assert(!used[slot]);
        used[slot] = true;

        if(i)
            assert(symbols[i - 1].codepoint < codepoint);

        // Both lookups answer for the entry.
        assert(tic_font_slot(codepoint) == slot);
        assert(tic_font_codepoint(slot) == codepoint);

        // A forward slot has ink in the regular face.
        const u8* glyph = &tic->ram->font.data[slot * BITS_IN_BYTE];
        bool ink = false;

        for(s32 row = 0; row < BITS_IN_BYTE; row++)
            ink = ink || glyph[row];

        assert(ink);
    }

    // Every extension slot but the duplicate square has one entry.
    for(s32 slot = 0x7F; slot < TIC_FONT_SLOT_NONE; slot++)
        assert(used[slot] == (slot != 0x9E));

    // The duplicate square and the reserved cell.
    assert(tic_font_slot(0x25A0) == 0xFE);
    assert(tic_font_codepoint(0x9E) == 0x25A0);
    assert(tic_font_codepoint(0xFF) == 0);
    assert(tic_font_slot(0xFF) == TIC_FONT_SLOT_NONE);

    // ASCII slots are their own code point.
    assert(tic_font_codepoint('A') == 'A');
    assert(tic_font_codepoint(0x20) == 0x20);
    assert(tic_font_codepoint(0) == 0);

    // Samples of each part of the table.
    assert(tic_font_slot(0x2500) == 0xC4);
    assert(tic_font_slot(0x2588) == 0xDB);
    assert(tic_font_slot(0x00B0) == 0xF8);
    assert(tic_font_slot(0x2190) == 0x80);
    assert(tic_font_slot(0x2605) == 0x98);
    assert(tic_font_slot(0x2606) == 0x99);
    assert(tic_font_slot(0x2665) == 0x90);
    assert(tic_font_slot(0x2596) == 0xA0);
    assert(tic_font_slot(0x1F511) == 0xAA);
    assert(tic_font_slot(0x1FA99) == 0xAB);
    assert(tic_font_slot(0x1F48E) == 0xAC);
    assert(tic_font_slot(0x1F480) == 0xAD);
    assert(tic_font_slot(0x1F5E1) == 0xAE);
    assert(tic_font_slot(0x1F6E1) == 0xAF);

    // Code points the font does not draw.
    assert(tic_font_slot(0x00B3) == TIC_FONT_SLOT_NONE);
    assert(tic_font_slot(0x1F600) == TIC_FONT_SLOT_NONE);
    assert(tic_font_slot(0x0A) == TIC_FONT_SLOT_NONE);
}

static void testConversion(void)
{
    // ASCII alone needs no copy.
    expectUnchanged("print A");
    expectUnchanged("");
    expectUnchanged(NULL);

    // A box character is one slot, not its three UTF-8 bytes.
    expectSlots("\xE2\x94\x82", "\xB3", 1);

    // A code point the font lacks draws the fallback, not a slot escape.
    expectSlots("\xC2\xB3", "?", 1);
    expectSlots("\xC3\xA9", "?", 1);
    expectSlots("\xE2\x82\xAC", "?", 1);

    // A 4-byte icon, with and without its variation selectors.
    expectSlots("\xF0\x9F\x94\x91", "\xAA", 1);
    expectSlots("\xF0\x9F\x94\x91\xEF\xB8\x8F", "\xAA", 1);
    expectSlots("\xF0\x9F\x94\x91\xEF\xB8\x8E", "\xAA", 1);
    expectSlots("\xF0\x9F\x9B\xA1\xEF\xB8\x8F", "\xAF", 1);

    // ASCII around mapped characters.
    static const char Text[] = {'A', (char)0xE2, (char)0x94, (char)0x82, 'B', 0};
    static const char Slots[] = {'A', (char)0xB3, 'B', 0};
    expectSlots(Text, Slots, 3);

    // Invalid UTF-8 keeps its bytes; so does text that mixes it with mapped.
    expectUnchanged("\xC2");
    static const char LoneLead[] = {(char)0xC2, 'A', 0};
    expectUnchanged(LoneLead);
    expectUnchanged("\x80");
    expectUnchanged("\xE2\x94");
    expectUnchanged("\xC0\xB3");
    expectUnchanged("\xED\xA0\x80");
    expectUnchanged("\xE0\x80\x80");
    expectUnchanged("\xE0\x9F\xBF");
    expectUnchanged("\xF0\x8F\xBF\xBF");
    expectUnchanged("\xF4\x90\x80\x80");
    expectUnchanged("\xF5\x80\x80\x80");
    expectUnchanged("\xF0\x9F\x94");
    expectSlots("\xF4\x8F\xBF\xBF", "?", 1);
    static const char Mixed[] = {(char)0xC2, (char)0xE2, (char)0x94, (char)0x82, 0};
    static const char Mapped[] = {(char)0xC2, (char)0xB3, 0};
    expectSlots(Mixed, Mapped, 2);
    expectSlots("\xE2\x94\x82\xC2", "\xB3\xC2", 2);

    // A lone selector is dropped.
    expectSlots("\xEF\xB8\x8F", "", 0);
    expectSlots("\xEF\xB8\x8E", "", 0);
}

// The byte-level decoder and encoder the editor, console and picker share.
static void testDecode(void)
{
    char out[8];
    u32 codepoint = 0;

    assert(tic_font_utf8_next("A", 1, &codepoint) == 1 && codepoint == 'A');
    assert(tic_font_utf8_next("\xE2\x94\x82", 4, &codepoint) == 3 && codepoint == 0x2502);
    assert(tic_font_utf8_next("\xF0\x9F\x94\x91", 4, &codepoint) == 4 && codepoint == 0x1F511);
    assert(tic_font_utf8_next("\x80", 1, &codepoint) == 1 && codepoint == 0xFFFD);
    assert(tic_font_utf8_next("\xE2\x94", 2, &codepoint) == 1 && codepoint == 0xFFFD);

    assert(tic_font_utf8_encode('A', out) == 1 && out[0] == 'A');
    assert(tic_font_utf8_encode(0x00B3, out) == 2 && memcmp(out, "\xC2\xB3", 2) == 0);
    assert(tic_font_utf8_encode(0x2502, out) == 3 && memcmp(out, "\xE2\x94\x82", 3) == 0);
    assert(tic_font_utf8_encode(0x1F511, out) == 4 && memcmp(out, "\xF0\x9F\x94\x91", 4) == 0);
}

int main(void)
{
    tic_mem* tic = tic_core_create(TIC80_SAMPLERATE, TIC80_PIXEL_COLOR_RGBA8888);
    assert(tic);

    testTable(tic);
    puts("fontmap table ok");

    testConversion();
    puts("fontmap conversion ok");

    testDecode();
    puts("fontmap decode ok");

    tic_core_close(tic);
    puts("fontmap ok");
    return 0;
}
