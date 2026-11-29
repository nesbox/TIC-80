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

// The 160 collection characters, sorted by code point. Cell 0xFF is never a
// glyph; ASCII is its own cell and the control code points are not in the table.
static const tic_font_symbol FontMap[] =
    {
        {0x00B0, 0xFB},  // °
        {0x00B1, 0xF3},  // ±
        {0x00B2, 0xFD},  // ²
        {0x00B7, 0xFE},  // ·
        {0x00D7, 0xF4},  // ×
        {0x00F7, 0xF5},  // ÷
        {0x2190, 0xB1},  // ←
        {0x2191, 0xB2},  // ↑
        {0x2192, 0xB3},  // →
        {0x2193, 0xB4},  // ↓
        {0x2194, 0xB5},  // ↔
        {0x2195, 0xB6},  // ↕
        {0x2196, 0xB7},  // ↖
        {0x2197, 0xB8},  // ↗
        {0x2198, 0xB9},  // ↘
        {0x2199, 0xBA},  // ↙
        {0x21BA, 0xBF},  // ↺
        {0x21BB, 0xC0},  // ↻
        {0x221A, 0xFC},  // √
        {0x221E, 0xFA},  // ∞
        {0x2248, 0xF8},  // ≈
        {0x2260, 0xF9},  // ≠
        {0x2264, 0xF7},  // ≤
        {0x2265, 0xF6},  // ≥
        {0x23F1, 0xE6},  // ⏱
        {0x2500, 0x00},  // ─
        {0x2501, 0x87},  // ━
        {0x2502, 0x01},  // │
        {0x2503, 0x88},  // ┃
        {0x250C, 0x02},  // ┌
        {0x250F, 0x89},  // ┏
        {0x2510, 0x03},  // ┐
        {0x2513, 0x8A},  // ┓
        {0x2514, 0x04},  // └
        {0x2517, 0x8B},  // ┗
        {0x2518, 0x05},  // ┘
        {0x251B, 0x8C},  // ┛
        {0x251C, 0x06},  // ├
        {0x2523, 0x8D},  // ┣
        {0x2524, 0x07},  // ┤
        {0x252B, 0x8E},  // ┫
        {0x252C, 0x08},  // ┬
        {0x2533, 0x8F},  // ┳
        {0x2534, 0x09},  // ┴
        {0x253B, 0x90},  // ┻
        {0x253C, 0x0A},  // ┼
        {0x254B, 0x91},  // ╋
        {0x2550, 0x0B},  // ═
        {0x2551, 0x0C},  // ║
        {0x2552, 0x16},  // ╒
        {0x2553, 0x17},  // ╓
        {0x2554, 0x0D},  // ╔
        {0x2555, 0x18},  // ╕
        {0x2556, 0x19},  // ╖
        {0x2557, 0x0E},  // ╗
        {0x2558, 0x1A},  // ╘
        {0x2559, 0x1B},  // ╙
        {0x255A, 0x0F},  // ╚
        {0x255B, 0x1C},  // ╛
        {0x255C, 0x1D},  // ╜
        {0x255D, 0x10},  // ╝
        {0x255E, 0x1E},  // ╞
        {0x255F, 0x1F},  // ╟
        {0x2560, 0x11},  // ╠
        {0x2561, 0x7F},  // ╡
        {0x2562, 0x80},  // ╢
        {0x2563, 0x12},  // ╣
        {0x2564, 0x81},  // ╤
        {0x2565, 0x82},  // ╥
        {0x2566, 0x13},  // ╦
        {0x2567, 0x83},  // ╧
        {0x2568, 0x84},  // ╨
        {0x2569, 0x14},  // ╩
        {0x256A, 0x85},  // ╪
        {0x256B, 0x86},  // ╫
        {0x256C, 0x15},  // ╬
        {0x256D, 0x92},  // ╭
        {0x256E, 0x93},  // ╮
        {0x256F, 0x94},  // ╯
        {0x2570, 0x95},  // ╰
        {0x2571, 0x9A},  // ╱
        {0x2572, 0x9B},  // ╲
        {0x2573, 0x9C},  // ╳
        {0x2574, 0x96},  // ╴
        {0x2575, 0x97},  // ╵
        {0x2576, 0x98},  // ╶
        {0x2577, 0x99},  // ╷
        {0x2580, 0x9E},  // ▀
        {0x2581, 0xA5},  // ▁
        {0x2584, 0x9F},  // ▄
        {0x2588, 0x9D},  // █
        {0x258C, 0xA0},  // ▌
        {0x2590, 0xA1},  // ▐
        {0x2591, 0xA2},  // ░
        {0x2592, 0xA3},  // ▒
        {0x2593, 0xA4},  // ▓
        {0x2594, 0xA6},  // ▔
        {0x2596, 0xA7},  // ▖
        {0x2597, 0xA8},  // ▗
        {0x2598, 0xA9},  // ▘
        {0x2599, 0xAA},  // ▙
        {0x259A, 0xAB},  // ▚
        {0x259B, 0xAC},  // ▛
        {0x259C, 0xAD},  // ▜
        {0x259D, 0xAE},  // ▝
        {0x259E, 0xAF},  // ▞
        {0x259F, 0xB0},  // ▟
        {0x25A0, 0xC1},  // ■
        {0x25A1, 0xC2},  // □
        {0x25B2, 0xBD},  // ▲
        {0x25B3, 0xD3},  // △
        {0x25BA, 0xBC},  // ►
        {0x25BC, 0xBE},  // ▼
        {0x25BD, 0xD4},  // ▽
        {0x25C4, 0xBB},  // ◄
        {0x25C6, 0xC5},  // ◆
        {0x25C7, 0xC6},  // ◇
        {0x25CB, 0xC4},  // ○
        {0x25CF, 0xC3},  // ●
        {0x2600, 0xE8},  // ☀
        {0x2601, 0xEA},  // ☁
        {0x2605, 0xC7},  // ★
        {0x2606, 0xC8},  // ☆
        {0x263A, 0xCF},  // ☺
        {0x263B, 0xD0},  // ☻
        {0x263E, 0xE9},  // ☾
        {0x2660, 0xCA},  // ♠
        {0x2663, 0xCB},  // ♣
        {0x2665, 0xC9},  // ♥
        {0x2666, 0xCC},  // ♦
        {0x266A, 0xCD},  // ♪
        {0x266B, 0xCE},  // ♫
        {0x2691, 0xEC},  // ⚑
        {0x2692, 0xEE},  // ⚒
        {0x26A1, 0xE7},  // ⚡
        {0x26CF, 0xEF},  // ⛏
        {0x26F0, 0xEB},  // ⛰
        {0x2713, 0xD1},  // ✓
        {0x2717, 0xD2},  // ✗
        {0x1F332, 0xDF}, // 🌲
        {0x1F3AE, 0xE4}, // 🎮
        {0x1F3E0, 0xE0}, // 🏠
        {0x1F3F9, 0xF0}, // 🏹
        {0x1F451, 0xED}, // 👑
        {0x1F480, 0xD8}, // 💀
        {0x1F48E, 0xD7}, // 💎
        {0x1F4A3, 0xDC}, // 💣
        {0x1F4A7, 0xDE}, // 💧
        {0x1F4DC, 0xE3}, // 📜
        {0x1F4E6, 0xE2}, // 📦
        {0x1F50A, 0xE5}, // 🔊
        {0x1F511, 0xD5}, // 🔑
        {0x1F512, 0xF2}, // 🔒
        {0x1F525, 0xDD}, // 🔥
        {0x1F5B1, 0xF1}, // 🖱
        {0x1F5E1, 0xD9}, // 🗡
        {0x1F6AA, 0xE1}, // 🚪
        {0x1F6E1, 0xDA}, // 🛡
        {0x1F9EA, 0xDB}, // 🧪
        {0x1FA99, 0xD6}, // 🪙
};

static_assert(COUNT_OF(FontMap) == 160, "font map entries");

// Cell -> character: 0-31 and 127-254 are the collection in list order, 32-126
// are ASCII themselves, 255 is the width/height pair.
static const u32 SlotCodes[] =
    {
        0x2500,  // ─
        0x2502,  // │
        0x250C,  // ┌
        0x2510,  // ┐
        0x2514,  // └
        0x2518,  // ┘
        0x251C,  // ├
        0x2524,  // ┤
        0x252C,  // ┬
        0x2534,  // ┴
        0x253C,  // ┼
        0x2550,  // ═
        0x2551,  // ║
        0x2554,  // ╔
        0x2557,  // ╗
        0x255A,  // ╚
        0x255D,  // ╝
        0x2560,  // ╠
        0x2563,  // ╣
        0x2566,  // ╦
        0x2569,  // ╩
        0x256C,  // ╬
        0x2552,  // ╒
        0x2553,  // ╓
        0x2555,  // ╕
        0x2556,  // ╖
        0x2558,  // ╘
        0x2559,  // ╙
        0x255B,  // ╛
        0x255C,  // ╜
        0x255E,  // ╞
        0x255F,  // ╟
        0x0020,  //
        0x0021,  // !
        0x0022,  // "
        0x0023,  // #
        0x0024,  // $
        0x0025,  // %
        0x0026,  // &
        0x0027,  // '
        0x0028,  // (
        0x0029,  // )
        0x002A,  // *
        0x002B,  // +
        0x002C,  // ,
        0x002D,  // -
        0x002E,  // .
        0x002F,  // /
        0x0030,  // 0
        0x0031,  // 1
        0x0032,  // 2
        0x0033,  // 3
        0x0034,  // 4
        0x0035,  // 5
        0x0036,  // 6
        0x0037,  // 7
        0x0038,  // 8
        0x0039,  // 9
        0x003A,  // :
        0x003B,  // ;
        0x003C,  // <
        0x003D,  // =
        0x003E,  // >
        0x003F,  // ?
        0x0040,  // @
        0x0041,  // A
        0x0042,  // B
        0x0043,  // C
        0x0044,  // D
        0x0045,  // E
        0x0046,  // F
        0x0047,  // G
        0x0048,  // H
        0x0049,  // I
        0x004A,  // J
        0x004B,  // K
        0x004C,  // L
        0x004D,  // M
        0x004E,  // N
        0x004F,  // O
        0x0050,  // P
        0x0051,  // Q
        0x0052,  // R
        0x0053,  // S
        0x0054,  // T
        0x0055,  // U
        0x0056,  // V
        0x0057,  // W
        0x0058,  // X
        0x0059,  // Y
        0x005A,  // Z
        0x005B,  // [
        0x005C,  // backslash
        0x005D,  // ]
        0x005E,  // ^
        0x005F,  // _
        0x0060,  // `
        0x0061,  // a
        0x0062,  // b
        0x0063,  // c
        0x0064,  // d
        0x0065,  // e
        0x0066,  // f
        0x0067,  // g
        0x0068,  // h
        0x0069,  // i
        0x006A,  // j
        0x006B,  // k
        0x006C,  // l
        0x006D,  // m
        0x006E,  // n
        0x006F,  // o
        0x0070,  // p
        0x0071,  // q
        0x0072,  // r
        0x0073,  // s
        0x0074,  // t
        0x0075,  // u
        0x0076,  // v
        0x0077,  // w
        0x0078,  // x
        0x0079,  // y
        0x007A,  // z
        0x007B,  // {
        0x007C,  // |
        0x007D,  // }
        0x007E,  // ~
        0x2561,  // ╡
        0x2562,  // ╢
        0x2564,  // ╤
        0x2565,  // ╥
        0x2567,  // ╧
        0x2568,  // ╨
        0x256A,  // ╪
        0x256B,  // ╫
        0x2501,  // ━
        0x2503,  // ┃
        0x250F,  // ┏
        0x2513,  // ┓
        0x2517,  // ┗
        0x251B,  // ┛
        0x2523,  // ┣
        0x252B,  // ┫
        0x2533,  // ┳
        0x253B,  // ┻
        0x254B,  // ╋
        0x256D,  // ╭
        0x256E,  // ╮
        0x256F,  // ╯
        0x2570,  // ╰
        0x2574,  // ╴
        0x2575,  // ╵
        0x2576,  // ╶
        0x2577,  // ╷
        0x2571,  // ╱
        0x2572,  // ╲
        0x2573,  // ╳
        0x2588,  // █
        0x2580,  // ▀
        0x2584,  // ▄
        0x258C,  // ▌
        0x2590,  // ▐
        0x2591,  // ░
        0x2592,  // ▒
        0x2593,  // ▓
        0x2581,  // ▁
        0x2594,  // ▔
        0x2596,  // ▖
        0x2597,  // ▗
        0x2598,  // ▘
        0x2599,  // ▙
        0x259A,  // ▚
        0x259B,  // ▛
        0x259C,  // ▜
        0x259D,  // ▝
        0x259E,  // ▞
        0x259F,  // ▟
        0x2190,  // ←
        0x2191,  // ↑
        0x2192,  // →
        0x2193,  // ↓
        0x2194,  // ↔
        0x2195,  // ↕
        0x2196,  // ↖
        0x2197,  // ↗
        0x2198,  // ↘
        0x2199,  // ↙
        0x25C4,  // ◄
        0x25BA,  // ►
        0x25B2,  // ▲
        0x25BC,  // ▼
        0x21BA,  // ↺
        0x21BB,  // ↻
        0x25A0,  // ■
        0x25A1,  // □
        0x25CF,  // ●
        0x25CB,  // ○
        0x25C6,  // ◆
        0x25C7,  // ◇
        0x2605,  // ★
        0x2606,  // ☆
        0x2665,  // ♥
        0x2660,  // ♠
        0x2663,  // ♣
        0x2666,  // ♦
        0x266A,  // ♪
        0x266B,  // ♫
        0x263A,  // ☺
        0x263B,  // ☻
        0x2713,  // ✓
        0x2717,  // ✗
        0x25B3,  // △
        0x25BD,  // ▽
        0x1F511, // 🔑
        0x1FA99, // 🪙
        0x1F48E, // 💎
        0x1F480, // 💀
        0x1F5E1, // 🗡
        0x1F6E1, // 🛡
        0x1F9EA, // 🧪
        0x1F4A3, // 💣
        0x1F525, // 🔥
        0x1F4A7, // 💧
        0x1F332, // 🌲
        0x1F3E0, // 🏠
        0x1F6AA, // 🚪
        0x1F4E6, // 📦
        0x1F4DC, // 📜
        0x1F3AE, // 🎮
        0x1F50A, // 🔊
        0x23F1,  // ⏱
        0x26A1,  // ⚡
        0x2600,  // ☀
        0x263E,  // ☾
        0x2601,  // ☁
        0x26F0,  // ⛰
        0x2691,  // ⚑
        0x1F451, // 👑
        0x2692,  // ⚒
        0x26CF,  // ⛏
        0x1F3F9, // 🏹
        0x1F5B1, // 🖱
        0x1F512, // 🔒
        0x00B1,  // ±
        0x00D7,  // ×
        0x00F7,  // ÷
        0x2265,  // ≥
        0x2264,  // ≤
        0x2248,  // ≈
        0x2260,  // ≠
        0x221E,  // ∞
        0x00B0,  // °
        0x221A,  // √
        0x00B2,  // ²
        0x00B7,  // ·
        0x0000,  // ?
};

static_assert(COUNT_OF(SlotCodes) == TIC_FONT_CHARS, "font slot codes");

const tic_font_symbol* tic_font_symbols(s32* count)
{
    *count = COUNT_OF(FontMap);
    return FontMap;
}

u8 tic_font_slot(u32 codepoint)
{
    if(codepoint >= 0x20 && codepoint <= 0x7E)
        return (u8)codepoint;

    if(codepoint < 0x20)
        return TIC_FONT_SLOT_NONE;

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
    return SlotCodes[slot];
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

s32 tic_font_utf8_length(const char* text)
{
    if((u8)text[0] < 0x80)
        return 1;

    u32 codepoint = 0;
    const s32 length = decodeUtf8((const u8*)text, 4, &codepoint);
    return length > 0 ? length : 1;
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
