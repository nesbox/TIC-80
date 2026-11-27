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

#include "core/core.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <math.h>

#include "tools.h"
#include "wren.h"

extern bool parse_note(const char* noteStr, s32* note, s32* octave);

// Whether the cart defines OVR(). Wren has no reflection over methods and the
// prelude gives every cart an empty OVR(), so the source is what answers — and
// it can only be wrong in the harmless direction: a cart that never spells
// `OVR(` cannot define the method the call handle resolves, so a missed match
// means the shim runs when it need not (the old behavior), never that a
// cart's overlay goes uncalled.
static bool hasOvrCallback(const char* code)
{
    for(const char* p = code; (p = strstr(p, "OVR")); p += 3)
    {
        if(p != code && (isalnum((u8)p[-1]) || p[-1] == '_'))
            continue;

        const char* q = p + 3;

        while(*q == ' ' || *q == '\t')
            q++;

        if(*q++ != '(')
            continue;

        while(*q == ' ' || *q == '\t')
            q++;

        return *q == ')';
    }

    return false;
}

static bool cartHasOvr = false;

static WrenHandle* game_class = NULL;
static WrenHandle* new_handle = NULL;
static WrenHandle* update_handle = NULL;
static WrenHandle* boot_handle = NULL;
static WrenHandle* scanline_handle = NULL;
static WrenHandle* border_handle = NULL;
static WrenHandle* menu_handle = NULL;
static WrenHandle* overline_handle = NULL;

static bool loaded = false;

static char const* tic_wren_api = "\n\
class TIC {\n\
    foreign static btn()\n\
    foreign static btn(id)\n\
    foreign static btnp()\n\
    foreign static btnp(id)\n\
    foreign static btnp(id, hold, period)\n\
    foreign static btnr()\n\
    foreign static btnr(id)\n\
    foreign static key()\n\
    foreign static key(id)\n\
    foreign static keyp()\n\
    foreign static keyp(id)\n\
    foreign static keyp(id, hold, period)\n\
    foreign static keyr()\n\
    foreign static keyr(id)\n\
    foreign static mouse()\n\
    foreign static font(text)\n\
    foreign static font(text, x, y)\n\
    foreign static font(text, x, y, alpha_color)\n\
    foreign static font(text, x, y, alpha_color, w, h)\n\
    foreign static font(text, x, y, alpha_color, w, h, fixed)\n\
    foreign static font(text, x, y, alpha_color, w, h, fixed, scale)\n\
    foreign static spr(id)\n\
    foreign static spr(id, x, y)\n\
    foreign static spr(id, x, y, alpha_color)\n\
    foreign static spr(id, x, y, alpha_color, scale)\n\
    foreign static spr(id, x, y, alpha_color, scale, flip)\n\
    foreign static spr(id, x, y, alpha_color, scale, flip, rotate)\n\
    foreign static spr(id, x, y, alpha_color, scale, flip, rotate, cell_width, cell_height)\n\
    foreign static map()\n\
    foreign static map(cell_x, cell_y)\n\
    foreign static map(cell_x, cell_y, cell_w, cell_h)\n\
    foreign static map(cell_x, cell_y, cell_w, cell_h, x, y)\n\
    foreign static map(cell_x, cell_y, cell_w, cell_h, x, y, alpha_color)\n\
    foreign static map(cell_x, cell_y, cell_w, cell_h, x, y, alpha_color, scale)\n\
    foreign static mset(cell_x, cell_y)\n\
    foreign static mset(cell_x, cell_y, index)\n\
    foreign static mget(cell_x, cell_y)\n\
    "

#if defined(BUILD_DEPRECATED)
                                  "\
    foreign static textri(x1, y1, x2, y2, x3, y3, u1, v1, u2, v2, u3, v3)\n\
    foreign static textri(x1, y1, x2, y2, x3, y3, u1, v1, u2, v2, u3, v3, src)\n\
    foreign static textri(x1, y1, x2, y2, x3, y3, u1, v1, u2, v2, u3, v3, src, alpha_color)\n\
    "
#endif

                                  "\
    foreign static ttri(x1, y1, x2, y2, x3, y3, u1, v1, u2, v2, u3, v3)\n\
    foreign static ttri(x1, y1, x2, y2, x3, y3, u1, v1, u2, v2, u3, v3, src)\n\
    foreign static ttri(x1, y1, x2, y2, x3, y3, u1, v1, u2, v2, u3, v3, src, alpha_color)\n\
    foreign static ttri_depth()\n\
    foreign static ttri_depth(z1, z2, z3)\n\
    foreign static pix(x, y)\n\
    foreign static pix(x, y, color)\n\
    foreign static line(x0, y0, x1, y1, color)\n\
    foreign static circ(x, y, radius, color)\n\
    foreign static circb(x, y, radius, color)\n\
    foreign static elli(x, y, a, b, color)\n\
    foreign static ellib(x, y, a, b, color)\n\
    foreign static paint(x, y, color)\n\
    foreign static paint(x, y, color, bordercolor)\n\
    foreign static rect(x, y, w, h, color)\n\
    foreign static rectb(x, y, w, h, color)\n\
    foreign static rrect(x, y, w, h, color)\n\
    foreign static rrect(x, y, w, h, color, radius)\n\
    foreign static rrect(x, y, w, h, color, radius, exponent)\n\
    foreign static rrectb(x, y, w, h, color)\n\
    foreign static rrectb(x, y, w, h, color, radius)\n\
    foreign static rrectb(x, y, w, h, color, radius, exponent)\n\
    foreign static tri(x1, y1, x2, y2, x3, y3, color)\n\
    foreign static trib(x1, y1, x2, y2, x3, y3, color)\n\
    foreign static cls()\n\
    foreign static cls(color)\n\
    foreign static clip()\n\
    foreign static clip(x, y, w, h)\n\
    foreign static peek(addr)\n\
    foreign static poke(addr, val)\n\
    foreign static peek(addr, bits)\n\
    foreign static poke(addr, val, bits)\n\
    foreign static peek1(addr)\n\
    foreign static poke1(addr, val)\n\
    foreign static peek2(addr)\n\
    foreign static poke2(addr, val)\n\
    foreign static peek4(addr)\n\
    foreign static poke4(addr, val)\n\
    foreign static memcpy(dst, src, size)\n\
    foreign static memset(dst, src, size)\n\
    foreign static pmem(index)\n\
    foreign static pmem(index, val)\n\
    foreign static sfx(id)\n\
    foreign static sfx(id, note)\n\
    foreign static sfx(id, note, duration)\n\
    foreign static sfx(id, note, duration, channel)\n\
    foreign static sfx(id, note, duration, channel, volume)\n\
    foreign static sfx(id, note, duration, channel, volume, speed)\n\
    foreign static music()\n\
    foreign static music(track)\n\
    foreign static music(track, frame)\n\
    foreign static music(track, frame, row)\n\
    foreign static music(track, frame, row, loop)\n\
    foreign static music(track, frame, row, loop, sustain)\n\
    foreign static music(track, frame, row, loop, sustain, tempo)\n\
    foreign static music(track, frame, row, loop, sustain, tempo, speed)\n\
    foreign static time()\n\
    foreign static tstamp()\n\
    foreign static vbank()\n\
    foreign static vbank(bank)\n\
    foreign static sync()\n\
    foreign static sync(mask)\n\
    foreign static sync(mask, bank)\n\
    foreign static sync(mask, bank, tocart)\n\
    foreign static reset()\n\
    foreign static exit()\n\
    foreign static fft(start_freq)\n\
    foreign static fft(start_freq, end_freq)\n\
    foreign static vqt(bin)\n\
    foreign static vqts(bin)\n\
    foreign static vqtr(bin)\n\
    foreign static vqtrs(bin)\n\
    foreign static vqtw(bin)\n\
    foreign static vqtsw(bin)\n\
    foreign static vqtrw(bin)\n\
    foreign static vqtrsw(bin)\n\
    foreign static fftr(start_freq)\n\
    foreign static fftr(start_freq, end_freq)\n\
    foreign static fftrs(start_freq)\n\
    foreign static fftrs(start_freq, end_freq)\n\
    foreign static ffts(start_freq)\n\
    foreign static ffts(start_freq, end_freq)\n\
    foreign static map_width__\n\
    foreign static map_height__\n\
    foreign static spritesize__\n\
    foreign static print__(v, x, y, color, fixed, scale, alt)\n\
    foreign static trace__(msg, color)\n\
    foreign static spr__(id, x, y, alpha_color, scale, flip, rotate)\n\
    foreign static fget(index, flag)\n\
    foreign static fset(index, flag, val)\n\
    foreign static mgeti__(index)\n\
    static print() { }\n\
    static print(v) { TIC.print__(v.toString, 0, 0, 15, false, 1, false) }\n\
    static print(v,x,y) { TIC.print__(v.toString, x, y, 15, false, 1, false) }\n\
    static print(v,x,y,color) { TIC.print__(v.toString, x, y, color, false, 1, false) }\n\
    static print(v,x,y,color,fixed) { TIC.print__(v.toString, x, y, color, fixed, 1, false) }\n\
    static print(v,x,y,color,fixed,scale) { TIC.print__(v.toString, x, y, color, fixed, scale, false) }\n\
    static print(v,x,y,color,fixed,scale,alt) { TIC.print__(v.toString, x, y, color, fixed, scale, alt) }\n\
    static trace(v) { TIC.trace__(v.toString, 15) }\n\
    static trace(v,color) { TIC.trace__(v.toString, color) }\n\
    static map(cell_x, cell_y, cell_w, cell_h, x, y, alpha_color, scale, remap) {\n\
        var map_w = TIC.map_width__\n\
        var map_h = TIC.map_height__\n\
        var size = TIC.spritesize__ * scale\n\
        var jj = y\n\
        var ii = x\n\
        var flip = 0\n\
        var rotate = 0\n\
        for (j in cell_y...cell_y+cell_h) {\n\
            ii = x\n\
            for (i in cell_x...cell_x+cell_w) {\n\
                var mi = i\n\
                var mj = j\n\
                while(mi < 0) mi = mi + map_w\n\
                while(mj < 0) mj = mj + map_h\n\
                while(mi >= map_w) mi = mi - map_w\n\
                while(mj >= map_h) mj = mj - map_h\n\
                var index = mi + mj * map_w\n\
                var tile_index = TIC.mgeti__(index)\n\
                var ret = remap.call(tile_index, mi, mj)\n\
                if (ret.type == List) {\n\
                    tile_index = ret[0]\n\
                    flip = ret[1]\n\
                    rotate = ret[2]\n\
                } else if (ret.type == Num) {\n\
                    tile_index = ret\n\
                }\n\
                TIC.spr__(tile_index, ii, jj, alpha_color, scale, flip, rotate)\n\
                ii = ii + size\n\
            }\n\
            jj = jj + size\n\
        }\n\
    }\n\
    " TIC_FN "(){}\n\
    " BOOT_FN "(){}\n\
    " SCN_FN "(row){}\n\
    " BDR_FN "(row){}\n\
    " MENU_FN "(index){}\n\
    " OVR_FN "(){}\n\
}\n";

static inline void wrenError(WrenVM* vm, const char* msg)
{
    wrenEnsureSlots(vm, 1);
    wrenSetSlotString(vm, 0, msg);
    wrenAbortFiber(vm, 0);
}

static inline double getWrenDouble(WrenVM* vm, s32 index)
{
    if(wrenGetSlotType(vm, index) == WREN_TYPE_NUM)
        return wrenGetSlotDouble(vm, index);

    if(wrenGetSlotType(vm, index) == WREN_TYPE_STRING)
    {
        const char* text = wrenGetSlotString(vm, index);
        char* end = NULL;
        const double number = strtod(text, &end);

        while(isspace((unsigned char)*end))
            end++;

        if(end != text && *end == '\0' && isfinite(number))
            return number;
    }

    return 0;
}

static inline s32 getWrenNumber(WrenVM* vm, s32 index)
{
    return (s32)getWrenDouble(vm, index);
}

// The packed fill color uses the whole 32-bit range; an s32 intermediate would
// saturate where the value has the top bit set.
static inline u32 getWrenColor(WrenVM* vm, s32 index)
{
    return (u32)(s64)getWrenDouble(vm, index);
}

static inline bool isNumber(WrenVM* vm, s32 index)
{
    return wrenGetSlotType(vm, index) == WREN_TYPE_NUM;
}

static inline bool isString(WrenVM* vm, s32 index)
{
    return wrenGetSlotType(vm, index) == WREN_TYPE_STRING;
}

static inline bool isList(WrenVM* vm, s32 index)
{
    return wrenGetSlotType(vm, index) == WREN_TYPE_LIST;
}

static void closeWren(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;
    if(core->currentVM)
    {
        // release handles
        if(loaded)
        {
            wrenReleaseHandle(core->currentVM, new_handle);
            wrenReleaseHandle(core->currentVM, update_handle);
            wrenReleaseHandle(core->currentVM, boot_handle);
            wrenReleaseHandle(core->currentVM, scanline_handle);
            wrenReleaseHandle(core->currentVM, border_handle);
            wrenReleaseHandle(core->currentVM, menu_handle);
            wrenReleaseHandle(core->currentVM, overline_handle);
            if(game_class != NULL)
            {
                wrenReleaseHandle(core->currentVM, game_class);
            }
        }

        wrenFreeVM(core->currentVM);
        core->currentVM = NULL;
    }
    loaded = false;
    cartHasOvr = false;
}

static tic_core* getWrenCore(WrenVM* vm)
{
    tic_core* core = wrenGetUserData(vm);

    return core;
}

static void wren_map_width(WrenVM* vm)
{
    wrenSetSlotDouble(vm, 0, TIC_MAP_WIDTH);
}

static void wren_map_height(WrenVM* vm)
{
    wrenSetSlotDouble(vm, 0, TIC_MAP_HEIGHT);
}

static void wren_mgeti(WrenVM* vm)
{
    s32 index = getWrenNumber(vm, 1);

    if(index < 0 || index >= TIC_MAP_WIDTH * TIC_MAP_HEIGHT)
    {
        wrenSetSlotDouble(vm, 0, 0);
        return;
    }

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    wrenSetSlotDouble(vm, 0, *(tic->ram->map.data + index));
}

static void wren_spritesize(WrenVM* vm)
{
    wrenSetSlotDouble(vm, 0, TIC_SPRITESIZE);
}

static void wren_btn(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 top = wrenGetSlotCount(vm);

    if(top == 1)
    {
        wrenSetSlotDouble(vm, 0, core->api.btn(tic, -1));
    }
    else if(top == 2)
    {
        bool pressed = core->api.btn(tic, getWrenNumber(vm, 1) & 0x1f);
        wrenSetSlotBool(vm, 0, pressed);
    }
}

static void wren_btnp(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 top = wrenGetSlotCount(vm);

    if(top == 1)
    {
        wrenSetSlotDouble(vm, 0, core->api.btnp(tic, -1, -1, -1));
    }
    else if(top == 2)
    {
        s32 index = getWrenNumber(vm, 1) & 0x1f;

        wrenSetSlotBool(vm, 0, core->api.btnp(tic, index, -1, -1));
    }
    else if(top == 4)
    {
        s32 index = getWrenNumber(vm, 1) & 0x1f;
        u32 hold = getWrenNumber(vm, 2);
        u32 period = getWrenNumber(vm, 3);

        wrenSetSlotBool(vm, 0, core->api.btnp(tic, index, hold, period));
    }
}

static void wren_btnr(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 top = wrenGetSlotCount(vm);

    if(top == 1)
    {
        wrenSetSlotDouble(vm, 0, core->api.btnr(tic, -1));
    }
    else if(top == 2)
    {
        bool released = core->api.btnr(tic, getWrenNumber(vm, 1) & 0x1f);
        wrenSetSlotBool(vm, 0, released);
    }
}

static void wren_key(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = &core->memory;

    s32 top = wrenGetSlotCount(vm);

    if(top == 1)
    {
        wrenSetSlotBool(vm, 0, core->api.key(tic, tic_key_unknown));
    }
    else if(top == 2)
    {
        tic_key key = (tic_key)(getWrenNumber(vm, 1));

        if(key < tic_keys_count)
            wrenSetSlotBool(vm, 0, core->api.key(tic, key));
        else
        {
            wrenError(vm, "unknown keyboard code\n");
            return;
        }
    }
}

static void wren_keyp(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = &core->memory;

    s32 top = wrenGetSlotCount(vm);

    if(top == 1)
    {
        wrenSetSlotBool(vm, 0, core->api.keyp(tic, tic_key_unknown, -1, -1));
    }
    else
    {
        tic_key key = (tic_key)(getWrenNumber(vm, 1));

        if(key >= tic_keys_count)
        {
            wrenError(vm, "unknown keyboard code\n");
        }
        else
        {
            if(top == 2)
            {
                wrenSetSlotBool(vm, 0, core->api.keyp(tic, key, -1, -1));
            }
            else if(top == 4)
            {
                u32 hold = getWrenNumber(vm, 2);
                u32 period = getWrenNumber(vm, 3);

                wrenSetSlotBool(vm, 0, core->api.keyp(tic, key, hold, period));
            }
        }
    }
}

static void wren_keyr(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = &core->memory;

    s32 top = wrenGetSlotCount(vm);

    if(top == 1)
    {
        wrenSetSlotBool(vm, 0, core->api.keyr(tic, tic_key_unknown));
    }
    else if(top == 2)
    {
        tic_key key = (tic_key)(getWrenNumber(vm, 1));

        if(key < tic_keys_count)
            wrenSetSlotBool(vm, 0, core->api.keyr(tic, key));
        else
        {
            wrenError(vm, "unknown keyboard code\n");
            return;
        }
    }
}

static void wren_mouse(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);

    const tic80_mouse* mouse = &core->memory.ram->input.mouse;

    wrenEnsureSlots(vm, 6);
    wrenSetSlotNewList(vm, 0);

    {
        tic_point pos = core->api.mouse((tic_mem*)core);

        wrenSetSlotDouble(vm, 1, pos.x);
        wrenInsertInList(vm, 0, 0, 1);

        wrenSetSlotDouble(vm, 1, pos.y);
        wrenInsertInList(vm, 0, 1, 1);
    }

    wrenSetSlotBool(vm, 1, mouse->left ? true : false);
    wrenInsertInList(vm, 0, 2, 1);
    wrenSetSlotBool(vm, 1, mouse->middle ? true : false);
    wrenInsertInList(vm, 0, 3, 1);
    wrenSetSlotBool(vm, 1, mouse->right ? true : false);
    wrenInsertInList(vm, 0, 4, 1);
    wrenSetSlotDouble(vm, 1, mouse->scrollx);
    wrenInsertInList(vm, 0, 5, 1);
    wrenSetSlotDouble(vm, 1, mouse->scrolly);
    wrenInsertInList(vm, 0, 6, 1);
}

static void wren_print(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    const char* text = wrenGetSlotString(vm, 1);

    s32 x = getWrenNumber(vm, 2);
    s32 y = getWrenNumber(vm, 3);

    s32 color = getWrenNumber(vm, 4) % TIC_PALETTE_SIZE;

    bool fixed = wrenGetSlotBool(vm, 5);

    s32 scale = getWrenNumber(vm, 6);

    if(scale == 0)
    {
        wrenSetSlotDouble(vm, 0, 0);
        return;
    }

    bool alt = wrenGetSlotBool(vm, 7);

    s32 size = core->api.print(tic, text, x, y, (u8)(color), fixed, scale, alt);

    wrenSetSlotDouble(vm, 0, size);
}

static void wren_font(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        const char* text = NULL;
        if(isString(vm, 1))
        {
            text = wrenGetSlotString(vm, 1);
        }

        s32 x = 0;
        s32 y = 0;
        s32 width = TIC_SPRITESIZE;
        s32 height = TIC_SPRITESIZE;
        u8 chromakey = 0;
        bool fixed = false;
        s32 scale = 1;
        bool alt = false;

        if(top > 3)
        {
            x = getWrenNumber(vm, 2);
            y = getWrenNumber(vm, 3);

            if(top > 4)
            {
                chromakey = (u8)(getWrenNumber(vm, 4));

                if(top > 6)
                {
                    width = getWrenNumber(vm, 5);
                    height = getWrenNumber(vm, 6);

                    if(top > 7)
                    {
                        fixed = wrenGetSlotBool(vm, 7);

                        if(top > 8)
                        {
                            scale = getWrenNumber(vm, 8);

                            if(top > 9)
                            {
                                alt = wrenGetSlotBool(vm, 9);
                            }
                        }
                    }
                }
            }
        }

        if(scale == 0)
        {
            wrenSetSlotDouble(vm, 0, 0);
            return;
        }

        s32 size = core->api.font(tic, text ? text : "null", x, y, &chromakey, 1, width, height, fixed, scale, alt);
        wrenSetSlotDouble(vm, 0, size);
    }
}

static void wren_trace(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    const char* text = wrenGetSlotString(vm, 1);
    u8 color = (u8)getWrenNumber(vm, 2);

    core->api.trace(tic, text, color);
}

static void wren_spr(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);

    s32 index = 0;
    s32 x = 0;
    s32 y = 0;
    s32 w = 1;
    s32 h = 1;
    s32 scale = 1;
    tic_flip flip = tic_no_flip;
    tic_rotate rotate = tic_no_rotate;
    static u8 colors[TIC_PALETTE_SIZE];
    s32 count = 0;

    if(top > 1)
    {
        index = getWrenNumber(vm, 1);

        if(top > 3)
        {
            x = getWrenNumber(vm, 2);
            y = getWrenNumber(vm, 3);

            if(top > 4)
            {
                if(isList(vm, 4))
                {
                    wrenEnsureSlots(vm, top + 1);
                    s32 list_count = wrenGetListCount(vm, 4);
                    for(s32 i = 0; i < TIC_PALETTE_SIZE; i++)
                    {
                        if(i >= list_count)
                        {
                            break;
                        }

                        wrenGetListElement(vm, 4, i, top);
                        if(isNumber(vm, top))
                        {
                            colors[i] = (u8)(getWrenNumber(vm, top));
                            count++;
                        }
                        else
                        {
                            break;
                        }
                    }
                }
                else
                {
                    colors[0] = (u8)(getWrenNumber(vm, 4));
                    count = 1;
                }

                if(top > 5)
                {
                    scale = getWrenNumber(vm, 5);

                    if(top > 6)
                    {
                        flip = getWrenNumber(vm, 6);

                        if(top > 7)
                        {
                            rotate = getWrenNumber(vm, 7);

                            if(top > 9)
                            {
                                w = getWrenNumber(vm, 8);
                                h = getWrenNumber(vm, 9);
                            }
                        }
                    }
                }
            }
        }
    }

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.spr(tic, index, x, y, w, h, colors, (u8)(count), scale, flip, rotate);
}

static void wren_spr_internal(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);

    s32 index = getWrenNumber(vm, 1);
    s32 x = getWrenNumber(vm, 2);
    s32 y = getWrenNumber(vm, 3);

    static u8 colors[TIC_PALETTE_SIZE];
    s32 count = 0;

    if(isList(vm, 4))
    {
        wrenEnsureSlots(vm, top + 1);
        s32 list_count = wrenGetListCount(vm, 4);
        for(s32 i = 0; i < TIC_PALETTE_SIZE; i++)
        {
            if(i >= list_count)
            {
                break;
            }

            wrenGetListElement(vm, 4, i, top);
            if(isNumber(vm, top))
            {
                colors[i] = (u8)(getWrenNumber(vm, top));
                count++;
            }
            else
            {
                break;
            }
        }
    }
    else
    {
        colors[0] = (u8)(getWrenNumber(vm, 4));
        count = 1;
    }

    s32 scale = getWrenNumber(vm, 5);
    s32 flip = getWrenNumber(vm, 6);
    s32 rotate = getWrenNumber(vm, 7);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.spr(tic, index, x, y, 1, 1, colors, (u8)(count), scale, flip, rotate);
}

static void wren_map(WrenVM* vm)
{
    s32 x = 0;
    s32 y = 0;
    s32 w = TIC_MAP_SCREEN_WIDTH;
    s32 h = TIC_MAP_SCREEN_HEIGHT;
    s32 sx = 0;
    s32 sy = 0;
    s32 scale = 1;
    static u8 colors[TIC_PALETTE_SIZE];
    s32 count = 0;

    s32 top = wrenGetSlotCount(vm);

    if(top > 2)
    {
        x = getWrenNumber(vm, 1);
        y = getWrenNumber(vm, 2);

        if(top > 4)
        {
            w = getWrenNumber(vm, 3);
            h = getWrenNumber(vm, 4);

            if(top > 6)
            {
                sx = getWrenNumber(vm, 5);
                sy = getWrenNumber(vm, 6);

                if(top > 7)
                {
                    if(isList(vm, 7))
                    {
                        wrenEnsureSlots(vm, top + 1);
                        s32 list_count = wrenGetListCount(vm, 7);
                        for(s32 i = 0; i < TIC_PALETTE_SIZE; i++)
                        {
                            if(i >= list_count)
                            {
                                break;
                            }

                            wrenGetListElement(vm, 7, i, top);
                            if(isNumber(vm, top))
                            {
                                colors[i] = (u8)(getWrenNumber(vm, top));
                                count++;
                            }
                            else
                            {
                                break;
                            }
                        }
                    }
                    else
                    {
                        colors[0] = (u8)(getWrenNumber(vm, 7));
                        count = 1;
                    }

                    if(top > 8)
                    {
                        scale = getWrenNumber(vm, 8);
                    }
                }
            }
        }
    }

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.map(tic, x, y, w, h, sx, sy, colors, (u8)(count), scale, NULL, NULL);
}

static void wren_mset(WrenVM* vm)
{
    if(wrenGetSlotCount(vm) < 4)
    {
        wrenError(vm, "invalid params, mset(x, y, tile_id)\n");
        return;
    }

    s32 x = getWrenNumber(vm, 1);
    s32 y = getWrenNumber(vm, 2);
    u8 value = (u8)(getWrenNumber(vm, 3));

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.mset(tic, x, y, value);
}

static void wren_mget(WrenVM* vm)
{
    s32 x = getWrenNumber(vm, 1);
    s32 y = getWrenNumber(vm, 2);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    u8 value = core->api.mget(tic, x, y);
    wrenSetSlotDouble(vm, 0, value);
}

static struct
{
    float z[3];
    bool on;
} depth = {0};

static void wren_ttri_depth(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);

    depth.on = false;

    if(top == 4)
    {
        for(s32 i = 0; i < COUNT_OF(depth.z); i++)
            depth.z[i] = (float)wrenGetSlotDouble(vm, i + 1);

        depth.on = true;
    }
}

static void wren_ttri(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);

    float pt[12];

    for(s32 i = 0; i < COUNT_OF(pt); i++)
    {
        pt[i] = (float)wrenGetSlotDouble(vm, i + 1);
    }

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    static u8 colors[TIC_PALETTE_SIZE];
    s32 count = 0;
    tic_texture_src src = tic_tiles_texture;

    //  check for texture source
    if(top > 13)
    {
        src = getWrenNumber(vm, 13);
    }

    //  check for chroma
    if(top > 14)
    {
        if(isList(vm, 14))
        {
            wrenEnsureSlots(vm, top + 1);
            s32 list_count = wrenGetListCount(vm, 14);
            for(s32 i = 0; i < TIC_PALETTE_SIZE; i++)
            {
                if(i >= list_count)
                {
                    break;
                }

                wrenGetListElement(vm, 14, i, top);
                if(isNumber(vm, top))
                {
                    colors[i] = (u8)(getWrenNumber(vm, top));
                    count++;
                }
                else
                {
                    break;
                }
            }
        }
        else
        {
            colors[0] = (u8)(getWrenNumber(vm, 14));
            count = 1;
        }
    }

    core->api.ttri(tic,
                   pt[0], pt[1],                                  //  xy 1
                   pt[2], pt[3],                                  //  xy 2
                   pt[4], pt[5],                                  //  xy 3
                   pt[6], pt[7],                                  //  uv 1
                   pt[8], pt[9],                                  //  uv 2
                   pt[10], pt[11],                                //  uv 3
                   src,                                           // texture source
                   colors, count,                                 // chroma
                   depth.z[0], depth.z[1], depth.z[2], depth.on); // depth
}

#if defined(BUILD_DEPRECATED)

static void wren_textri(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);

    float pt[12];

    for(s32 i = 0; i < COUNT_OF(pt); i++)
    {
        pt[i] = (float)wrenGetSlotDouble(vm, i + 1);
    }

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    static u8 colors[TIC_PALETTE_SIZE];
    s32 count = 0;
    tic_texture_src src = tic_tiles_texture;

    //  check for texture source
    if(top > 13)
    {
        src = getWrenNumber(vm, 13);
    }

    //  check for chroma
    if(top > 14)
    {
        if(isList(vm, 14))
        {
            wrenEnsureSlots(vm, top + 1);
            s32 list_count = wrenGetListCount(vm, 14);
            for(s32 i = 0; i < TIC_PALETTE_SIZE; i++)
            {
                if(i >= list_count)
                {
                    break;
                }

                wrenGetListElement(vm, 14, i, top);
                if(isNumber(vm, top))
                {
                    colors[i] = (u8)(getWrenNumber(vm, top));
                    count++;
                }
                else
                {
                    break;
                }
            }
        }
        else
        {
            colors[0] = (u8)(getWrenNumber(vm, 14));
            count = 1;
        }
    }

    core->api.textri(tic,
                     pt[0], pt[1],   //  xy 1
                     pt[2], pt[3],   //  xy 2
                     pt[4], pt[5],   //  xy 3
                     pt[6], pt[7],   //  uv 1
                     pt[8], pt[9],   //  uv 2
                     pt[10], pt[11], //  uv 3
                     src,            // texture source
                     colors, count);
}

#endif

static void wren_pix(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);

    s32 x = getWrenNumber(vm, 1);
    s32 y = getWrenNumber(vm, 2);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    if(top > 3)
    {
        s32 color = getWrenNumber(vm, 3);
        core->api.pix(tic, x, y, (u8)(color), false);
    }
    else
    {
        wrenSetSlotDouble(vm, 0, core->api.pix(tic, x, y, 0, true));
    }
}

static void wren_line(WrenVM* vm)
{
    float x0 = (float)wrenGetSlotDouble(vm, 1);
    float y0 = (float)wrenGetSlotDouble(vm, 2);
    float x1 = (float)wrenGetSlotDouble(vm, 3);
    float y1 = (float)wrenGetSlotDouble(vm, 4);
    u32 color = getWrenColor(vm, 5);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.line(tic, x0, y0, x1, y1, (u32)(color));
}

static void wren_circ(WrenVM* vm)
{
    s32 x = getWrenNumber(vm, 1);
    s32 y = getWrenNumber(vm, 2);
    s32 radius = getWrenNumber(vm, 3);
    u32 color = getWrenColor(vm, 4);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.circ(tic, x, y, radius, (u32)(color));
}

static void wren_circb(WrenVM* vm)
{
    s32 x = getWrenNumber(vm, 1);
    s32 y = getWrenNumber(vm, 2);
    s32 radius = getWrenNumber(vm, 3);
    u32 color = getWrenColor(vm, 4);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.circb(tic, x, y, radius, (u32)(color));
}

static void wren_elli(WrenVM* vm)
{
    s32 x = getWrenNumber(vm, 1);
    s32 y = getWrenNumber(vm, 2);
    s32 a = getWrenNumber(vm, 3);
    s32 b = getWrenNumber(vm, 4);
    u32 color = getWrenColor(vm, 5);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.elli(tic, x, y, a, b, (u32)(color));
}

static void wren_ellib(WrenVM* vm)
{
    s32 x = getWrenNumber(vm, 1);
    s32 y = getWrenNumber(vm, 2);
    s32 a = getWrenNumber(vm, 3);
    s32 b = getWrenNumber(vm, 4);
    u32 color = getWrenColor(vm, 5);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.ellib(tic, x, y, a, b, (u32)(color));
}

static void wren_paint(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);
    s32 x = getWrenNumber(vm, 1);
    s32 y = getWrenNumber(vm, 2);
    u32 color = getWrenColor(vm, 3);
    s32 bordercolor = top > 4 ? getWrenNumber(vm, 4) : -1;

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.paint(tic, x, y, color, (u8)(bordercolor));
}

static void wren_rect(WrenVM* vm)
{
    s32 x = getWrenNumber(vm, 1);
    s32 y = getWrenNumber(vm, 2);
    s32 w = getWrenNumber(vm, 3);
    s32 h = getWrenNumber(vm, 4);
    u32 color = getWrenColor(vm, 5);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.rect(tic, x, y, w, h, (u32)(color));
}

static void wren_rectb(WrenVM* vm)
{
    s32 x = getWrenNumber(vm, 1);
    s32 y = getWrenNumber(vm, 2);
    s32 w = getWrenNumber(vm, 3);
    s32 h = getWrenNumber(vm, 4);
    u32 color = getWrenColor(vm, 5);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.rectb(tic, x, y, w, h, (u32)(color));
}

static void wren_rrect(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);
    s32 x = getWrenNumber(vm, 1);
    s32 y = getWrenNumber(vm, 2);
    s32 w = getWrenNumber(vm, 3);
    s32 h = getWrenNumber(vm, 4);
    u32 color = getWrenColor(vm, 5);
    s32 radius = top > 6 ? getWrenNumber(vm, 6) : -1;
    double exponent = top > 7 ? wrenGetSlotDouble(vm, 7) : 2;

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.rrect(tic, x, y, w, h, (u32)color, radius, (float)exponent);
}

static void wren_rrectb(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);
    s32 x = getWrenNumber(vm, 1);
    s32 y = getWrenNumber(vm, 2);
    s32 w = getWrenNumber(vm, 3);
    s32 h = getWrenNumber(vm, 4);
    u32 color = getWrenColor(vm, 5);
    s32 radius = top > 6 ? getWrenNumber(vm, 6) : -1;
    double exponent = top > 7 ? wrenGetSlotDouble(vm, 7) : 2;

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.rrectb(tic, x, y, w, h, (u32)color, radius, (float)exponent);
}

static void wren_tri(WrenVM* vm)
{
    float pt[6];

    for(s32 i = 0; i < COUNT_OF(pt); i++)
    {
        pt[i] = (float)wrenGetSlotDouble(vm, i + 1);
    }

    u32 color = getWrenColor(vm, 7);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.tri(tic, pt[0], pt[1], pt[2], pt[3], pt[4], pt[5], (u32)(color));
}

static void wren_trib(WrenVM* vm)
{
    float pt[6];

    for(s32 i = 0; i < COUNT_OF(pt); i++)
    {
        pt[i] = (float)wrenGetSlotDouble(vm, i + 1);
    }

    u32 color = getWrenColor(vm, 7);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.trib(tic, pt[0], pt[1], pt[2], pt[3], pt[4], pt[5], (u32)(color));
}

static void wren_cls(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.cls(tic, top == 1 ? 0 : (u8)(getWrenNumber(vm, 1)));
}

static void wren_clip(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    if(top == 1)
    {
        core->api.clip(tic, 0, 0, TIC80_WIDTH, TIC80_HEIGHT);
    }
    else
    {
        s32 x = getWrenNumber(vm, 1);
        s32 y = getWrenNumber(vm, 2);
        s32 w = getWrenNumber(vm, 3);
        s32 h = getWrenNumber(vm, 4);

        core->api.clip(tic, x, y, w, h);
    }
}

static void wren_peek(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 address = getWrenNumber(vm, 1);
    s32 bits = BITS_IN_BYTE;

    if(wrenGetSlotCount(vm) > 2)
        bits = getWrenNumber(vm, 2);

    wrenSetSlotDouble(vm, 0, core->api.peek(tic, address, bits));
}

static void wren_poke(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 address = getWrenNumber(vm, 1);
    u8 value = getWrenNumber(vm, 2) & 0xff;
    s32 bits = BITS_IN_BYTE;
    if(wrenGetSlotCount(vm) > 3)
        bits = getWrenNumber(vm, 3);

    core->api.poke(tic, address, value, bits);
}

static void wren_peek1(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 address = getWrenNumber(vm, 1);

    wrenSetSlotDouble(vm, 0, core->api.peek1(tic, address));
}

static void wren_poke1(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 address = getWrenNumber(vm, 1);
    u8 value = (u8)(getWrenNumber(vm, 2));

    core->api.poke1(tic, address, value);
}

static void wren_peek2(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 address = getWrenNumber(vm, 1);

    wrenSetSlotDouble(vm, 0, core->api.peek2(tic, address));
}

static void wren_poke2(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 address = getWrenNumber(vm, 1);
    u8 value = (u8)(getWrenNumber(vm, 2));

    core->api.poke2(tic, address, value);
}

static void wren_peek4(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 address = getWrenNumber(vm, 1);

    wrenSetSlotDouble(vm, 0, core->api.peek4(tic, address));
}

static void wren_poke4(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 address = getWrenNumber(vm, 1);
    u8 value = (u8)(getWrenNumber(vm, 2));

    core->api.poke4(tic, address, value);
}

static void wren_memcpy(WrenVM* vm)
{
    s32 dest = getWrenNumber(vm, 1);
    s32 src = getWrenNumber(vm, 2);
    s32 size = getWrenNumber(vm, 3);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.memcpy(tic, dest, src, size);
}

static void wren_memset(WrenVM* vm)
{
    s32 dest = getWrenNumber(vm, 1);
    u8 value = (u8)(getWrenNumber(vm, 2));
    s32 size = getWrenNumber(vm, 3);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.memset(tic, dest, value, size);
}

static void wren_pmem(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    u32 index = getWrenNumber(vm, 1);

    if(index < TIC_PERSISTENT_SIZE)
    {
        u32 val = core->api.pmem(tic, index, 0, false);

        if(top > 2)
        {
            core->api.pmem(tic, index, getWrenNumber(vm, 2), true);
        }

        wrenSetSlotDouble(vm, 0, val);
    }
    else
        wrenError(vm, "invalid persistent tic index\n");
}

static void wren_sfx(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 index = getWrenNumber(vm, 1);

    if(index < SFX_COUNT)
    {

        s32 note = -1;
        s32 octave = -1;
        s32 duration = -1;
        s32 channel = 0;
        s32 volumes[TIC80_SAMPLE_CHANNELS] = {MAX_VOLUME, MAX_VOLUME};
        s32 speed = SFX_DEF_SPEED;

        if(index >= 0)
        {
            tic_sample* effect = tic->ram->sfx.samples.data + index;

            note = effect->note;
            octave = effect->octave;
            speed = effect->speed;
        }

        if(top > 2)
        {
            if(isNumber(vm, 2))
            {
                s32 id = getWrenNumber(vm, 2);
                note = id % NOTES;
                octave = id / NOTES;
            }
            else if(isString(vm, 2))
            {
                const char* noteStr = wrenGetSlotString(vm, 2);

                if(!parse_note(noteStr, &note, &octave))
                {
                    wrenError(vm, "invalid note, should be like C#4\n");
                    return;
                }
            }

            if(top > 3)
            {
                duration = getWrenNumber(vm, 3);

                if(top > 4)
                {
                    channel = getWrenNumber(vm, 4);

                    if(top > 5)
                    {
                        if(isList(vm, 5) && wrenGetListCount(vm, 5) == COUNT_OF(volumes))
                        {
                            for(s32 i = 0; i < COUNT_OF(volumes); i++)
                            {
                                wrenGetListElement(vm, 5, i, top);
                                if(isNumber(vm, top))
                                    volumes[i] = getWrenNumber(vm, top);
                            }
                        }
                        else
                            volumes[0] = volumes[1] = getWrenNumber(vm, 5);

                        if(top > 6)
                        {
                            speed = getWrenNumber(vm, 6);
                        }
                    }
                }
            }
        }

        if(channel >= 0 && channel < TIC_SOUND_CHANNELS)
        {
            core->api.sfx(tic, index, note, octave, duration, channel, volumes[0] & 0xf, volumes[1] & 0xf, speed);
        }
        else
            wrenError(vm, "unknown channel\n");
    }
    else
        wrenError(vm, "unknown sfx index\n");
}

static void wren_music(WrenVM* vm)
{
    s32 top = wrenGetSlotCount(vm);

    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 track = -1;
    s32 frame = -1;
    s32 row = -1;
    bool loop = true;
    bool sustain = false;
    s32 tempo = -1;
    s32 speed = -1;

    if(top > 1)
    {
        track = getWrenNumber(vm, 1);

        if(track > MUSIC_TRACKS - 1)
        {
            wrenError(vm, "invalid music track index");
            return;
        }

        if(top > 2)
        {
            frame = getWrenNumber(vm, 2);

            if(top > 3)
            {
                row = getWrenNumber(vm, 3);

                if(top > 4)
                {
                    loop = wrenGetSlotBool(vm, 4);

                    if(top > 5)
                    {
                        sustain = wrenGetSlotBool(vm, 5);

                        if(top > 6)
                        {
                            tempo = getWrenNumber(vm, 6);

                            if(top > 7)
                            {
                                speed = getWrenNumber(vm, 7);
                            }
                        }
                    }
                }
            }
        }
    }

    core->api.music(tic, -1, 0, 0, false, false, -1, -1);

    if(top > 1)
        core->api.music(tic, track, frame, row, loop, sustain, tempo, speed);
}

static void wren_time(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    wrenSetSlotDouble(vm, 0, core->api.time(tic));
}

static void wren_tstamp(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    wrenSetSlotDouble(vm, 0, core->api.tstamp(tic));
}

static void wren_vbank(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 prev = core->state.vbank.id;

    if(wrenGetSlotCount(vm) == 2)
        core->api.vbank(tic, getWrenNumber(vm, 1));

    wrenSetSlotDouble(vm, 0, prev);
}

static void wren_sync(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    bool toCart = false;
    u32 mask = 0;
    s32 bank = 0;

    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        mask = getWrenNumber(vm, 1);

        if(top > 2)
        {
            bank = getWrenNumber(vm, 2);

            if(top > 3)
            {
                toCart = wrenGetSlotBool(vm, 3);
            }
        }
    }

    if(bank >= 0 && bank < TIC_BANKS)
        core->api.sync(tic, mask, bank, toCart);
    else
        wrenError(vm, "sync() error, invalid bank");
}

static void wren_reset(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);

    core->state.initialized = false;
}

static void wren_exit(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    core->api.exit(tic);
}

static void wren_fget(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        u32 index = getWrenNumber(vm, 1);

        if(top > 2)
        {
            u32 flag = getWrenNumber(vm, 2);
            wrenSetSlotBool(vm, 0, core->api.fget(tic, index, (u8)(flag)));
            return;
        }
    }

    wrenError(vm, "invalid params, fget(sprite,flag)\n");
}

static void wren_fset(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        u32 index = getWrenNumber(vm, 1);

        if(top > 2)
        {
            u32 flag = getWrenNumber(vm, 2);

            if(top > 3)
            {
                bool value = wrenGetSlotBool(vm, 3);
                core->api.fset(tic, index, (u8)(flag), value);
                return;
            }
        }
    }

    wrenError(vm, "invalid params, fset(sprite,flag,value)\n");
}

static void wren_vqt(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        double bin = getWrenNumber(vm, 1);

        wrenSetSlotDouble(vm, 0, core->api.vqt(tic, (s32)bin));
        return;
    }

    wrenError(vm, "invalid params, vqt(bin)\n");
}

static void wren_vqts(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        double bin = getWrenNumber(vm, 1);

        wrenSetSlotDouble(vm, 0, core->api.vqts(tic, (s32)bin));
        return;
    }

    wrenError(vm, "invalid params, vqts(bin)\n");
}

static void wren_vqtr(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        double bin = getWrenNumber(vm, 1);

        wrenSetSlotDouble(vm, 0, core->api.vqtr(tic, (s32)bin));
        return;
    }

    wrenError(vm, "invalid params, vqtr(bin)\n");
}

static void wren_vqtrs(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        double bin = getWrenNumber(vm, 1);

        wrenSetSlotDouble(vm, 0, core->api.vqtrs(tic, (s32)bin));
        return;
    }

    wrenError(vm, "invalid params, vqtrs(bin)\n");
}

static void wren_vqtw(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        double bin = getWrenNumber(vm, 1);

        wrenSetSlotDouble(vm, 0, core->api.vqtw(tic, (s32)bin));
        return;
    }

    wrenError(vm, "invalid params, vqtw(bin)\n");
}

static void wren_vqtsw(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        double bin = getWrenNumber(vm, 1);

        wrenSetSlotDouble(vm, 0, core->api.vqtsw(tic, (s32)bin));
        return;
    }

    wrenError(vm, "invalid params, vqtsw(bin)\n");
}

static void wren_vqtrw(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        double bin = getWrenNumber(vm, 1);

        wrenSetSlotDouble(vm, 0, core->api.vqtrw(tic, (s32)bin));
        return;
    }

    wrenError(vm, "invalid params, vqtrw(bin)\n");
}

static void wren_vqtrsw(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        double bin = getWrenNumber(vm, 1);

        wrenSetSlotDouble(vm, 0, core->api.vqtrsw(tic, (s32)bin));
        return;
    }

    wrenError(vm, "invalid params, vqtrsw(bin)\n");
}

static void wren_fft(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        double start_freq = getWrenNumber(vm, 1);
        double end_freq = -1;

        if(top > 2)
            end_freq = getWrenNumber(vm, 2);

        wrenSetSlotDouble(vm, 0, core->api.fft(tic, (s32)(start_freq), (s32)end_freq));
        return;
    }

    wrenError(vm, "invalid params, fft(start_freq, end_freq)\n");
}

static void wren_fftr(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        double start_freq = getWrenNumber(vm, 1);
        double end_freq = -1;

        if(top > 2)
            end_freq = getWrenNumber(vm, 2);

        wrenSetSlotDouble(vm, 0, core->api.fftr(tic, (s32)(start_freq), (s32)end_freq));
        return;
    }

    wrenError(vm, "invalid params, fftr(start_freq, end_freq)\n");
}

static void wren_fftrs(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        double start_freq = getWrenNumber(vm, 1);
        double end_freq = -1;

        if(top > 2)
            end_freq = getWrenNumber(vm, 2);

        wrenSetSlotDouble(vm, 0, core->api.fftrs(tic, (s32)(start_freq), (s32)end_freq));
        return;
    }

    wrenError(vm, "invalid params, fftrs(start_freq, end_freq)\n");
}

static void wren_ffts(WrenVM* vm)
{
    tic_core* core = getWrenCore(vm);
    tic_mem* tic = (tic_mem*)core;
    s32 top = wrenGetSlotCount(vm);

    if(top > 1)
    {
        double start_freq = getWrenNumber(vm, 1);
        double end_freq = -1;

        if(top > 2)
            end_freq = getWrenNumber(vm, 2);

        wrenSetSlotDouble(vm, 0, core->api.ffts(tic, (s32)(start_freq), (s32)end_freq));
        return;
    }

    wrenError(vm, "invalid params, ffts(start_freq, end_freq)\n");
}

static WrenForeignMethodFn foreignTicMethods(const char* signature)
{
    if(strcmp(signature, "static TIC.btn()") == 0) return wren_btn;
    if(strcmp(signature, "static TIC.btn(_)") == 0) return wren_btn;
    if(strcmp(signature, "static TIC.btnp()") == 0) return wren_btnp;
    if(strcmp(signature, "static TIC.btnp(_)") == 0) return wren_btnp;
    if(strcmp(signature, "static TIC.btnp(_,_,_)") == 0) return wren_btnp;
    if(strcmp(signature, "static TIC.btnr()") == 0) return wren_btnr;
    if(strcmp(signature, "static TIC.btnr(_)") == 0) return wren_btnr;
    if(strcmp(signature, "static TIC.key()") == 0) return wren_key;
    if(strcmp(signature, "static TIC.key(_)") == 0) return wren_key;
    if(strcmp(signature, "static TIC.keyp()") == 0) return wren_keyp;
    if(strcmp(signature, "static TIC.keyp(_)") == 0) return wren_keyp;
    if(strcmp(signature, "static TIC.keyp(_,_,_)") == 0) return wren_keyp;
    if(strcmp(signature, "static TIC.keyr()") == 0) return wren_keyr;
    if(strcmp(signature, "static TIC.keyr(_)") == 0) return wren_keyr;
    if(strcmp(signature, "static TIC.mouse()") == 0) return wren_mouse;

    if(strcmp(signature, "static TIC.font(_)") == 0) return wren_font;
    if(strcmp(signature, "static TIC.font(_,_,_)") == 0) return wren_font;
    if(strcmp(signature, "static TIC.font(_,_,_,_)") == 0) return wren_font;
    if(strcmp(signature, "static TIC.font(_,_,_,_,_,_)") == 0) return wren_font;
    if(strcmp(signature, "static TIC.font(_,_,_,_,_,_,_)") == 0) return wren_font;
    if(strcmp(signature, "static TIC.font(_,_,_,_,_,_,_,_)") == 0) return wren_font;

    if(strcmp(signature, "static TIC.spr(_)") == 0) return wren_spr;
    if(strcmp(signature, "static TIC.spr(_,_,_)") == 0) return wren_spr;
    if(strcmp(signature, "static TIC.spr(_,_,_,_)") == 0) return wren_spr;
    if(strcmp(signature, "static TIC.spr(_,_,_,_,_)") == 0) return wren_spr;
    if(strcmp(signature, "static TIC.spr(_,_,_,_,_,_)") == 0) return wren_spr;
    if(strcmp(signature, "static TIC.spr(_,_,_,_,_,_,_)") == 0) return wren_spr;
    if(strcmp(signature, "static TIC.spr(_,_,_,_,_,_,_,_,_)") == 0) return wren_spr;

    if(strcmp(signature, "static TIC.map()") == 0) return wren_map;
    if(strcmp(signature, "static TIC.map(_,_)") == 0) return wren_map;
    if(strcmp(signature, "static TIC.map(_,_,_,_)") == 0) return wren_map;
    if(strcmp(signature, "static TIC.map(_,_,_,_,_,_)") == 0) return wren_map;
    if(strcmp(signature, "static TIC.map(_,_,_,_,_,_,_)") == 0) return wren_map;
    if(strcmp(signature, "static TIC.map(_,_,_,_,_,_,_,_)") == 0) return wren_map;

    if(strcmp(signature, "static TIC.mset(_,_)") == 0) return wren_mset;
    if(strcmp(signature, "static TIC.mset(_,_,_)") == 0) return wren_mset;
    if(strcmp(signature, "static TIC.mget(_,_)") == 0) return wren_mget;

#if defined(BUILD_DEPRECATED)
    if(strcmp(signature, "static TIC.textri(_,_,_,_,_,_,_,_,_,_,_,_)") == 0) return wren_textri;
    if(strcmp(signature, "static TIC.textri(_,_,_,_,_,_,_,_,_,_,_,_,_)") == 0) return wren_textri;
    if(strcmp(signature, "static TIC.textri(_,_,_,_,_,_,_,_,_,_,_,_,_,_)") == 0) return wren_textri;
#endif

    if(strcmp(signature, "static TIC.ttri(_,_,_,_,_,_,_,_,_,_,_,_)") == 0) return wren_ttri;
    if(strcmp(signature, "static TIC.ttri(_,_,_,_,_,_,_,_,_,_,_,_,_)") == 0) return wren_ttri;
    if(strcmp(signature, "static TIC.ttri(_,_,_,_,_,_,_,_,_,_,_,_,_,_)") == 0) return wren_ttri;
    if(strcmp(signature, "static TIC.ttri_depth()") == 0) return wren_ttri_depth;
    if(strcmp(signature, "static TIC.ttri_depth(_,_,_)") == 0) return wren_ttri_depth;

    if(strcmp(signature, "static TIC.pix(_,_)") == 0) return wren_pix;
    if(strcmp(signature, "static TIC.pix(_,_,_)") == 0) return wren_pix;
    if(strcmp(signature, "static TIC.line(_,_,_,_,_)") == 0) return wren_line;
    if(strcmp(signature, "static TIC.circ(_,_,_,_)") == 0) return wren_circ;
    if(strcmp(signature, "static TIC.circb(_,_,_,_)") == 0) return wren_circb;
    if(strcmp(signature, "static TIC.elli(_,_,_,_,_)") == 0) return wren_elli;
    if(strcmp(signature, "static TIC.ellib(_,_,_,_,_)") == 0) return wren_ellib;
    if(strcmp(signature, "static TIC.paint(_,_,_)") == 0) return wren_paint;
    if(strcmp(signature, "static TIC.paint(_,_,_,_)") == 0) return wren_paint;
    if(strcmp(signature, "static TIC.rect(_,_,_,_,_)") == 0) return wren_rect;
    if(strcmp(signature, "static TIC.rectb(_,_,_,_,_)") == 0) return wren_rectb;
    if(strcmp(signature, "static TIC.rrect(_,_,_,_,_)") == 0) return wren_rrect;
    if(strcmp(signature, "static TIC.rrect(_,_,_,_,_,_)") == 0) return wren_rrect;
    if(strcmp(signature, "static TIC.rrect(_,_,_,_,_,_,_)") == 0) return wren_rrect;
    if(strcmp(signature, "static TIC.rrectb(_,_,_,_,_)") == 0) return wren_rrectb;
    if(strcmp(signature, "static TIC.rrectb(_,_,_,_,_,_)") == 0) return wren_rrectb;
    if(strcmp(signature, "static TIC.rrectb(_,_,_,_,_,_,_)") == 0) return wren_rrectb;
    if(strcmp(signature, "static TIC.tri(_,_,_,_,_,_,_)") == 0) return wren_tri;
    if(strcmp(signature, "static TIC.trib(_,_,_,_,_,_,_)") == 0) return wren_trib;

    if(strcmp(signature, "static TIC.cls()") == 0) return wren_cls;
    if(strcmp(signature, "static TIC.cls(_)") == 0) return wren_cls;
    if(strcmp(signature, "static TIC.clip()") == 0) return wren_clip;
    if(strcmp(signature, "static TIC.clip(_,_,_,_)") == 0) return wren_clip;

    if(strcmp(signature, "static TIC.peek(_)") == 0) return wren_peek;
    if(strcmp(signature, "static TIC.poke(_,_)") == 0) return wren_poke;
    if(strcmp(signature, "static TIC.peek(_,_)") == 0) return wren_peek;
    if(strcmp(signature, "static TIC.poke(_,_,_)") == 0) return wren_poke;
    if(strcmp(signature, "static TIC.peek1(_)") == 0) return wren_peek1;
    if(strcmp(signature, "static TIC.poke1(_,_)") == 0) return wren_poke1;
    if(strcmp(signature, "static TIC.peek2(_)") == 0) return wren_peek2;
    if(strcmp(signature, "static TIC.poke2(_,_)") == 0) return wren_poke2;
    if(strcmp(signature, "static TIC.peek4(_)") == 0) return wren_peek4;
    if(strcmp(signature, "static TIC.poke4(_,_)") == 0) return wren_poke4;
    if(strcmp(signature, "static TIC.memcpy(_,_,_)") == 0) return wren_memcpy;
    if(strcmp(signature, "static TIC.memset(_,_,_)") == 0) return wren_memset;
    if(strcmp(signature, "static TIC.pmem(_)") == 0) return wren_pmem;
    if(strcmp(signature, "static TIC.pmem(_,_)") == 0) return wren_pmem;

    if(strcmp(signature, "static TIC.sfx(_)") == 0) return wren_sfx;
    if(strcmp(signature, "static TIC.sfx(_,_)") == 0) return wren_sfx;
    if(strcmp(signature, "static TIC.sfx(_,_,_)") == 0) return wren_sfx;
    if(strcmp(signature, "static TIC.sfx(_,_,_,_)") == 0) return wren_sfx;
    if(strcmp(signature, "static TIC.sfx(_,_,_,_,_)") == 0) return wren_sfx;
    if(strcmp(signature, "static TIC.sfx(_,_,_,_,_,_)") == 0) return wren_sfx;
    if(strcmp(signature, "static TIC.music()") == 0) return wren_music;
    if(strcmp(signature, "static TIC.music(_)") == 0) return wren_music;
    if(strcmp(signature, "static TIC.music(_,_)") == 0) return wren_music;
    if(strcmp(signature, "static TIC.music(_,_,_)") == 0) return wren_music;
    if(strcmp(signature, "static TIC.music(_,_,_,_)") == 0) return wren_music;
    if(strcmp(signature, "static TIC.music(_,_,_,_,_)") == 0) return wren_music;
    if(strcmp(signature, "static TIC.music(_,_,_,_,_,_)") == 0) return wren_music;
    if(strcmp(signature, "static TIC.music(_,_,_,_,_,_,_)") == 0) return wren_music;

    if(strcmp(signature, "static TIC.time()") == 0) return wren_time;
    if(strcmp(signature, "static TIC.tstamp()") == 0) return wren_tstamp;
    if(strcmp(signature, "static TIC.vbank()") == 0) return wren_vbank;
    if(strcmp(signature, "static TIC.vbank(_)") == 0) return wren_vbank;
    if(strcmp(signature, "static TIC.sync()") == 0) return wren_sync;
    if(strcmp(signature, "static TIC.sync(_)") == 0) return wren_sync;
    if(strcmp(signature, "static TIC.sync(_,_)") == 0) return wren_sync;
    if(strcmp(signature, "static TIC.sync(_,_,_)") == 0) return wren_sync;
    if(strcmp(signature, "static TIC.reset()") == 0) return wren_reset;
    if(strcmp(signature, "static TIC.exit()") == 0) return wren_exit;
    if(strcmp(signature, "static TIC.fget(_,_)") == 0) return wren_fget;
    if(strcmp(signature, "static TIC.fset(_,_,_)") == 0) return wren_fset;

    if(strcmp(signature, "static TIC.fft(_)") == 0) return wren_fft;
    if(strcmp(signature, "static TIC.fft(_,_)") == 0) return wren_fft;
    if(strcmp(signature, "static TIC.vqt(_)") == 0) return wren_vqt;
    if(strcmp(signature, "static TIC.vqts(_)") == 0) return wren_vqts;
    if(strcmp(signature, "static TIC.vqtw(_)") == 0) return wren_vqtw;
    if(strcmp(signature, "static TIC.vqtsw(_)") == 0) return wren_vqtsw;
    if(strcmp(signature, "static TIC.vqtr(_)") == 0) return wren_vqtr;
    if(strcmp(signature, "static TIC.vqtrs(_)") == 0) return wren_vqtrs;
    if(strcmp(signature, "static TIC.vqtrw(_)") == 0) return wren_vqtrw;
    if(strcmp(signature, "static TIC.vqtrsw(_)") == 0) return wren_vqtrsw;
    if(strcmp(signature, "static TIC.fftr(_)") == 0) return wren_fftr;
    if(strcmp(signature, "static TIC.fftr(_,_)") == 0) return wren_fftr;
    if(strcmp(signature, "static TIC.fftrs(_)") == 0) return wren_fftrs;
    if(strcmp(signature, "static TIC.fftrs(_,_)") == 0) return wren_fftrs;
    if(strcmp(signature, "static TIC.ffts(_)") == 0) return wren_ffts;
    if(strcmp(signature, "static TIC.ffts(_,_)") == 0) return wren_ffts;

    // internal functions
    if(strcmp(signature, "static TIC.map_width__") == 0) return wren_map_width;
    if(strcmp(signature, "static TIC.map_height__") == 0) return wren_map_height;
    if(strcmp(signature, "static TIC.spritesize__") == 0) return wren_spritesize;
    if(strcmp(signature, "static TIC.print__(_,_,_,_,_,_,_)") == 0) return wren_print;
    if(strcmp(signature, "static TIC.trace__(_,_)") == 0) return wren_trace;
    if(strcmp(signature, "static TIC.spr__(_,_,_,_,_,_,_)") == 0) return wren_spr_internal;
    if(strcmp(signature, "static TIC.mgeti__(_)") == 0) return wren_mgeti;

    return NULL;
}

static WrenForeignMethodFn bindForeignMethod(
    WrenVM* vm, const char* module, const char* className,
    bool isStatic, const char* signature)
{
    (void)vm;
    if(strcmp(module, "main") != 0) return NULL;

    // For convenience, concatenate all of the method qualifiers into a single signature string.
    char fullName[256];
    fullName[0] = '\0';
    if(isStatic)
    {
        strcat(fullName, "static ");
    }

    strcat(fullName, className);
    strcat(fullName, ".");
    strcat(fullName, signature);

    return foreignTicMethods(fullName);
}

static void initAPI(tic_core* core)
{
    wrenSetUserData(core->currentVM, core);

    if(wrenInterpret(core->currentVM, "main", tic_wren_api) != WREN_RESULT_SUCCESS)
    {
        core->data->error(core->data->data, "can't load TIC wren api");
    }
}

static void reportError(WrenVM* vm, WrenErrorType type, const char* module, int line, const char* message)
{
    (void)type;
    tic_core* core = getWrenCore(vm);

    char buffer[1024];

    if(module)
    {
        snprintf(buffer, sizeof buffer, "\"%s\", %d ,\"%s\"", module, line, message);
    }
    else
    {
        snprintf(buffer, sizeof buffer, "%d, \"%s\"", line, message);
    }

    core->data->error(core->data->data, buffer);
}

static void writeFn(WrenVM* vm, const char* text)
{
    tic_core* core = getWrenCore(vm);
    u8 color = tic_color_dark_blue;
    core->data->trace(core->data->data, text ? text : "null", color);
}

static bool initWren(tic_mem* tic, const char* code)
{
    tic_core* core = (tic_core*)tic;
    closeWren(tic);

    cartHasOvr = hasOvrCallback(code);

    WrenConfiguration config;
    wrenInitConfiguration(&config);

    config.bindForeignMethodFn = bindForeignMethod;

    config.errorFn = reportError;
    config.writeFn = writeFn;

    WrenVM* vm = core->currentVM = wrenNewVM(&config);

    initAPI(core);

    if(wrenInterpret(core->currentVM, "main", code) != WREN_RESULT_SUCCESS)
    {
        return false;
    }

    loaded = true;

    // make handles
    wrenEnsureSlots(vm, 1);
    wrenGetVariable(vm, "main", "Game", 0);
    game_class = wrenGetSlotHandle(vm, 0); // handle from game class

    new_handle = wrenMakeCallHandle(vm, "new()");
    update_handle = wrenMakeCallHandle(vm, TIC_FN "()");
    boot_handle = wrenMakeCallHandle(vm, BOOT_FN "()");
    scanline_handle = wrenMakeCallHandle(vm, SCN_FN "(_)");
    border_handle = wrenMakeCallHandle(vm, BDR_FN "(_)");
    menu_handle = wrenMakeCallHandle(vm, MENU_FN "(_)");
    overline_handle = wrenMakeCallHandle(vm, OVR_FN "()");

    // create game class
    if(game_class)
    {
        wrenEnsureSlots(vm, 1);
        wrenSetSlotHandle(vm, 0, game_class);
        wrenCall(vm, new_handle);
        wrenReleaseHandle(core->currentVM, game_class); // release game class handle
        game_class = NULL;
        if(wrenGetSlotCount(vm) == 0)
        {
            core->data->error(core->data->data, "Error in game class :(");
            return false;
        }
        game_class = wrenGetSlotHandle(vm, 0); // handle from game object
    }
    else
    {
        core->data->error(core->data->data, "'Game class' isn't found :(");
        return false;
    }

#if defined(BUILD_RENDER_CACHE)
    core->state.has_scn = (strstr(code, SCN_FN) != NULL) || (strstr(code, "scanline") != NULL);
    core->state.has_bdr = (strstr(code, BDR_FN) != NULL) || (strstr(code, "border") != NULL);
#endif

    return true;
}

static void callWrenTick(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;
    WrenVM* vm = core->currentVM;

    if(vm && game_class)
    {
        wrenEnsureSlots(vm, 1);
        wrenSetSlotHandle(vm, 0, game_class);
        wrenCall(vm, update_handle);

#if defined(BUILD_DEPRECATED)
        // call OVR() callback for backward compatibility — only for a cart
        // that defines one: the shim switches to VRAM bank 1, clears it and
        // switches back, which is the overlay's frame, not every cart's
        if(cartHasOvr && overline_handle)
        {
            OVR(core)
            {
                wrenEnsureSlots(vm, 1);
                wrenSetSlotHandle(vm, 0, game_class);
                wrenCall(vm, overline_handle);
            }
        }
#endif
    }
}

static void callWrenBoot(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;
    WrenVM* vm = core->currentVM;

    if(vm && game_class)
    {
        wrenEnsureSlots(vm, 1);
        wrenSetSlotHandle(vm, 0, game_class);
        wrenCall(vm, boot_handle);
    }
}

static void callWrenIntCallback(tic_mem* tic, s32 value, WrenHandle* handle, void* data)
{
    (void)data;
    tic_core* core = (tic_core*)tic;
    WrenVM* vm = core->currentVM;

    if(vm && game_class)
    {
        wrenEnsureSlots(vm, 2);
        wrenSetSlotHandle(vm, 0, game_class);
        wrenSetSlotDouble(vm, 1, value);
        wrenCall(vm, handle);
    }
}

static void callWrenScanline(tic_mem* tic, s32 row, void* data)
{
    callWrenIntCallback(tic, row, scanline_handle, data);
}

static void callWrenBorder(tic_mem* tic, s32 row, void* data)
{
    callWrenIntCallback(tic, row, border_handle, data);
}

static void callWrenMenu(tic_mem* tic, s32 index, void* data)
{
    callWrenIntCallback(tic, index, menu_handle, data);
}

static const char* const WrenKeywords[] =
    {
        "as", "break", "class", "construct", "continue", "else", "false",
        "for", "foreign", "if", "import", "in", "is", "null", "return",
        "static", "super", "this", "true", "var", "while"};

static inline bool isalnum_(char c)
{
    return isalnum((u8)c) || c == '_';
}

static const tic_outline_item* getWrenOutline(const char* code, s32* size)
{
    enum
    {
        Size = sizeof(tic_outline_item)
    };

    *size = 0;

    static tic_outline_item* items = NULL;

    if(items)
    {
        free(items);
        items = NULL;
    }

    const char* ptr = code;

    while(true)
    {
        static const char ClassString[] = "class ";

        ptr = strstr(ptr, ClassString);

        if(ptr)
        {
            ptr += sizeof ClassString - 1;

            const char* start = ptr;
            const char* end = start;

            while(*ptr)
            {
                char c = *ptr;

                if(isalnum_(c))
                    ;
                else if(c == ' ' || c == '{')
                {
                    end = ptr;
                    break;
                }
                else
                    break;

                ptr++;
            }

            if(end > start)
            {
                items = realloc(items, (*size + 1) * Size);

                items[*size].pos = start;
                items[*size].size = (s32)(end - start);

                (*size)++;
            }
        }
        else
            break;
    }

    return items;
}

static void evalWren(tic_mem* tic, const char* code)
{
    tic_core* core = (tic_core*)tic;
    wrenInterpret(core->currentVM, "main", code);
}

static const u8 DemoRom[] =
    {
#include "../build/assets/wrendemo.tic.dat"
};

static const u8 MarkRom[] =
    {
#include "../build/assets/wrenmark.tic.dat"
};

TIC_EXPORT const tic_script EXPORT_SCRIPT(Wren) =
    {
        .id = 16,
        .name = "wren",
        .fileExtension = ".wren",
        .projectComment = "//",
        {
            .init = initWren,
            .close = closeWren,
            .tick = callWrenTick,
            .boot = callWrenBoot,

            .callback =
                {
                    .scanline = callWrenScanline,
                    .border = callWrenBorder,
                    .menu = callWrenMenu,
                },
        },

        .getOutline = getWrenOutline,
        .eval = evalWren,

        .blockCommentStart = "/*",
        .blockCommentEnd = "*/",
        .blockCommentStart2 = NULL,
        .blockCommentEnd2 = NULL,
        .blockStringStart = NULL,
        .blockStringEnd = NULL,
        .singleComment = "//",
        .blockEnd = "}",

        .keywords = WrenKeywords,
        .keywordsCount = COUNT_OF(WrenKeywords),

        .demo = {DemoRom, sizeof DemoRom, NULL},
        .mark = {MarkRom, sizeof MarkRom, "wrenmark.tic"},
        .unicode = false,
        .byteEscape = "\\x%02X",
};

#if !defined(TIC_RUNTIME_STATIC)

#include "../../build/runtime_versions.h"
TIC_EXPORT const char* SCRIPT_RUNTIME_VERSION = TIC_RUNTIME_VERSION_WREN;

#endif