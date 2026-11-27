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

#include <ctype.h>
#include <math.h>
#include <s7.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* TicCore = "_TIC80";

tic_core* getSchemeCore(s7_scheme* sc)
{
    return s7_c_pointer(s7_name_to_value(sc, TicCore));
}

// lua reads numbers and numeric strings; s7_integer only reads integers, so a
// float or "1" would arrive at the C boundary as 0.
static double schemeNumber(s7_scheme* sc, s7_pointer value)
{
    if(s7_is_real(value))
        return s7_number_to_real(sc, value);

    if(s7_is_string(value))
    {
        const char* text = s7_string(value);
        char* end = NULL;
        const double number = strtod(text, &end);

        while(isspace((unsigned char)*end))
            end++;

        if(end != text && *end == '\0' && isfinite(number))
            return number;
    }

    return 0;
}

static s7_int schemeInteger(s7_scheme* sc, s7_pointer value)
{
    return (s7_int)schemeNumber(sc, value);
}

// lua_tointeger: a number that is not an exact integer gives 0.
static u32 schemePmemValue(s7_scheme* sc, s7_pointer value)
{
    const double number = schemeNumber(sc, value);

    if(number != floor(number) || number < -9223372036854775808.0 || number >= 9223372036854775808.0)
        return 0;

    return (u32)(s7_int)number;
}

s7_pointer scheme_print(s7_scheme* sc, s7_pointer args)
{
    //print(text x=0 y=0 color=15 fixed=false scale=1 smallfont=false) -> width
    const int argn = (s32)(s7_list_length(sc, args));

    if(argn == 0)
        return s7_make_integer(sc, 0);

    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const char* text = s7_string(s7_object_to_string(sc, s7_car(args), false));
    const s32 x = argn >= 3 ? (s32)schemeInteger(sc, s7_cadr(args)) : 0;
    const s32 y = argn >= 3 ? (s32)schemeInteger(sc, s7_caddr(args)) : 0;
    const u8 color = argn >= 4 ? (u8)(schemeInteger(sc, s7_cadddr(args)) % TIC_PALETTE_SIZE) : 15;
    const bool fixed = argn > 4 ? s7_boolean(sc, s7_list_ref(sc, args, 4)) : false;
    const s32 scale = argn > 5 ? (s32)schemeInteger(sc, s7_list_ref(sc, args, 5)) : 1;
    const bool alt = argn > 6 ? s7_boolean(sc, s7_list_ref(sc, args, 6)) : false;
    const s32 result = core->api.print(tic, text, x, y, color, fixed, scale, alt);
    return s7_make_integer(sc, result);
}
s7_pointer scheme_cls(s7_scheme* sc, s7_pointer args)
{
    // cls(color=0)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const u8 color = argn > 0 ? (u8)(s7_integer(s7_car(args))) : 0;
    core->api.cls(tic, color);
    return s7_nil(sc);
}
s7_pointer scheme_pix(s7_scheme* sc, s7_pointer args)
{
    // pix(x y color)\npix(x y) -> color
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 x = (s32)schemeInteger(sc, s7_car(args));
    const s32 y = (s32)schemeInteger(sc, s7_cadr(args));

    const int argn = (s32)(s7_list_length(sc, args));
    if(argn == 3)
    {
        const u8 color = (u8)schemeInteger(sc, s7_caddr(args));
        core->api.pix(tic, x, y, color, false);
        return s7_nil(sc);
    }
    else
    {
        return s7_make_integer(sc, core->api.pix(tic, x, y, 0, true));
    }
}
s7_pointer scheme_line(s7_scheme* sc, s7_pointer args)
{
    // line(x0 y0 x1 y1 color)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const float x0 = (float)schemeNumber(sc, s7_car(args));
    const float y0 = (float)schemeNumber(sc, s7_cadr(args));
    const float x1 = (float)schemeNumber(sc, s7_caddr(args));
    const float y1 = (float)schemeNumber(sc, s7_cadddr(args));
    const u32 color = (u32)schemeInteger(sc, s7_list_ref(sc, args, 4));
    core->api.line(tic, x0, y0, x1, y1, color);
    return s7_nil(sc);
}
s7_pointer scheme_rect(s7_scheme* sc, s7_pointer args)
{
    // rect(x y w h color)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 x = (s32)(s7_integer(s7_car(args)));
    const s32 y = (s32)(s7_integer(s7_cadr(args)));
    const s32 w = (s32)(s7_integer(s7_caddr(args)));
    const s32 h = (s32)(s7_integer(s7_cadddr(args)));
    const u32 color = (u32)(s7_integer(s7_list_ref(sc, args, 4)));
    core->api.rect(tic, x, y, w, h, color);
    return s7_nil(sc);
}
s7_pointer scheme_rectb(s7_scheme* sc, s7_pointer args)
{
    // rectb(x y w h color)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 x = (s32)(s7_integer(s7_car(args)));
    const s32 y = (s32)(s7_integer(s7_cadr(args)));
    const s32 w = (s32)(s7_integer(s7_caddr(args)));
    const s32 h = (s32)(s7_integer(s7_cadddr(args)));
    const u32 color = (u32)(s7_integer(s7_list_ref(sc, args, 4)));
    core->api.rectb(tic, x, y, w, h, color);
    return s7_nil(sc);
}
s7_pointer scheme_rrect(s7_scheme* sc, s7_pointer args)
{
    // rrect(x y w h color radius=-1 exponent=2)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 argn = (s32)s7_list_length(sc, args);
    const s32 x = (s32)s7_integer(s7_car(args));
    const s32 y = (s32)s7_integer(s7_cadr(args));
    const s32 w = (s32)s7_integer(s7_caddr(args));
    const s32 h = (s32)s7_integer(s7_cadddr(args));
    const u32 color = (u32)s7_integer(s7_list_ref(sc, args, 4));
    const s32 radius = argn >= 6 ? (s32)s7_integer(s7_list_ref(sc, args, 5)) : -1;
    const float exponent = argn >= 7 ? (float)s7_real(s7_list_ref(sc, args, 6)) : 2.0f;

    core->api.rrect(tic, x, y, w, h, color, radius, exponent);
    return s7_nil(sc);
}
s7_pointer scheme_rrectb(s7_scheme* sc, s7_pointer args)
{
    // rrectb(x y w h color radius=-1 exponent=2)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 argn = (s32)s7_list_length(sc, args);
    const s32 x = (s32)s7_integer(s7_car(args));
    const s32 y = (s32)s7_integer(s7_cadr(args));
    const s32 w = (s32)s7_integer(s7_caddr(args));
    const s32 h = (s32)s7_integer(s7_cadddr(args));
    const u32 color = (u32)s7_integer(s7_list_ref(sc, args, 4));
    const s32 radius = argn >= 6 ? (s32)s7_integer(s7_list_ref(sc, args, 5)) : -1;
    const float exponent = argn >= 7 ? (float)s7_real(s7_list_ref(sc, args, 6)) : 2.0f;

    core->api.rrectb(tic, x, y, w, h, color, radius, exponent);
    return s7_nil(sc);
}

void parseTransparentColorsArg(s7_scheme* sc, s7_pointer colorkey, u8* out_transparent_colors, u8* out_count)
{
    *out_count = 0;
    if(s7_is_list(sc, colorkey))
    {
        const s32 arg_color_count = (s32)(s7_list_length(sc, colorkey));
        const u8 color_count = arg_color_count < TIC_PALETTE_SIZE ? (u8)arg_color_count : TIC_PALETTE_SIZE;
        for(u8 i = 0; i < color_count; ++i)
        {
            s7_pointer c = s7_list_ref(sc, colorkey, i);
            out_transparent_colors[i] = s7_is_integer(c) ? (u8)(s7_integer(c)) : 0;
            ++(*out_count);
        }
    }
    else if(s7_is_integer(colorkey))
    {
        out_transparent_colors[0] = (u8)s7_integer(colorkey);
        *out_count = 1;
    }
}

s7_pointer scheme_spr(s7_scheme* sc, s7_pointer args)
{
    // spr(id x y colorkey=-1 scale=1 flip=0 rotate=0 w=1 h=1)
    const int argn = (s32)(s7_list_length(sc, args));
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 id = (s32)(s7_integer(s7_car(args)));
    const s32 x = (s32)(s7_integer(s7_cadr(args)));
    const s32 y = (s32)(s7_integer(s7_caddr(args)));

    static u8 trans_colors[TIC_PALETTE_SIZE];
    u8 trans_count = 0;
    if(argn > 3)
    {
        s7_pointer colorkey = s7_cadddr(args);
        parseTransparentColorsArg(sc, colorkey, trans_colors, &trans_count);
    }

    const s32 scale = argn > 4 ? (s32)(s7_integer(s7_list_ref(sc, args, 4))) : 1;
    const s32 flip = argn > 5 ? (s32)(s7_integer(s7_list_ref(sc, args, 5))) : 0;
    const s32 rotate = argn > 6 ? (s32)(s7_integer(s7_list_ref(sc, args, 6))) : 0;
    const s32 w = argn > 7 ? (s32)(s7_integer(s7_list_ref(sc, args, 7))) : 1;
    const s32 h = argn > 8 ? (s32)(s7_integer(s7_list_ref(sc, args, 8))) : 1;
    core->api.spr(tic, id, x, y, w, h, trans_colors, trans_count, scale, (tic_flip)flip, (tic_rotate)rotate);
    return s7_nil(sc);
}
s7_pointer scheme_btn(s7_scheme* sc, s7_pointer args)
{
    // btn(id) -> pressed
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));

    if(argn == 0)
        return s7_make_integer(sc, core->api.btn(tic, -1));

    return s7_make_boolean(sc, core->api.btn(tic, (s32)schemeInteger(sc, s7_car(args)) & 0x1f));
}
s7_pointer scheme_btnp(s7_scheme* sc, s7_pointer args)
{
    // btnp(id hold=-1 period=-1) -> pressed
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));

    if(argn == 0)
        return s7_make_integer(sc, core->api.btnp(tic, -1, -1, -1));

    const s32 id = (s32)schemeInteger(sc, s7_car(args)) & 0x1f;
    const s32 hold = argn > 1 ? (s32)schemeInteger(sc, s7_cadr(args)) : -1;
    const s32 period = argn > 2 ? (s32)schemeInteger(sc, s7_caddr(args)) : -1;

    return s7_make_boolean(sc, core->api.btnp(tic, id, hold, period));
}
s7_pointer scheme_btnr(s7_scheme* sc, s7_pointer args)
{
    // btnr(id) -> released
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));

    if(argn == 0)
        return s7_make_integer(sc, core->api.btnr(tic, -1));

    return s7_make_boolean(sc, core->api.btnr(tic, (s32)schemeInteger(sc, s7_car(args)) & 0x1f));
}

u8 get_note_base(char c)
{
    switch(c)
    {
        case 'C': return 0;
        case 'D': return 2;
        case 'E': return 4;
        case 'F': return 5;
        case 'G': return 7;
        case 'A': return 9;
        case 'B': return 11;
        default: return 255;
    }
}

u8 get_note_modif(char c)
{
    switch(c)
    {
        case '-': return 0;
        case '#': return 1;
        default: return 255;
    }
}

u8 get_note_octave(char c)
{
    if(c >= '0' && c <= '8')
        return c - '0';
    else
        return 255;
}

s7_pointer scheme_sfx(s7_scheme* sc, s7_pointer args)
{
    // sfx(id note=-1 duration=-1 channel=0 volume=15 speed=-1)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 id = (s32)(s7_integer(s7_car(args)));

    const int argn = (s32)(s7_list_length(sc, args));
    int note = -1;
    int octave = -1;
    if(id >= 0 && id < SFX_COUNT)
    {
        tic_sample* effect = tic->ram->sfx.samples.data + id;
        note = effect->note;
        octave = effect->octave;
    }
    if(argn > 1)
    {
        s7_pointer note_ptr = s7_cadr(args);
        if(s7_is_integer(note_ptr))
        {
            const s32 raw_note = (s32)(s7_integer(note_ptr));
            if(raw_note != -1)
            {
                note = raw_note % 12;
                octave = raw_note / 12;
            }
            /* else { */
            /*     char buffer[100]; */
            /*     snprintf(buffer, 99, "Invalid sfx note given: %d\n", raw_note); */
            /*     tic->data->error(tic->data->data, buffer); */
            /* } */
        }
        else if(s7_is_string(note_ptr))
        {
            const char* note_str = s7_string(note_ptr);
            const u8 len = (u8)(s7_string_length(note_ptr));
            if(len == 3)
            {
                const u8 modif = get_note_modif(note_str[1]);
                note = get_note_base(note_str[0]);
                octave = get_note_octave(note_str[2]);
                if(note < 255 || modif < 255 || octave < 255)
                {
                    note = note + modif;
                }
                else
                {
                    note = octave = 255;
                }
            }
            /* if (note == 255 || octave == 255) { */
            /*     char buffer[100]; */
            /*     snprintf(buffer, 99, "Invalid sfx note given: %s\n", note_str); */
            /*     tic->data->error(tic->data->data, buffer); */
            /* } */
        }
    }

    const s32 duration = argn > 2 ? (s32)(s7_integer(s7_caddr(args))) : -1;
    const s32 channel = argn > 3 ? (s32)(s7_integer(s7_cadddr(args))) : 0;

    s32 volumes[TIC80_SAMPLE_CHANNELS] = {MAX_VOLUME, MAX_VOLUME};
    if(argn > 4)
    {
        s7_pointer volume_arg = s7_list_ref(sc, args, 4);
        if(s7_is_integer(volume_arg))
        {
            volumes[0] = volumes[1] = s7_integer(volume_arg) & 0xF;
        }
        else if(s7_is_list(sc, volume_arg) && s7_list_length(sc, volume_arg) == 2)
        {
            volumes[0] = s7_integer(s7_car(volume_arg)) & 0xF;
            volumes[1] = s7_integer(s7_cadr(volume_arg)) & 0xF;
        }
    }
    s32 speed = argn > 5 ? (s32)(s7_integer(s7_list_ref(sc, args, 5))) : -1;
    if(speed == -1)
    {
        if(id >= 0 && id < SFX_COUNT)
        {
            speed = (tic->ram->sfx.samples.data + id)->speed;
        }
        else
        {
            speed = SFX_DEF_SPEED;
        }
    }

    core->api.sfx(tic, id, note, octave, duration, channel, volumes[0], volumes[1], speed);
    return s7_nil(sc);
}

typedef struct
{
    s7_scheme* sc;
    s7_pointer callback;
} RemapData;

static void remapCallback(void* data, s32 x, s32 y, RemapResult* result)
{
    RemapData* remap = (RemapData*)data;
    s7_scheme* sc = remap->sc;

    // (callback index x y) -> (list index flip rotate)
    s7_pointer callbackResult = s7_call(sc, remap->callback,
                                        s7_cons(sc, s7_make_integer(sc, result->index),
                                                s7_cons(sc, s7_make_integer(sc, x),
                                                        s7_cons(sc, s7_make_integer(sc, y),
                                                                s7_nil(sc)))));

    if(s7_is_list(sc, callbackResult) && s7_list_length(sc, callbackResult) == 3)
    {
        result->index = (u8)(s7_integer(s7_car(callbackResult)));
        result->flip = (tic_flip)s7_integer(s7_cadr(callbackResult));
        result->rotate = (tic_rotate)s7_integer(s7_caddr(callbackResult));
    }
}

s7_pointer scheme_map(s7_scheme* sc, s7_pointer args)
{
    // map(x=0 y=0 w=30 h=17 sx=0 sy=0 colorkey=-1 scale=1 remap=nil)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));

    // every argument is optional: reading one that is not there dereferences
    // the empty list, which is how a bare map() used to crash
    const s32 x = argn > 0 ? (s32)(s7_integer(s7_car(args))) : 0;
    const s32 y = argn > 1 ? (s32)(s7_integer(s7_cadr(args))) : 0;
    const s32 w = argn > 2 ? (s32)(s7_integer(s7_caddr(args))) : TIC_MAP_SCREEN_WIDTH;
    const s32 h = argn > 3 ? (s32)(s7_integer(s7_cadddr(args))) : TIC_MAP_SCREEN_HEIGHT;
    const s32 sx = argn > 4 ? (s32)(s7_integer(s7_list_ref(sc, args, 4))) : 0;
    const s32 sy = argn > 5 ? (s32)(s7_integer(s7_list_ref(sc, args, 5))) : 0;

    static u8 trans_colors[TIC_PALETTE_SIZE];
    u8 trans_count = 0;
    if(argn > 6)
    {
        s7_pointer colorkey = s7_list_ref(sc, args, 6);
        parseTransparentColorsArg(sc, colorkey, trans_colors, &trans_count);
    }

    const s32 scale = argn > 7 ? (s32)(s7_integer(s7_list_ref(sc, args, 7))) : 1;

    RemapFunc remap = NULL;
    RemapData data;
    if(argn > 8)
    {
        remap = remapCallback;
        data.sc = sc;
        data.callback = s7_list_ref(sc, args, 8);
    }
    core->api.map(tic, x, y, w, h, sx, sy, trans_colors, trans_count, scale, remap, &data);
    return s7_nil(sc);
}
s7_pointer scheme_mget(s7_scheme* sc, s7_pointer args)
{
    // mget(x y) -> tile_id
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 x = (s32)(s7_integer(s7_car(args)));
    const s32 y = (s32)(s7_integer(s7_cadr(args)));
    return s7_make_integer(sc, core->api.mget(tic, x, y));
}
s7_pointer scheme_mset(s7_scheme* sc, s7_pointer args)
{
    // mset(x y tile_id)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 x = (s32)(s7_integer(s7_car(args)));
    const s32 y = (s32)(s7_integer(s7_cadr(args)));
    const u8 tile_id = (u8)(s7_integer(s7_caddr(args)));
    core->api.mset(tic, x, y, tile_id);
    return s7_nil(sc);
}
s7_pointer scheme_peek(s7_scheme* sc, s7_pointer args)
{
    // peek(addr bits=8) -> value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 addr = (s32)(s7_integer(s7_car(args)));
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 bits = argn > 1 ? (s32)(s7_integer(s7_cadr(args))) : 8;
    return s7_make_integer(sc, core->api.peek(tic, addr, bits));
}
s7_pointer scheme_poke(s7_scheme* sc, s7_pointer args)
{
    // poke(addr value bits=8)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 addr = (s32)(s7_integer(s7_car(args)));
    const s32 value = (s32)(s7_integer(s7_cadr(args)));
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 bits = argn > 2 ? (s32)(s7_integer(s7_caddr(args))) : 8;
    core->api.poke(tic, addr, (u8)(value), bits);
    return s7_nil(sc);
}
s7_pointer scheme_peek1(s7_scheme* sc, s7_pointer args)
{
    // peek1(addr) -> value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 addr = (s32)(s7_integer(s7_car(args)));
    return s7_make_integer(sc, core->api.peek1(tic, addr));
}
s7_pointer scheme_poke1(s7_scheme* sc, s7_pointer args)
{
    // poke1(addr value)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 addr = (s32)(s7_integer(s7_car(args)));
    const s32 value = (s32)(s7_integer(s7_cadr(args)));
    core->api.poke1(tic, addr, (u8)(value));
    return s7_nil(sc);
}
s7_pointer scheme_peek2(s7_scheme* sc, s7_pointer args)
{
    // peek2(addr) -> value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 addr = (s32)(s7_integer(s7_car(args)));
    return s7_make_integer(sc, core->api.peek2(tic, addr));
}
s7_pointer scheme_poke2(s7_scheme* sc, s7_pointer args)
{
    // poke2(addr value)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 addr = (s32)(s7_integer(s7_car(args)));
    const s32 value = (s32)(s7_integer(s7_cadr(args)));
    core->api.poke2(tic, addr, (u8)(value));
    return s7_nil(sc);
}
s7_pointer scheme_peek4(s7_scheme* sc, s7_pointer args)
{
    // peek4(addr) -> value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 addr = (s32)(s7_integer(s7_car(args)));
    return s7_make_integer(sc, core->api.peek4(tic, addr));
}
s7_pointer scheme_poke4(s7_scheme* sc, s7_pointer args)
{
    // poke4(addr value)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 addr = (s32)(s7_integer(s7_car(args)));
    const s32 value = (s32)(s7_integer(s7_cadr(args)));
    core->api.poke4(tic, addr, (u8)(value));
    return s7_nil(sc);
}
s7_pointer scheme_memcpy(s7_scheme* sc, s7_pointer args)
{
    // memcpy(dest source size)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 dest = (s32)(s7_integer(s7_car(args)));
    const s32 source = (s32)(s7_integer(s7_cadr(args)));
    const s32 size = (s32)(s7_integer(s7_caddr(args)));

    core->api.memcpy(tic, dest, source, size);
    return s7_nil(sc);
}
s7_pointer scheme_memset(s7_scheme* sc, s7_pointer args)
{
    // memset(dest value size)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 dest = (s32)(s7_integer(s7_car(args)));
    const s32 value = (s32)(s7_integer(s7_cadr(args)));
    const s32 size = (s32)(s7_integer(s7_caddr(args)));

    core->api.memset(tic, dest, (u8)(value), size);
    return s7_nil(sc);
}
s7_pointer scheme_trace(s7_scheme* sc, s7_pointer args)
{
    // trace(message color=15)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const char* msg = s7_string(s7_car(args));
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 color = argn > 1 ? (s32)(s7_integer(s7_cadr(args))) : 15;
    core->api.trace(tic, msg, (u8)(color));
    return s7_nil(sc);
}
s7_pointer scheme_pmem(s7_scheme* sc, s7_pointer args)
{
    // pmem(index value)
    // pmem(index) -> value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 index = (s32)schemeInteger(sc, s7_car(args));

    if(index < 0 || (u32)index >= TIC_PERSISTENT_SIZE)
        return s7_out_of_range_error(sc, "pmem", 1, s7_car(args), "invalid persistent index");

    const u32 value = core->api.pmem(tic, index, 0, false);

    if(argn > 1)
        core->api.pmem(tic, index, schemePmemValue(sc, s7_cadr(args)), true);

    return s7_make_integer(sc, value);
}
s7_pointer scheme_time(s7_scheme* sc, s7_pointer args)
{
    (void)args;
    // time() -> ticks
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    return s7_make_real(sc, core->api.time(tic));
}
s7_pointer scheme_tstamp(s7_scheme* sc, s7_pointer args)
{
    (void)args;
    // tstamp() -> timestamp
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    return s7_make_integer(sc, core->api.tstamp(tic));
}
s7_pointer scheme_exit(s7_scheme* sc, s7_pointer args)
{
    (void)args;
    // exit()
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    core->api.exit(tic);
    return s7_nil(sc);
}
s7_pointer scheme_font(s7_scheme* sc, s7_pointer args)
{
    // font(text x y chromakey char_width char_height fixed=false scale=1 alt=false) -> width
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const char* text = s7_string(s7_car(args));
    const s32 x = (s32)(s7_integer(s7_cadr(args)));
    const s32 y = (s32)(s7_integer(s7_caddr(args)));

    static u8 trans_colors[TIC_PALETTE_SIZE];
    u8 trans_count = 0;
    s7_pointer colorkey = s7_cadddr(args);
    parseTransparentColorsArg(sc, colorkey, trans_colors, &trans_count);

    const s32 w = (s32)(s7_integer(s7_list_ref(sc, args, 4)));
    const s32 h = (s32)(s7_integer(s7_list_ref(sc, args, 5)));
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 fixed = argn > 6 ? s7_boolean(sc, s7_list_ref(sc, args, 6)) : false;
    const s32 scale = argn > 7 ? (s32)(s7_integer(s7_list_ref(sc, args, 7))) : 1;
    const s32 alt = argn > 8 ? s7_boolean(sc, s7_list_ref(sc, args, 8)) : false;

    return s7_make_integer(sc, core->api.font(tic, text, x, y, trans_colors, trans_count, w, h, fixed, scale, alt));
}
s7_pointer scheme_mouse(s7_scheme* sc, s7_pointer args)
{
    (void)args;
    // mouse() -> x y left middle right scrollx scrolly
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const tic_point point = core->api.mouse(tic);
    const tic80_mouse* mouse = &((tic_core*)tic)->memory.ram->input.mouse;

    return s7_cons(sc, s7_make_integer(sc, point.x),
                   s7_cons(sc, s7_make_integer(sc, point.y),
                           s7_cons(sc, s7_make_integer(sc, mouse->left),
                                   s7_cons(sc, s7_make_integer(sc, mouse->middle),
                                           s7_cons(sc, s7_make_integer(sc, mouse->right),
                                                   s7_cons(sc, s7_make_integer(sc, mouse->scrollx),
                                                           s7_cons(sc, s7_make_integer(sc, mouse->scrolly),
                                                                   s7_nil(sc))))))));
}
s7_pointer scheme_circ(s7_scheme* sc, s7_pointer args)
{
    // circ(x y radius color)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 x = (s32)(s7_integer(s7_car(args)));
    const s32 y = (s32)(s7_integer(s7_cadr(args)));
    const s32 radius = (s32)(s7_integer(s7_caddr(args)));
    const s32 color = (s32)(s7_integer(s7_cadddr(args)));
    core->api.circ(tic, x, y, radius, (u32)(color));
    return s7_nil(sc);
}
s7_pointer scheme_circb(s7_scheme* sc, s7_pointer args)
{
    // circb(x y radius color)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 x = (s32)(s7_integer(s7_car(args)));
    const s32 y = (s32)(s7_integer(s7_cadr(args)));
    const s32 radius = (s32)(s7_integer(s7_caddr(args)));
    const s32 color = (s32)(s7_integer(s7_cadddr(args)));
    core->api.circb(tic, x, y, radius, (u32)(color));
    return s7_nil(sc);
}
s7_pointer scheme_elli(s7_scheme* sc, s7_pointer args)
{
    // elli(x y a b color)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 x = (s32)(s7_integer(s7_car(args)));
    const s32 y = (s32)(s7_integer(s7_cadr(args)));
    const s32 a = (s32)(s7_integer(s7_caddr(args)));
    const s32 b = (s32)(s7_integer(s7_cadddr(args)));
    const s32 color = (s32)(s7_integer(s7_list_ref(sc, args, 4)));
    core->api.elli(tic, x, y, a, b, (u32)(color));
    return s7_nil(sc);
}
s7_pointer scheme_ellib(s7_scheme* sc, s7_pointer args)
{
    // ellib(x y a b color)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 x = (s32)(s7_integer(s7_car(args)));
    const s32 y = (s32)(s7_integer(s7_cadr(args)));
    const s32 a = (s32)(s7_integer(s7_caddr(args)));
    const s32 b = (s32)(s7_integer(s7_cadddr(args)));
    const s32 color = (s32)(s7_integer(s7_list_ref(sc, args, 4)));
    core->api.ellib(tic, x, y, a, b, (u32)(color));
    return s7_nil(sc);
}
s7_pointer scheme_paint(s7_scheme* sc, s7_pointer args)
{
    // paint(x y color bordercolor=-1)
    const int argn = (s32)(s7_list_length(sc, args));
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 x = (s32)(s7_integer(s7_car(args)));
    const s32 y = (s32)(s7_integer(s7_cadr(args)));
    const u32 color = (u32)(s7_integer(s7_caddr(args)));
    const s32 bordercolor = argn >= 4 ? (s32)(s7_integer(s7_cadddr(args))) : -1;
    core->api.paint(tic, x, y, color, (u8)(bordercolor));
    return s7_nil(sc);
}
s7_pointer scheme_tri(s7_scheme* sc, s7_pointer args)
{
    // tri(x1 y1 x2 y2 x3 y3 color)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 x1 = (s32)(s7_integer(s7_car(args)));
    const s32 y1 = (s32)(s7_integer(s7_cadr(args)));
    const s32 x2 = (s32)(s7_integer(s7_caddr(args)));
    const s32 y2 = (s32)(s7_integer(s7_cadddr(args)));
    const s32 x3 = (s32)(s7_integer(s7_list_ref(sc, args, 4)));
    const s32 y3 = (s32)(s7_integer(s7_list_ref(sc, args, 5)));
    const s32 color = (s32)(s7_integer(s7_list_ref(sc, args, 6)));
    core->api.tri(tic, (float)(x1), (float)(y1), (float)(x2), (float)(y2), (float)(x3), (float)y3, (u32)(color));
    return s7_nil(sc);
}
s7_pointer scheme_trib(s7_scheme* sc, s7_pointer args)
{
    // trib(x1 y1 x2 y2 x3 y3 color)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 x1 = (s32)(s7_integer(s7_car(args)));
    const s32 y1 = (s32)(s7_integer(s7_cadr(args)));
    const s32 x2 = (s32)(s7_integer(s7_caddr(args)));
    const s32 y2 = (s32)(s7_integer(s7_cadddr(args)));
    const s32 x3 = (s32)(s7_integer(s7_list_ref(sc, args, 4)));
    const s32 y3 = (s32)(s7_integer(s7_list_ref(sc, args, 5)));
    const s32 color = (s32)(s7_integer(s7_list_ref(sc, args, 6)));
    core->api.trib(tic, (float)(x1), (float)(y1), (float)(x2), (float)(y2), (float)(x3), (float)y3, (u32)(color));
    return s7_nil(sc);
}
s7_pointer scheme_ttri(s7_scheme* sc, s7_pointer args)
{
    // ttri(x1 y1 x2 y2 x3 y3 u1 v1 u2 v2 u3 v3 texsrc=0 chromakey=-1 z1=0 z2=0 z3=0)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 x1 = (s32)(s7_integer(s7_car(args)));
    const s32 y1 = (s32)(s7_integer(s7_cadr(args)));
    const s32 x2 = (s32)(s7_integer(s7_caddr(args)));
    const s32 y2 = (s32)(s7_integer(s7_cadddr(args)));
    const s32 x3 = (s32)(s7_integer(s7_list_ref(sc, args, 4)));
    const s32 y3 = (s32)(s7_integer(s7_list_ref(sc, args, 5)));
    const s32 u1 = (s32)(s7_integer(s7_list_ref(sc, args, 6)));
    const s32 v1 = (s32)(s7_integer(s7_list_ref(sc, args, 7)));
    const s32 u2 = (s32)(s7_integer(s7_list_ref(sc, args, 8)));
    const s32 v2 = (s32)(s7_integer(s7_list_ref(sc, args, 9)));
    const s32 u3 = (s32)(s7_integer(s7_list_ref(sc, args, 10)));
    const s32 v3 = (s32)(s7_integer(s7_list_ref(sc, args, 11)));

    const int argn = (s32)(s7_list_length(sc, args));
    const tic_texture_src texsrc = (tic_texture_src)(argn > 12 ? s7_integer(s7_list_ref(sc, args, 12)) : 0);

    static u8 trans_colors[TIC_PALETTE_SIZE];
    u8 trans_count = 0;

    if(argn > 13)
    {
        s7_pointer colorkey = s7_list_ref(sc, args, 13);
        parseTransparentColorsArg(sc, colorkey, trans_colors, &trans_count);
    }

    bool depth = argn > 14 ? true : false;
    const s32 z1 = argn > 14 ? (s32)(s7_integer(s7_list_ref(sc, args, 14))) : 0;
    const s32 z2 = argn > 15 ? (s32)(s7_integer(s7_list_ref(sc, args, 15))) : 0;
    const s32 z3 = argn > 16 ? (s32)(s7_integer(s7_list_ref(sc, args, 16))) : 0;

    core->api.ttri(tic, (float)(x1), (float)(y1), (float)(x2), (float)(y2), (float)(x3), (float)(y3), (float)(u1), (float)(v1), (float)(u2), (float)(v2), (float)(u3), (float)(v3), texsrc, trans_colors, trans_count, (float)(z1), (float)(z2), (float)z3, depth);
    return s7_nil(sc);
}
s7_pointer scheme_clip(s7_scheme* sc, s7_pointer args)
{
    // clip(x y width height)
    // clip()
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    if(argn != 4)
    {
        core->api.clip(tic, 0, 0, TIC80_WIDTH, TIC80_HEIGHT);
    }
    else
    {
        const s32 x = (s32)(s7_integer(s7_car(args)));
        const s32 y = (s32)(s7_integer(s7_cadr(args)));
        const s32 w = (s32)(s7_integer(s7_caddr(args)));
        const s32 h = (s32)(s7_integer(s7_cadddr(args)));
        core->api.clip(tic, x, y, w, h);
    }
    return s7_nil(sc);
}
s7_pointer scheme_music(s7_scheme* sc, s7_pointer args)
{
    // music(track=-1 frame=-1 row=-1 loop=true sustain=false tempo=-1 speed=-1)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));

    if(argn == 0)
    {
        core->api.music(tic, -1, 0, 0, false, false, -1, -1);
        return s7_nil(sc);
    }

    const s32 track = (s32)schemeInteger(sc, s7_car(args));

    if(track > MUSIC_TRACKS - 1)
        return s7_error(sc, s7_make_symbol(sc, "error"),
                        s7_list(sc, 1, s7_make_string(sc, "invalid music track index")));

    const s32 frame = argn > 1 ? (s32)schemeInteger(sc, s7_cadr(args)) : -1;
    const s32 row = argn > 2 ? (s32)schemeInteger(sc, s7_caddr(args)) : -1;
    const bool loop = argn > 3 ? s7_boolean(sc, s7_cadddr(args)) : true;
    const bool sustain = argn > 4 ? s7_boolean(sc, s7_list_ref(sc, args, 4)) : false;
    const s32 tempo = argn > 5 ? (s32)schemeInteger(sc, s7_list_ref(sc, args, 5)) : -1;
    const s32 speed = argn > 6 ? (s32)schemeInteger(sc, s7_list_ref(sc, args, 6)) : -1;

    core->api.music(tic, -1, 0, 0, false, false, -1, -1);
    core->api.music(tic, track, frame, row, loop, sustain, tempo, speed);
    return s7_nil(sc);
}
s7_pointer scheme_sync(s7_scheme* sc, s7_pointer args)
{
    // sync(mask=0 bank=0 tocart=false)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const u32 mask = argn > 0 ? (u32)s7_integer(s7_car(args)) : 0;
    const s32 bank = argn > 1 ? (s32)(s7_integer(s7_cadr(args))) : 0;
    const bool tocart = argn > 2 ? s7_boolean(sc, s7_caddr(args)) : false;
    core->api.sync(tic, mask, bank, tocart);
    return s7_nil(sc);
}
s7_pointer scheme_vbank(s7_scheme* sc, s7_pointer args)
{
    // vbank(bank) -> prev
    // vbank() -> prev
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));

    const s32 prev = ((tic_core*)tic)->state.vbank.id;
    if(argn == 1)
    {
        const s32 bank = (s32)(s7_integer(s7_car(args)));
        core->api.vbank(tic, bank);
    }
    return s7_make_integer(sc, prev);
}
s7_pointer scheme_reset(s7_scheme* sc, s7_pointer args)
{
    (void)args;
    // reset()
    tic_core* core = getSchemeCore(sc);
    core->state.initialized = false;
    return s7_nil(sc);
}
s7_pointer scheme_key(s7_scheme* sc, s7_pointer args)
{
    //key(code=-1) -> pressed
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const tic_key code = argn > 0 ? (tic_key)(s7_integer(s7_car(args))) : tic_key_unknown;
    return s7_make_boolean(sc, core->api.key(tic, code));
}
s7_pointer scheme_keyp(s7_scheme* sc, s7_pointer args)
{
    // keyp(code=-1 hold=-1 period=-1) -> pressed
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const tic_key code = argn > 0 ? (tic_key)(s7_integer(s7_car(args))) : tic_key_unknown;
    const s32 hold = argn > 1 ? (s32)(s7_integer(s7_cadr(args))) : -1;
    const s32 period = argn > 2 ? (s32)(s7_integer(s7_caddr(args))) : -1;
    return s7_make_boolean(sc, core->api.keyp(tic, code, hold, period));
}
s7_pointer scheme_keyr(s7_scheme* sc, s7_pointer args)
{
    //keyr(code=-1) -> released
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const tic_key code = argn > 0 ? (tic_key)(s7_integer(s7_car(args))) : tic_key_unknown;
    return s7_make_boolean(sc, core->api.keyr(tic, code));
}
s7_pointer scheme_fget(s7_scheme* sc, s7_pointer args)
{
    // fget(sprite_id flag) -> bool
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 sprite_id = (s32)(s7_integer(s7_car(args)));
    const u8 flag = (u8)(s7_integer(s7_cadr(args)));
    return s7_make_boolean(sc, core->api.fget(tic, sprite_id, flag));
}
s7_pointer scheme_fset(s7_scheme* sc, s7_pointer args)
{
    // fset(sprite_id flag bool)
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const s32 sprite_id = (s32)(s7_integer(s7_car(args)));
    const u8 flag = (u8)(s7_integer(s7_cadr(args)));
    const bool val = s7_boolean(sc, s7_caddr(args));
    core->api.fset(tic, sprite_id, flag, val);
    return s7_nil(sc);
}

s7_pointer scheme_vqt(s7_scheme* sc, s7_pointer args)
{
    // vqt(int bin) -> float_value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 bin = argn > 0 ? (s32)(s7_integer(s7_car(args))) : 0;

    return s7_make_real(sc, core->api.vqt(tic, bin));
}

s7_pointer scheme_vqts(s7_scheme* sc, s7_pointer args)
{
    // vqts(int bin) -> float_value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 bin = argn > 0 ? (s32)(s7_integer(s7_car(args))) : 0;

    return s7_make_real(sc, core->api.vqts(tic, bin));
}

s7_pointer scheme_vqtr(s7_scheme* sc, s7_pointer args)
{
    // vqtr(int bin) -> float_value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 bin = argn > 0 ? (s32)(s7_integer(s7_car(args))) : 0;

    return s7_make_real(sc, core->api.vqtr(tic, bin));
}

s7_pointer scheme_vqtrs(s7_scheme* sc, s7_pointer args)
{
    // vqtrs(int bin) -> float_value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 bin = argn > 0 ? (s32)(s7_integer(s7_car(args))) : 0;

    return s7_make_real(sc, core->api.vqtrs(tic, bin));
}

s7_pointer scheme_vqtw(s7_scheme* sc, s7_pointer args)
{
    // vqtw(int bin) -> float_value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 bin = argn > 0 ? (s32)(s7_integer(s7_car(args))) : 0;

    return s7_make_real(sc, core->api.vqtw(tic, bin));
}

s7_pointer scheme_vqtsw(s7_scheme* sc, s7_pointer args)
{
    // vqtsw(int bin) -> float_value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 bin = argn > 0 ? (s32)(s7_integer(s7_car(args))) : 0;

    return s7_make_real(sc, core->api.vqtsw(tic, bin));
}

s7_pointer scheme_vqtrw(s7_scheme* sc, s7_pointer args)
{
    // vqtrw(int bin) -> float_value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 bin = argn > 0 ? (s32)(s7_integer(s7_car(args))) : 0;

    return s7_make_real(sc, core->api.vqtrw(tic, bin));
}

s7_pointer scheme_vqtrsw(s7_scheme* sc, s7_pointer args)
{
    // vqtrsw(int bin) -> float_value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 bin = argn > 0 ? (s32)(s7_integer(s7_car(args))) : 0;

    return s7_make_real(sc, core->api.vqtrsw(tic, bin));
}

s7_pointer scheme_fft(s7_scheme* sc, s7_pointer args)
{
    // fft(int start_freq, int end_freq=-1) -> float_value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;

    const int argn = (s32)(s7_list_length(sc, args));
    const s32 start_freq = argn > 0 ? (s32)(s7_integer(s7_car(args))) : -1;
    const s32 end_freq = argn > 1 ? (s32)(s7_integer(s7_cadr(args))) : -1;

    return s7_make_real(sc, core->api.fft(tic, start_freq, end_freq));
}

s7_pointer scheme_fftr(s7_scheme* sc, s7_pointer args)
{
    // fftr(int start_freq, int end_freq=-1) -> float_value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;

    const int argn = (s32)(s7_list_length(sc, args));
    const s32 start_freq = argn > 0 ? (s32)(s7_integer(s7_car(args))) : -1;
    const s32 end_freq = argn > 1 ? (s32)(s7_integer(s7_cadr(args))) : -1;

    return s7_make_real(sc, core->api.fftr(tic, start_freq, end_freq));
}

s7_pointer scheme_fftrs(s7_scheme* sc, s7_pointer args)
{
    // fftrs(int start_freq, int end_freq=-1) -> float_value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;

    const int argn = (s32)(s7_list_length(sc, args));
    const s32 start_freq = argn > 0 ? (s32)(s7_integer(s7_car(args))) : -1;
    const s32 end_freq = argn > 1 ? (s32)(s7_integer(s7_cadr(args))) : -1;

    return s7_make_real(sc, core->api.fftrs(tic, start_freq, end_freq));
}

s7_pointer scheme_ffts(s7_scheme* sc, s7_pointer args)
{
    // ffts(int start_freq, int end_freq=-1) -> float_value
    tic_core* core = getSchemeCore(sc);
    tic_mem* tic = (tic_mem*)core;
    const int argn = (s32)(s7_list_length(sc, args));
    const s32 start_freq = argn > 0 ? (s32)(s7_integer(s7_car(args))) : -1;
    const s32 end_freq = argn > 1 ? (s32)(s7_integer(s7_cadr(args))) : -1;

    return s7_make_real(sc, core->api.ffts(tic, start_freq, end_freq));
}

// The lua reference accepts these without arguments: print() draws nothing,
// btn()/btnp()/btnr() read the whole pad, vbank() only reports the bank.
static bool apiAllowsEmpty(const char* name)
{
    return !strcmp(name, "t80::print") || !strcmp(name, "t80::btn") ||
           !strcmp(name, "t80::btnp") || !strcmp(name, "t80::btnr") ||
           !strcmp(name, "t80::vbank");
}

// The API help points at a console topic through a token; a Scheme docstring
// has no console, so it names the manual instead.
static char* schemeFillHelp(const char* text)
{
    static const char Token[] = "$FILL_PATTERNS$";
    static const char With[] = "the fill patterns section of the TIC-80 manual";

    const char* found = strstr(text, Token);
    if(!found) return NULL;

    enum
    {
        TokenLen = sizeof Token - 1,
        WithLen = sizeof With - 1,
    };

    size_t length = strlen(text);
    char* result = malloc(length - TokenLen + WithLen + 1);

    if(result)
    {
        size_t head = (size_t)(found - text);
        memcpy(result, text, head);
        memcpy(result + head, With, WithLen);
        strcpy(result + head + WithLen, found + TokenLen);
    }

    return result;
}

static void initAPI(tic_core* core)
{
    s7_scheme* sc = core->currentVM;

#define API_FUNC_DEF(name, desc, helpstr, count, reqcount, ...) \
    {scheme_##name, desc "\n" helpstr, count, reqcount, "t80::" #name},

    static const struct
    {
        s7_function func;
        const char* helpstr;
        int count;
        int reqcount;
        const char* name;
    } ApiItems[] =
        {TIC_API_LIST(API_FUNC_DEF)};

#undef API_FUNC_DEF

    for(s32 i = 0; i < COUNT_OF(ApiItems); i++)
    {
        const int required = apiAllowsEmpty(ApiItems[i].name) ? 0 : ApiItems[i].reqcount;
        char* help = schemeFillHelp(ApiItems[i].helpstr);

        s7_define_function(sc,
                           ApiItems[i].name,
                           ApiItems[i].func,
                           required,
                           ApiItems[i].count - required, // opt count
                           false,                        // rest_arg
                           help ? help : ApiItems[i].helpstr);

        free(help);
    }
}

static void closeScheme(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;

    if(core->currentVM)
    {
        s7_free(core->currentVM);
        core->currentVM = NULL;
    }
}

s7_pointer scheme_error_handler(s7_scheme* sc, s7_pointer args)
{
    tic_core* tic = getSchemeCore(sc);
    if(tic->data)
    {
        tic->data->error(tic->data->data, s7_string(s7_car(args)));
    }
    return s7_nil(sc);
}

static const char* ticFnName = "TIC";

static const char* defstructStr = "  \n\
(define-macro (defstruct name . args) \n\
  (define constructor-name (string->symbol (string-append \"make-\" (symbol->string name)))) \n\
  (define (getter-name argname) (string->symbol (string-append (symbol->string name) \"-\" (symbol->string argname)))) \n\
  (define (setter-name argname) (string->symbol (string-append (symbol->string name) \"-set-\" (symbol->string argname) \"!\"))) \n\
  `(begin (define (,constructor-name . ctr-args) \n\
            (define (list-ref-default l pos def) (if (< pos (length l)) (list-ref l pos) def)) \n\
            (vector ,@(let loop ((i (- (length args) 1)) (inits '())) \n\
                        (if (>= i 0) \n\
                            (loop (- i 1) (cons `(list-ref-default ctr-args ,i ,(let ((a (list-ref args i))) \n\
                                                                                  (if (list? a) (list-ref a 1) #f))) \n\
                                                inits)) \n\
                            inits)))) \n\
          ,@(let loop ((i 0) (remaining-args args) (functions '())) \n\
              (if (not (null? remaining-args)) \n\
                  (let ((argname (if (list? (car remaining-args)) (caar remaining-args) (car remaining-args)))) \n\
                    (loop (+ i 1) \n\
                          (cdr remaining-args) \n\
                          (cons `(begin (define (,(getter-name argname) obj) (vector-ref obj ,i)) \n\
                                        (define (,(setter-name argname) obj val) (vector-set! obj ,i val))) \n\
                                functions))) \n\
                  (reverse functions))))) \n\
";

static bool initScheme(tic_mem* tic, const char* code)
{
    tic_core* core = (tic_core*)tic;
    closeScheme(tic);

    s7_scheme* sc = core->currentVM = s7_init();
    initAPI(core);

    s7_define_function(sc, "__TIC_ErrorHandler", scheme_error_handler, 1, 0, 0, NULL);
    s7_eval_c_string(sc, "(set! (hook-functions *error-hook*)                    \n\
                            (list (lambda (hook)                                 \n\
                                    (__TIC_ErrorHandler                          \n\
                                      (format #f \"~s: ~a\n--STACKTRACE--\n~a\" ((owlet) 'error-type) (apply format #f (hook 'data)) (stacktrace)))   \n\
                                    (set! (hook 'result) #f))))");
    s7_eval_c_string(sc, defstructStr);

    s7_define_variable(sc, TicCore, s7_make_c_pointer(sc, core));
    s7_load_c_string(sc, code, strlen(code));

    const bool isTicDefined = s7_is_defined(sc, ticFnName);
    if(!isTicDefined)
    {
        if(core->data)
        {
            core->data->error(core->data->data, "TIC function is not defined");
        }
    }

    return true;
}

static void callSchemeTick(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;
    s7_scheme* sc = core->currentVM;

    const bool isTicDefined = s7_is_defined(sc, ticFnName);
    if(isTicDefined)
    {
        s7_call(sc, s7_name_to_value(sc, ticFnName), s7_nil(sc));
    }
}

static void callSchemeBoot(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;
    s7_scheme* sc = core->currentVM;

#if defined(BUILD_RENDER_CACHE)
    core->state.has_scn = s7_is_defined(sc, "SCN") || s7_is_defined(sc, "scanline");
    core->state.has_bdr = s7_is_defined(sc, "BDR");
#endif

    static const char* bootFnName = "BOOT";
    const bool isBootDefined = s7_is_defined(sc, bootFnName);
    if(isBootDefined)
    {
        s7_call(sc, s7_name_to_value(sc, "BOOT"), s7_nil(sc));
    }
}

static void callSchemeScanline(tic_mem* tic, s32 row, void* data)
{
    (void)data;
    tic_core* core = (tic_core*)tic;
    s7_scheme* sc = core->currentVM;

    static const char* scnFnName = "SCN";
    const bool isScnDefined = s7_is_defined(sc, scnFnName);
    if(isScnDefined)
    {
        s7_call(sc, s7_name_to_value(sc, scnFnName), s7_cons(sc, s7_make_integer(sc, row), s7_nil(sc)));
    }
}

static void callSchemeBorder(tic_mem* tic, s32 row, void* data)
{
    (void)data;
    tic_core* core = (tic_core*)tic;
    s7_scheme* sc = core->currentVM;

    static const char* bdrFnName = "BDR";
    bool isBdrDefined = s7_is_defined(sc, bdrFnName);
    if(isBdrDefined)
    {
        s7_call(sc, s7_name_to_value(sc, bdrFnName), s7_cons(sc, s7_make_integer(sc, row), s7_nil(sc)));
    }
}

static void callSchemeMenu(tic_mem* tic, s32 index, void* data)
{
    (void)data;
    tic_core* core = (tic_core*)tic;
    s7_scheme* sc = core->currentVM;

    static const char* menuFnName = "MENU";
    bool isMenuDefined = s7_is_defined(sc, menuFnName);
    if(isMenuDefined)
    {
        s7_call(sc, s7_name_to_value(sc, menuFnName), s7_cons(sc, s7_make_integer(sc, index), s7_nil(sc)));
    }
}

static const char* const SchemeKeywords[] =
    {
        "define", "lambda", "begin", "set!", "=", "<", "<=", ">", ">=", "+", "*",
        "/", "'", "`", "`@", "define-macro", "let", "let*", "letrec", "defstruct",
        "if", "cond", "floor", "ceiling", "sin", "cos", "log", "sqrt", "abs",
        "logand", "logior", "logxor", "lognot", "logbit?", "sinh", "cosh", "tanh",
        "asinh", "acosh", "atanh", "nan?", "infinite?", "nan",
        "exp", "expt", "tan", "acos", "asin", "atan", "truncate", "round",
        "exact->inexact", "inexact->exact", "exact?", "inexact?",
        "modulo", "quotient", "remainder", "gcd", "lcm", "and", "or",
        "eq?", "eqv?", "equal?", "equivalent?", "boolean?", "pair?",
        "cons", "car", "cdr", "set-car!", "set-cdr!", "cadr", "cddr",
        "cdar", "caar", "caadr", "caddr", "cadar", "caaar", "cdadr",
        "cdddr", "caddar", "cadaar", "cdaadr", "cdaddr", "cdadar",
        "cdaaar", "cddadr", "cddddr", "cdddar", "cddaar", "list?",
        "proper-list?", "length", "make-list", "list", "reverse",
        "map", "for-each", "list->vector", "list->string", "list-ref", "null?",
        "not", "number->string", "odd?", "even?", "zero?",
        "append", "list-ref", "assoc", "assq", "member", "memq", "memv",
        "tree-memq", "string?", "string-length", "character?",
        "number?", "integer?", "real?", "rational?", "rationalize",
        "numerator", "denominator", "random", "random-state",
        "random-state->list", "random-state?", "complex?",
        "real-part", "imag-part", "number->string", "vector?",
        "vector-length", "float-vector?", "int-vector?",
        "byte-vector?", "vector-ref", "vector-set!", "make-vector",
        "vector-fill!", "vector->list", "make-hash-table",
        "hash-table-ref", "hash-table-set!", "hash-code",
        "hook-functions", "open-input-string", "open-output-string",
        "get-output-string", "read-char", "peek-char", "read",
        "newline", "write-char", "write", "display", "format",
        "syntax?", "symbol?", "symbol->string", "string->symbol",
        "gensym", "keyword?", "string->keyword", "keyword->string",
        "rootlet", "curlet", "outlet", "sublet", "inlet", "let->list",
        "let?", "let-ref", "openlet", "openlet?"};

static inline bool scheme_isalnum(char c)
{
    return isalnum((u8)c) || c == '_' || c == '-' || c == ':' || c == '#' || c == '!' || c == '+' || c == '=' || c == '&' || c == '^' || c == '%' || c == '$' || c == '@';
}

static const tic_outline_item* getSchemeOutline(const char* code, s32* size)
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
        static const char FuncString[] = "(define (";

        ptr = strstr(ptr, FuncString);

        if(ptr)
        {
            ptr += sizeof FuncString - 1;

            const char* start = ptr;
            const char* end = start;

            while(*ptr)
            {
                char c = *ptr;

                if(scheme_isalnum((u8)c))
                    ;
                else
                {
                    end = ptr;
                    break;
                }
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

void evalScheme(tic_mem* tic, const char* code)
{
    tic_core* core = (tic_core*)tic;
    s7_scheme* sc = core->currentVM;

    // make sure that the Scheme interpreter is initialized.
    if(sc == NULL)
    {
        if(!initScheme(tic, ""))
            return;
        sc = core->currentVM;
    }

    s7_eval_c_string(sc, code);
}

static const char* SchemeAPIKeywords[] = {
#define TIC_CALLBACK_DEF(name, ...) #name,
    TIC_CALLBACK_LIST(TIC_CALLBACK_DEF)
#undef TIC_CALLBACK_DEF

#define API_KEYWORD_DEF(name, ...) "t80::" #name,
        TIC_API_LIST(API_KEYWORD_DEF)
#undef API_KEYWORD_DEF
};

static const u8 DemoRom[] =
    {
#include "../build/assets/schemedemo.tic.dat"
};

static const u8 MarkRom[] =
    {
#include "../build/assets/schememark.tic.dat"
};

TIC_EXPORT const tic_script EXPORT_SCRIPT(Scheme) =
    {
        .id = 19,
        .name = "scheme",
        .fileExtension = ".scm",
        .projectComment = ";;",
        {
            .init = initScheme,
            .close = closeScheme,
            .tick = callSchemeTick,
            .boot = callSchemeBoot,

            .callback =
                {
                    .scanline = callSchemeScanline,
                    .border = callSchemeBorder,
                    .menu = callSchemeMenu,
                },
        },

        .getOutline = getSchemeOutline,
        .eval = evalScheme,

        .blockCommentStart = NULL,
        .blockCommentEnd = NULL,
        .blockCommentStart2 = NULL,
        .blockCommentEnd2 = NULL,
        .singleComment = ";;",
        .blockStringStart = "\"",
        .blockStringEnd = "\"",
        .stdStringStartEnd = "\"",
        .blockEnd = NULL,
        .lang_isalnum = scheme_isalnum,
        .api_keywords = SchemeAPIKeywords,
        .api_keywordsCount = COUNT_OF(SchemeAPIKeywords),
        .useStructuredEdition = true,

        .keywords = SchemeKeywords,
        .keywordsCount = COUNT_OF(SchemeKeywords),

        .demo = {DemoRom, sizeof DemoRom, NULL},
        .mark = {MarkRom, sizeof MarkRom, "schememark.tic"},
        .unicode = false,
        .byteEscape = "\\x%02X;",
};

#if !defined(TIC_RUNTIME_STATIC)

#include "../../build/runtime_versions.h"
TIC_EXPORT const char* SCRIPT_RUNTIME_VERSION = TIC_RUNTIME_VERSION_SCHEME;

#endif