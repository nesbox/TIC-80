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

#include "fontmap.h"
#include "tic_assert.h"

#include <stdlib.h>
#include <string.h>

// Sorted by code point: the duplicate square of slot 0x9E has no forward entry.
static const tic_font_symbol FontMap[] =
    {
        {0x00B0, 0xF8},
        {0x00B1, 0xF1},
        {0x00B2, 0xFD},
        {0x00B5, 0xE6},
        {0x00B7, 0xFA},
        {0x00DF, 0xE1},
        {0x00F7, 0xF6},
        {0x0393, 0xE2},
        {0x0398, 0xE9},
        {0x03A3, 0xE4},
        {0x03A6, 0xE8},
        {0x03A9, 0xEA},
        {0x03B1, 0xE0},
        {0x03B4, 0xEB},
        {0x03B5, 0xEE},
        {0x03C0, 0xE3},
        {0x03C3, 0xE5},
        {0x03C4, 0xE7},
        {0x03C6, 0xED},
        {0x207F, 0xFC},
        {0x2190, 0x80},
        {0x2191, 0x81},
        {0x2192, 0x82},
        {0x2193, 0x83},
        {0x2194, 0x84},
        {0x2195, 0x85},
        {0x2196, 0x86},
        {0x2197, 0x87},
        {0x2198, 0x88},
        {0x2199, 0x89},
        {0x2219, 0xF9},
        {0x221A, 0xFB},
        {0x221E, 0xEC},
        {0x2229, 0xEF},
        {0x2248, 0xF7},
        {0x2261, 0xF0},
        {0x2264, 0xF3},
        {0x2265, 0xF2},
        {0x2302, 0x7F},
        {0x2320, 0xF4},
        {0x2321, 0xF5},
        {0x2500, 0xC4},
        {0x2502, 0xB3},
        {0x250C, 0xDA},
        {0x2510, 0xBF},
        {0x2514, 0xC0},
        {0x2518, 0xD9},
        {0x251C, 0xC3},
        {0x2524, 0xB4},
        {0x252C, 0xC2},
        {0x2534, 0xC1},
        {0x253C, 0xC5},
        {0x2550, 0xCD},
        {0x2551, 0xBA},
        {0x2552, 0xD5},
        {0x2553, 0xD6},
        {0x2554, 0xC9},
        {0x2555, 0xB8},
        {0x2556, 0xB7},
        {0x2557, 0xBB},
        {0x2558, 0xD4},
        {0x2559, 0xD3},
        {0x255A, 0xC8},
        {0x255B, 0xBE},
        {0x255C, 0xBD},
        {0x255D, 0xBC},
        {0x255E, 0xC6},
        {0x255F, 0xC7},
        {0x2560, 0xCC},
        {0x2561, 0xB5},
        {0x2562, 0xB6},
        {0x2563, 0xB9},
        {0x2564, 0xD1},
        {0x2565, 0xD2},
        {0x2566, 0xCB},
        {0x2567, 0xCF},
        {0x2568, 0xD0},
        {0x2569, 0xCA},
        {0x256A, 0xD8},
        {0x256B, 0xD7},
        {0x256C, 0xCE},
        {0x2580, 0xDF},
        {0x2584, 0xDC},
        {0x2588, 0xDB},
        {0x258C, 0xDD},
        {0x2590, 0xDE},
        {0x2591, 0xB0},
        {0x2592, 0xB1},
        {0x2593, 0xB2},
        {0x2596, 0xA0},
        {0x2597, 0xA1},
        {0x2598, 0xA2},
        {0x2599, 0xA3},
        {0x259A, 0xA4},
        {0x259B, 0xA5},
        {0x259C, 0xA6},
        {0x259D, 0xA7},
        {0x259E, 0xA8},
        {0x259F, 0xA9},
        {0x25A0, 0xFE},
        {0x25A1, 0x9F},
        {0x25B2, 0x8C},
        {0x25BA, 0x8B},
        {0x25BC, 0x8D},
        {0x25C4, 0x8A},
        {0x25C6, 0x9C},
        {0x25C7, 0x9D},
        {0x25CB, 0x9B},
        {0x25CF, 0x9A},
        {0x2605, 0x98},
        {0x2606, 0x99},
        {0x263A, 0x96},
        {0x263B, 0x97},
        {0x2660, 0x91},
        {0x2663, 0x92},
        {0x2665, 0x90},
        {0x2666, 0x93},
        {0x266A, 0x94},
        {0x266B, 0x95},
        {0x2713, 0x8E},
        {0x2717, 0x8F},
        {0x1F480, 0xAD},
        {0x1F48E, 0xAC},
        {0x1F511, 0xAA},
        {0x1F5E1, 0xAE},
        {0x1F6E1, 0xAF},
        {0x1FA99, 0xAB},
};

static_assert(COUNT_OF(FontMap) == 127, "font map entries");

// Slot 0x7F at index 0; 0x9E answers the canonical square of CP437's 0xFE.
static const u32 SlotCodes[] =
    {
        0x2302, 0x2190, 0x2191, 0x2192, 0x2193, 0x2194, 0x2195, 0x2196,
        0x2197, 0x2198, 0x2199, 0x25C4, 0x25BA, 0x25B2, 0x25BC, 0x2713,
        0x2717, 0x2665, 0x2660, 0x2663, 0x2666, 0x266A, 0x266B, 0x263A,
        0x263B, 0x2605, 0x2606, 0x25CF, 0x25CB, 0x25C6, 0x25C7, 0x25A0,
        0x25A1, 0x2596, 0x2597, 0x2598, 0x2599, 0x259A, 0x259B, 0x259C,
        0x259D, 0x259E, 0x259F, 0x1F511, 0x1FA99, 0x1F48E, 0x1F480, 0x1F5E1,
        0x1F6E1, 0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562,
        0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B,
        0x2510, 0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E,
        0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C,
        0x2567, 0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553,
        0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590,
        0x2580, 0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5,
        0x03C4, 0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5,
        0x2229, 0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7,
        0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0};

const tic_font_symbol* tic_font_symbols(s32* count)
{
    *count = COUNT_OF(FontMap);
    return FontMap;
}

u8 tic_font_slot(u32 codepoint)
{
    s32 left = 0;
    s32 right = COUNT_OF(FontMap) - 1;

    while(left <= right)
    {
        const s32 middle = (left + right) / 2;

        if(FontMap[middle].codepoint == codepoint)
            return FontMap[middle].slot;

        if(FontMap[middle].codepoint < codepoint)
            left = middle + 1;
        else
            right = middle - 1;
    }

    return TIC_FONT_SLOT_NONE;
}

u32 tic_font_codepoint(u8 slot)
{
    if(slot < 0x7F)
        return slot;

    if(slot == TIC_FONT_SLOT_NONE)
        return 0;

    return SlotCodes[slot - 0x7F];
}

// Decodes one UTF-8 sequence; 0 when the bytes are not valid UTF-8.
static s32 decodeUtf8(const u8* text, s32 size, u32* codepoint)
{
    const u8 lead = text[0];
    s32 length;
    u32 min;
    u32 cp;

    if(lead >= 0xC2 && lead <= 0xDF)
    {
        length = 2;
        min = 0x80;
        cp = lead & 0x1F;
    }
    else if(lead >= 0xE0 && lead <= 0xEF)
    {
        length = 3;
        min = 0x800;
        cp = lead & 0x0F;
    }
    else if(lead >= 0xF0 && lead <= 0xF4)
    {
        length = 4;
        min = 0x10000;
        cp = lead & 0x07;
    }
    else
        return 0;

    if(length > size)
        return 0;

    for(s32 i = 1; i < length; i++)
    {
        if((text[i] & 0xC0) != 0x80)
            return 0;

        cp = (cp << 6) | (text[i] & 0x3F);
    }

    // Overlongs, surrogates and values past U+10FFFF are not UTF-8.
    if(cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        return 0;

    *codepoint = cp;
    return length;
}

s32 tic_font_utf8_next(const char* text, s32 size, u32* codepoint)
{
    if((u8)text[0] < 0x80)
    {
        *codepoint = (u8)text[0];
        return 1;
    }

    u32 cp = 0;
    const s32 length = decodeUtf8((const u8*)text, size, &cp);

    if(length <= 0)
    {
        *codepoint = 0xFFFD;
        return 1;
    }

    *codepoint = cp;
    return length;
}

s32 tic_font_utf8_encode(u32 codepoint, char* out)
{
    if(codepoint < 0x80)
    {
        out[0] = (char)codepoint;
        return 1;
    }

    if(codepoint < 0x800)
    {
        out[0] = (char)(0xC0 | (codepoint >> 6));
        out[1] = (char)(0x80 | (codepoint & 0x3F));
        return 2;
    }

    if(codepoint < 0x10000)
    {
        out[0] = (char)(0xE0 | (codepoint >> 12));
        out[1] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
        out[2] = (char)(0x80 | (codepoint & 0x3F));
        return 3;
    }

    out[0] = (char)(0xF0 | (codepoint >> 18));
    out[1] = (char)(0x80 | ((codepoint >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
    out[3] = (char)(0x80 | (codepoint & 0x3F));
    return 4;
}

char* tic_font_slots_from_utf8(const char* text)
{
    if(!text)
        return NULL;

    const u8* src = (const u8*)text;
    const s32 size = (s32)strlen(text);
    char* slots = NULL;
    s32 out = 0;

    for(s32 i = 0; i < size;)
    {
        const u8 byte = src[i];
        u32 codepoint = 0;
        const s32 length = byte < 0x80 ? 1 : decodeUtf8(src + i, size - i, &codepoint);

        if(length <= 1)
        {
            // ASCII and invalid bytes keep their byte.
            if(slots)
                slots[out++] = (char)byte;

            i++;
            continue;
        }

        // The first valid sequence forces the copy; its prefix was ASCII or invalid.
        if(!slots)
        {
            if(!(slots = malloc(size + 1)))
                return NULL;

            memcpy(slots, text, i);
            out = i;
        }

        if(codepoint != 0xFE0E && codepoint != 0xFE0F)
        {
            const u8 slot = tic_font_slot(codepoint);
            slots[out++] = slot == TIC_FONT_SLOT_NONE ? '?' : (char)slot;
        }

        i += length;
    }

    if(slots)
        slots[out] = 0;

    return slots;
}
