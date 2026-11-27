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
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <squirrel.h>
#include <sqstdmath.h>
#include <sqstdstring.h>
#include <sqstdblob.h>
#include <ctype.h>

extern bool parse_note(const char* noteStr, s32* note, s32* octave);

static const char TicCore[] = "_TIC80";

// lua reads numbers and numeric strings; squirrel's getters handle neither.
static double getSquirrelDouble(HSQUIRRELVM vm, s32 index)
{
    switch(sq_gettype(vm, index))
    {
        case OT_INTEGER:
        {
            SQInteger i = 0;
            return SQ_SUCCEEDED(sq_getinteger(vm, index, &i)) ? (double)i : 0.0;
        }

        case OT_FLOAT:
        {
            SQFloat f = 0.0;
            return SQ_SUCCEEDED(sq_getfloat(vm, index, &f)) ? (double)f : 0.0;
        }

        case OT_STRING:
        {
            const SQChar* text = NULL;

            if(SQ_SUCCEEDED(sq_getstring(vm, index, &text)))
            {
                char* end = NULL;
                const double number = strtod(text, &end);

                while(isspace((unsigned char)*end))
                    end++;

                if(end != text && *end == '\0' && isfinite(number))
                    return number;
            }

            return 0.0;
        }

        default:
            return 0.0;
    }
}

static s32 getSquirrelNumber(HSQUIRRELVM vm, s32 index)
{
    return (s32)getSquirrelDouble(vm, index);
}

// The packed fill color uses the whole 32-bit range; an s32 intermediate would
// saturate where the value has the top bit set.
static u32 getSquirrelColor(HSQUIRRELVM vm, s32 index)
{
    return (u32)(s64)getSquirrelDouble(vm, index);
}

static float getSquirrelFloat(HSQUIRRELVM vm, s32 index)
{
    return (float)getSquirrelDouble(vm, index);
}

static void registerSquirrelFunction(tic_core* core, SQFUNCTION func, const char* name)
{
    sq_pushroottable(core->currentVM);
    sq_pushstring(core->currentVM, name, -1);
    sq_newclosure(core->currentVM, func, 0);
    sq_newslot(core->currentVM, -3, SQTrue);
    sq_poptop(core->currentVM); // remove root table.
}

static tic_core* getSquirrelCore(HSQUIRRELVM vm)
{
#if USE_FOREIGN_POINTER
    return (tic_core*)sq_getforeignpointer(vm);
#else
    sq_pushregistrytable(vm);
    sq_pushstring(vm, TicCore, -1);
    if(SQ_FAILED(sq_get(vm, -2)))
    {
        fprintf(stderr, "FATAL ERROR: TicCore not found!\n");
        abort();
    }
    SQUserPointer ptr;
    if(SQ_FAILED(sq_getuserpointer(vm, -1, &ptr)))
    {
        fprintf(stderr, "FATAL ERROR: Cannot get user pointer for TicCore!\n");
        abort();
    }
    tic_core* core = (tic_core*)ptr;
    sq_pop(vm, 2); // user pointer and registry table.
    return core;
#endif
}

void squirrel_compilerError(HSQUIRRELVM vm, const SQChar* desc, const SQChar* source,
                            SQInteger line, SQInteger column)
{
    tic_core* core = getSquirrelCore(vm);
    char buffer[1024];
    snprintf(buffer, 1023, "%.40s line %.6d column %.6d: %s\n", source, (int)line, (int)column, desc);

    if(core->data)
        core->data->error(core->data->data, buffer);
}

static SQInteger squirrel_errorHandler(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);

    SQStackInfos si;
    SQInteger level = 0;
    char message[4096] = "squirrel stack trace:";
    while(SQ_SUCCEEDED(sq_stackinfos(vm, level, &si)))
    {
        char buffer[256];
        snprintf(buffer, sizeof(buffer) - 1, "\n % .5d %.40s", (int)si.line, si.funcname);
        strncat(message, buffer, sizeof(message) - strlen(message) - 1);
        ++level;
    }

    if(core->data)
        core->data->error(core->data->data, message);

    return 0;
}

static SQInteger squirrel_peek(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;
    SQInteger top = sq_gettop(vm);

    // check number of args
    if(top < 2)
        return sq_throwerror(vm, "invalid parameters, peek(address)");

    s32 address = getSquirrelNumber(vm, 2);
    s32 bits = BITS_IN_BYTE;

    if(top == 3)
        bits = getSquirrelNumber(vm, 3);

    sq_pushinteger(vm, core->api.peek(tic, address, bits));
    return 1;
}

static SQInteger squirrel_poke(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;
    SQInteger top = sq_gettop(vm);

    if(top < 3)
        return sq_throwerror(vm, "invalid parameters, poke(address,value)");

    s32 address = getSquirrelNumber(vm, 2);
    u8 value = (u8)(getSquirrelNumber(vm, 3));
    s32 bits = BITS_IN_BYTE;

    if(top == 4)
        bits = getSquirrelNumber(vm, 4);

    core->api.poke(tic, address, value, bits);

    return 0;
}

static SQInteger squirrel_peek1(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    // check number of args
    if(sq_gettop(vm) != 2)
        return sq_throwerror(vm, "invalid parameters, peek1(address)");
    s32 address = getSquirrelNumber(vm, 2);

    sq_pushinteger(vm, core->api.peek1(tic, address));
    return 1;
}

static SQInteger squirrel_poke1(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    if(sq_gettop(vm) != 3)
        return sq_throwerror(vm, "invalid parameters, poke1(address,value)");

    s32 address = getSquirrelNumber(vm, 2);
    u8 value = (u8)(getSquirrelNumber(vm, 3));

    core->api.poke1(tic, address, value);

    return 0;
}

static SQInteger squirrel_peek2(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    // check number of args
    if(sq_gettop(vm) != 2)
        return sq_throwerror(vm, "invalid parameters, peek2(address)");
    s32 address = getSquirrelNumber(vm, 2);

    sq_pushinteger(vm, core->api.peek2(tic, address));
    return 1;
}

static SQInteger squirrel_poke2(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    if(sq_gettop(vm) != 3)
        return sq_throwerror(vm, "invalid parameters, poke2(address,value)");

    s32 address = getSquirrelNumber(vm, 2);
    u8 value = (u8)(getSquirrelNumber(vm, 3));

    core->api.poke2(tic, address, value);

    return 0;
}

static SQInteger squirrel_peek4(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    // check number of args
    if(sq_gettop(vm) != 2)
        return sq_throwerror(vm, "invalid parameters, peek4(address)");
    s32 address = getSquirrelNumber(vm, 2);

    sq_pushinteger(vm, core->api.peek4(tic, address));
    return 1;
}

static SQInteger squirrel_poke4(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    if(sq_gettop(vm) != 3)
        return sq_throwerror(vm, "invalid parameters, poke4(address,value)");

    s32 address = getSquirrelNumber(vm, 2);
    u8 value = (u8)(getSquirrelNumber(vm, 3));

    core->api.poke4(tic, address, value);

    return 0;
}

static SQInteger squirrel_cls(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.cls(tic, top == 2 ? (u8)(getSquirrelNumber(vm, 2)) : 0);

    return 0;
}

static SQInteger squirrel_pix(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top >= 3)
    {
        s32 x = getSquirrelNumber(vm, 2);
        s32 y = getSquirrelNumber(vm, 3);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        if(top >= 4)
        {
            s32 color = getSquirrelNumber(vm, 4);
            core->api.pix(tic, x, y, (u8)(color), false);
        }
        else
        {
            sq_pushinteger(vm, core->api.pix(tic, x, y, 0, true));
            return 1;
        }
    }
    else
        return sq_throwerror(vm, "invalid parameters, pix(x y [color])\n");

    return 0;
}

static SQInteger squirrel_line(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top == 6)
    {
        float x0 = getSquirrelFloat(vm, 2);
        float y0 = getSquirrelFloat(vm, 3);
        float x1 = getSquirrelFloat(vm, 4);
        float y1 = getSquirrelFloat(vm, 5);
        u32 color = getSquirrelColor(vm, 6);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.line(tic, x0, y0, x1, y1, (u32)(color));
    }
    else
        return sq_throwerror(vm, "invalid parameters, line(x0,y0,x1,y1,color)\n");

    return 0;
}

static SQInteger squirrel_rect(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top == 6)
    {
        s32 x = getSquirrelNumber(vm, 2);
        s32 y = getSquirrelNumber(vm, 3);
        s32 w = getSquirrelNumber(vm, 4);
        s32 h = getSquirrelNumber(vm, 5);
        u32 color = getSquirrelColor(vm, 6);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.rect(tic, x, y, w, h, (u32)(color));
    }
    else
        return sq_throwerror(vm, "invalid parameters, rect(x,y,w,h,color)\n");

    return 0;
}

static SQInteger squirrel_rectb(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top == 6)
    {
        s32 x = getSquirrelNumber(vm, 2);
        s32 y = getSquirrelNumber(vm, 3);
        s32 w = getSquirrelNumber(vm, 4);
        s32 h = getSquirrelNumber(vm, 5);
        u32 color = getSquirrelColor(vm, 6);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.rectb(tic, x, y, w, h, (u32)(color));
    }
    else
        return sq_throwerror(vm, "invalid parameters, rectb(x,y,w,h,color)\n");

    return 0;
}

static SQInteger squirrel_rrect(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top >= 6 && top <= 8)
    {
        s32 x = getSquirrelNumber(vm, 2);
        s32 y = getSquirrelNumber(vm, 3);
        s32 w = getSquirrelNumber(vm, 4);
        s32 h = getSquirrelNumber(vm, 5);
        u32 color = getSquirrelColor(vm, 6);
        s32 radius = top >= 7 ? getSquirrelNumber(vm, 7) : -1;
        float exponent = top >= 8 ? getSquirrelFloat(vm, 8) : 2;

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.rrect(tic, x, y, w, h, (u32)color, radius, exponent);
    }
    else
        return sq_throwerror(vm, "invalid parameters, rrect(x,y,w,h,color,radius=-1,exponent=2)\n");

    return 0;
}

static SQInteger squirrel_rrectb(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top >= 6 && top <= 8)
    {
        s32 x = getSquirrelNumber(vm, 2);
        s32 y = getSquirrelNumber(vm, 3);
        s32 w = getSquirrelNumber(vm, 4);
        s32 h = getSquirrelNumber(vm, 5);
        u32 color = getSquirrelColor(vm, 6);
        s32 radius = top >= 7 ? getSquirrelNumber(vm, 7) : -1;
        float exponent = top >= 8 ? getSquirrelFloat(vm, 8) : 2;

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.rrectb(tic, x, y, w, h, (u32)color, radius, exponent);
    }
    else
        return sq_throwerror(vm, "invalid parameters, rrectb(x,y,w,h,color,radius=-1,exponent=2)\n");

    return 0;
}

static SQInteger squirrel_circ(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top == 5)
    {
        s32 x = getSquirrelNumber(vm, 2);
        s32 y = getSquirrelNumber(vm, 3);
        s32 radius = getSquirrelNumber(vm, 4);
        u32 color = getSquirrelColor(vm, 5);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.circ(tic, x, y, radius, (u32)(color));
    }
    else
        return sq_throwerror(vm, "invalid parameters, circ(x,y,radius,color)\n");

    return 0;
}

static SQInteger squirrel_circb(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top == 5)
    {
        s32 x = getSquirrelNumber(vm, 2);
        s32 y = getSquirrelNumber(vm, 3);
        s32 radius = getSquirrelNumber(vm, 4);
        u32 color = getSquirrelColor(vm, 5);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.circb(tic, x, y, radius, (u32)(color));
    }
    else
        return sq_throwerror(vm, "invalid parameters, circb(x,y,radius,color)\n");

    return 0;
}

static SQInteger squirrel_elli(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top == 6)
    {
        s32 x = getSquirrelNumber(vm, 2);
        s32 y = getSquirrelNumber(vm, 3);
        s32 a = getSquirrelNumber(vm, 4);
        s32 b = getSquirrelNumber(vm, 5);
        u32 color = getSquirrelColor(vm, 6);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.elli(tic, x, y, a, b, (u32)(color));
    }
    else
        return sq_throwerror(vm, "invalid parameters, elli(x,y,a,b,color)\n");

    return 0;
}

static SQInteger squirrel_ellib(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top == 6)
    {
        s32 x = getSquirrelNumber(vm, 2);
        s32 y = getSquirrelNumber(vm, 3);
        s32 a = getSquirrelNumber(vm, 4);
        s32 b = getSquirrelNumber(vm, 5);
        u32 color = getSquirrelColor(vm, 6);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.ellib(tic, x, y, a, b, (u32)(color));
    }
    else
        return sq_throwerror(vm, "invalid parameters, ellib(x,y,a,b,color)\n");

    return 0;
}

static SQInteger squirrel_paint(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top >= 4 && top <= 5)
    {
        s32 x = getSquirrelNumber(vm, 2);
        s32 y = getSquirrelNumber(vm, 3);
        u32 color = getSquirrelColor(vm, 4);
        s32 bordercolor = top >= 5 ? getSquirrelNumber(vm, 5) : -1;

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.paint(tic, x, y, color, (u8)(bordercolor));
    }
    else
        return sq_throwerror(vm, "invalid parameters, paint(x,y,color,[bordercolor=-1])\n");

    return 0;
}

static SQInteger squirrel_tri(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top == 8)
    {
        float pt[6];

        for(s32 i = 0; i < COUNT_OF(pt); i++)
            pt[i] = getSquirrelFloat(vm, i + 2);

        u32 color = getSquirrelColor(vm, 8);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.tri(tic, pt[0], pt[1], pt[2], pt[3], pt[4], pt[5], (u32)(color));
    }
    else
        return sq_throwerror(vm, "invalid parameters, tri(x1,y1,x2,y2,x3,y3,color)\n");

    return 0;
}

static SQInteger squirrel_trib(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top == 8)
    {
        float pt[6];

        for(s32 i = 0; i < COUNT_OF(pt); i++)
            pt[i] = getSquirrelFloat(vm, i + 2);

        u32 color = getSquirrelColor(vm, 8);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.trib(tic, pt[0], pt[1], pt[2], pt[3], pt[4], pt[5], (u32)(color));
    }
    else
        return sq_throwerror(vm, "invalid parameters, trib(x1,y1,x2,y2,x3,y3,color)\n");

    return 0;
}

static SQInteger squirrel_ttri(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top >= 13)
    {
        float pt[12];

        for(s32 i = 0; i < COUNT_OF(pt); i++)
            pt[i] = getSquirrelFloat(vm, i + 2);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;
        static u8 colors[TIC_PALETTE_SIZE];
        s32 count = 0;
        tic_texture_src src = tic_tiles_texture;

        //  check for texture source
        if(top >= 14)
        {
            src = getSquirrelNumber(vm, 14);
        }
        //  check for chroma
        if(top >= 15)
        {
            if(OT_ARRAY == sq_gettype(vm, 15))
            {
                s32 arr_len = (s32)sq_getsize(vm, 15);
                for(s32 i = 0; i < TIC_PALETTE_SIZE && i < arr_len; i++)
                {
                    sq_pushinteger(vm, (SQInteger)i);
                    sq_rawget(vm, 15);
                    if(sq_gettype(vm, -1) & (OT_FLOAT | OT_INTEGER))
                    {
                        colors[i] = (u8)(getSquirrelNumber(vm, -1));
                        count++;
                        sq_poptop(vm);
                    }
                    else
                    {
                        sq_poptop(vm);
                        break;
                    }
                }
            }
            else
            {
                colors[0] = (u8)(getSquirrelNumber(vm, 15));
                count = 1;
            }
        }

        float z[3] = {0, 0, 0};
        bool depth = false;

        if(top == 18)
        {
            for(s32 i = 0; i < COUNT_OF(z); i++)
                z[i] = getSquirrelFloat(vm, i + 16);

            depth = true;
        }

        core->api.ttri(tic, pt[0], pt[1],        //  xy 1
                       pt[2], pt[3],             //  xy 2
                       pt[4], pt[5],             //  xy 3
                       pt[6], pt[7],             //  uv 1
                       pt[8], pt[9],             //  uv 2
                       pt[10], pt[11],           //  uv 3
                       src,                      // texture source
                       colors, count,            // chroma
                       z[0], z[1], z[2], depth); // depth
    }
    else
        return sq_throwerror(vm, "invalid parameters, ttri(x1,y1,x2,y2,x3,y3,u1,v1,u2,v2,u3,v3,[texsrc=0],[chroma=off],[z1=0],[z2=0],[z3=0])\n");
    return 0;
}

static SQInteger squirrel_clip(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);
    tic_core* core = getSquirrelCore(vm);

    if(top == 1)
    {
        core->api.clip((tic_mem*)core, 0, 0, TIC80_WIDTH, TIC80_HEIGHT);
    }
    else if(top == 5)
    {
        s32 x = getSquirrelNumber(vm, 2);
        s32 y = getSquirrelNumber(vm, 3);
        s32 w = getSquirrelNumber(vm, 4);
        s32 h = getSquirrelNumber(vm, 5);

        core->api.clip((tic_mem*)core, x, y, w, h);
    }
    else
        return sq_throwerror(vm, "invalid parameters, use clip(x,y,w,h) or clip()\n");

    return 0;
}

static SQInteger squirrel_btnp(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top == 1)
    {
        sq_pushinteger(vm, core->api.btnp(tic, -1, -1, -1));
    }
    else if(top == 2)
    {
        s32 index = getSquirrelNumber(vm, 2) & 0x1f;

        sq_pushbool(vm, (core->api.btnp(tic, index, -1, -1) ? SQTrue : SQFalse));
    }
    else if(top == 4)
    {
        s32 index = getSquirrelNumber(vm, 2) & 0x1f;
        u32 hold = getSquirrelNumber(vm, 3);
        u32 period = getSquirrelNumber(vm, 4);

        sq_pushbool(vm, (core->api.btnp(tic, index, hold, period) ? SQTrue : SQFalse));
    }
    else
    {
        return sq_throwerror(vm, "invalid params, btnp [ id [ hold period ] ]\n");
    }

    return 1;
}

static SQInteger squirrel_btnr(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top == 1)
    {
        sq_pushinteger(vm, core->api.btnr(tic, -1));
    }
    else if(top == 2)
    {
        bool released = core->api.btnr(tic, getSquirrelNumber(vm, 2) & 0x1f);
        sq_pushbool(vm, released ? SQTrue : SQFalse);
    }
    else
    {
        return sq_throwerror(vm, "invalid params, btnr [ id ]\n");
    }

    return 1;
}

static SQInteger squirrel_btn(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top == 1)
    {
        sq_pushinteger(vm, core->api.btn(tic, -1));
    }
    else if(top == 2)
    {
        bool pressed = core->api.btn(tic, getSquirrelNumber(vm, 2) & 0x1f);
        sq_pushbool(vm, pressed ? SQTrue : SQFalse);
    }
    else
    {
        return sq_throwerror(vm, "invalid params, btn [ id ]\n");
    }

    return 1;
}

static SQInteger squirrel_spr(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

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

    if(top >= 2)
    {
        index = getSquirrelNumber(vm, 2);

        if(top >= 4)
        {
            x = getSquirrelNumber(vm, 3);
            y = getSquirrelNumber(vm, 4);

            if(top >= 5)
            {
                if(OT_ARRAY == sq_gettype(vm, 5))
                {
                    s32 arr_len = (s32)sq_getsize(vm, 5);
                    for(s32 i = 0; i < TIC_PALETTE_SIZE && i < arr_len; i++)
                    {
                        sq_pushinteger(vm, (SQInteger)i);
                        sq_rawget(vm, 5);
                        if(sq_gettype(vm, -1) & SQOBJECT_NUMERIC)
                        {
                            colors[i] = (u8)(getSquirrelNumber(vm, -1));
                            count++;
                            sq_poptop(vm);
                        }
                        else
                        {
                            sq_poptop(vm);
                            break;
                        }
                    }
                }
                else
                {
                    colors[0] = (u8)(getSquirrelNumber(vm, 5));
                    count = 1;
                }

                if(top >= 6)
                {
                    scale = getSquirrelNumber(vm, 6);

                    if(top >= 7)
                    {
                        flip = getSquirrelNumber(vm, 7);

                        if(top >= 8)
                        {
                            rotate = getSquirrelNumber(vm, 8);

                            if(top >= 10)
                            {
                                w = getSquirrelNumber(vm, 9);
                                h = getSquirrelNumber(vm, 10);
                            }
                        }
                    }
                }
            }
        }
    }

    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    core->api.spr(tic, index, x, y, w, h, colors, (u8)(count), scale, flip, rotate);

    return 0;
}

static SQInteger squirrel_mget(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top == 3)
    {
        s32 x = getSquirrelNumber(vm, 2);
        s32 y = getSquirrelNumber(vm, 3);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        u8 value = core->api.mget(tic, x, y);
        sq_pushinteger(vm, value);
        return 1;
    }
    else
        return sq_throwerror(vm, "invalid params, mget(x,y)\n");
}

static SQInteger squirrel_mset(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top == 4)
    {
        s32 x = getSquirrelNumber(vm, 2);
        s32 y = getSquirrelNumber(vm, 3);
        u8 val = (u8)(getSquirrelNumber(vm, 4));

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.mset(tic, x, y, val);
    }
    else
        return sq_throwerror(vm, "invalid params, mset(x,y,value)\n");

    return 0;
}

typedef struct
{
    HSQUIRRELVM vm;
    HSQOBJECT reg;
} RemapData;

static void remapCallback(void* data, s32 x, s32 y, RemapResult* result)
{
    RemapData* remap = (RemapData*)data;
    HSQUIRRELVM vm = remap->vm;

    SQInteger top = sq_gettop(vm);

    sq_pushobject(vm, remap->reg);
    sq_pushroottable(vm);
    sq_pushinteger(vm, result->index);
    sq_pushinteger(vm, x);
    sq_pushinteger(vm, y);

    if(SQ_SUCCEEDED(sq_call(vm, 4, SQTrue, SQTrue)))
    {
        sq_pushinteger(vm, 0);
        if(SQ_SUCCEEDED(sq_get(vm, -2)))
        {
            result->index = (u8)(getSquirrelNumber(vm, -1));
            sq_poptop(vm);
            sq_pushinteger(vm, 1);
            if(SQ_SUCCEEDED(sq_get(vm, -2)))
            {
                result->flip = getSquirrelNumber(vm, -1);
                sq_poptop(vm);
                sq_pushinteger(vm, 2);
                if(SQ_SUCCEEDED(sq_get(vm, -2)))
                {
                    result->rotate = getSquirrelNumber(vm, -1);
                    sq_poptop(vm);
                }
            }
        }
    }

    sq_settop(vm, top);
}

static SQInteger squirrel_map(HSQUIRRELVM vm)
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

    SQInteger top = sq_gettop(vm);

    if(top >= 3)
    {
        x = getSquirrelNumber(vm, 2);
        y = getSquirrelNumber(vm, 3);

        if(top >= 5)
        {
            w = getSquirrelNumber(vm, 4);
            h = getSquirrelNumber(vm, 5);

            if(top >= 7)
            {
                sx = getSquirrelNumber(vm, 6);
                sy = getSquirrelNumber(vm, 7);

                if(top >= 8)
                {
                    if(OT_ARRAY == sq_gettype(vm, 8))
                    {
                        s32 arr_len = (s32)sq_getsize(vm, 8);
                        for(s32 i = 0; i < TIC_PALETTE_SIZE && i < arr_len; i++)
                        {
                            sq_pushinteger(vm, (SQInteger)i);
                            sq_rawget(vm, 8);
                            if(sq_gettype(vm, -1) & SQOBJECT_NUMERIC)
                            {
                                colors[i] = (u8)(getSquirrelNumber(vm, -1));
                                count++;
                                sq_poptop(vm);
                            }
                            else
                            {
                                sq_poptop(vm);
                                break;
                            }
                        }
                    }
                    else
                    {
                        colors[0] = (u8)(getSquirrelNumber(vm, 8));
                        count = 1;
                    }

                    if(top >= 9)
                    {
                        scale = getSquirrelNumber(vm, 9);

                        if(top >= 10)
                        {
                            SQObjectType type = sq_gettype(vm, 10);
                            // do a direct type check rather than bitwise, since it will
                            // incorrectly match any reference-counted type
                            if(type == OT_CLOSURE || type == OT_NATIVECLOSURE || type == OT_INSTANCE)
                            {
                                RemapData data = {.vm = vm};
                                sq_resetobject(&data.reg);
                                sq_getstackobj(vm, 10, &data.reg);
                                sq_addref(vm, &data.reg);

                                tic_core* core = getSquirrelCore(vm);
                                tic_mem* tic = (tic_mem*)core;

                                core->api.map(tic, x, y, w, h, sx, sy, colors, (u8)(count), scale, remapCallback, &data);

                                sq_release(vm, &data.reg);

                                return 0;
                            }
                        }
                    }
                }
            }
        }
    }

    tic_core* core = getSquirrelCore(vm);

    core->api.map((tic_mem*)getSquirrelCore(vm), x, y, w, h, sx, sy, colors, (u8)(count), scale, NULL, NULL);

    return 0;
}

static SQInteger squirrel_music(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    if(top == 1)
        core->api.music(tic, -1, 0, 0, false, false, -1, -1);
    else if(top >= 2)
    {
        core->api.music(tic, -1, 0, 0, false, false, -1, -1);

        s32 track = getSquirrelNumber(vm, 2);

        if(track > MUSIC_TRACKS - 1)
            return sq_throwerror(vm, "invalid music track index\n");

        s32 frame = -1;
        s32 row = -1;
        bool loop = true;
        bool sustain = false;
        s32 tempo = -1;
        s32 speed = -1;

        if(top >= 3)
        {
            frame = getSquirrelNumber(vm, 3);

            if(top >= 4)
            {
                row = getSquirrelNumber(vm, 4);

                if(top >= 5)
                {
                    SQBool b = SQFalse;
                    sq_getbool(vm, 5, &b);
                    loop = (b != SQFalse);
                    if(top >= 6)
                    {
                        SQBool sustainFlag = SQFalse;
                        sq_getbool(vm, 6, &sustainFlag);
                        sustain = (sustainFlag != SQFalse);

                        if(top >= 7)
                        {
                            tempo = getSquirrelNumber(vm, 7);

                            if(top >= 8)
                            {
                                speed = getSquirrelNumber(vm, 8);
                            }
                        }
                    }
                }
            }
        }

        core->api.music(tic, track, frame, row, loop, sustain, tempo, speed);
    }
    else
        return sq_throwerror(vm, "invalid params, use music(track)\n");

    return 0;
}

static SQInteger squirrel_sfx(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        s32 note = -1;
        s32 octave = -1;
        s32 duration = -1;
        s32 channel = 0;
        s32 volumes[TIC80_SAMPLE_CHANNELS] = {MAX_VOLUME, MAX_VOLUME};
        s32 speed = SFX_DEF_SPEED;

        s32 index = getSquirrelNumber(vm, 2);

        if(index < SFX_COUNT)
        {
            if(index >= 0)
            {
                tic_sample* effect = tic->ram->sfx.samples.data + index;

                note = effect->note;
                octave = effect->octave;
                speed = effect->speed;
            }

            if(top >= 3)
            {
                if(sq_gettype(vm, 3) & (OT_INTEGER | OT_FLOAT))
                {
                    s32 id = getSquirrelNumber(vm, 3);
                    note = id % NOTES;
                    octave = id / NOTES;
                }
                else if(sq_gettype(vm, 3) == OT_STRING)
                {
                    const SQChar* str;
                    sq_getstring(vm, 3, &str);
                    const char* noteStr = (const char*)str;

                    if(!parse_note(noteStr, &note, &octave))
                    {
                        return sq_throwerror(vm, "invalid note, should be like C#4\n");
                    }
                }

                if(top >= 4)
                {
                    duration = getSquirrelNumber(vm, 4);

                    if(top >= 5)
                    {
                        channel = getSquirrelNumber(vm, 5);

                        if(top >= 6)
                        {
                            if(OT_ARRAY == sq_gettype(vm, 6))
                            {
                                s32 arr_len = (s32)sq_getsize(vm, 6);
                                for(s32 i = 0; i < COUNT_OF(volumes) && i < arr_len; i++)
                                {
                                    sq_pushinteger(vm, (SQInteger)i);
                                    sq_rawget(vm, 6);
                                    if(sq_gettype(vm, -1) & (OT_FLOAT | OT_INTEGER))
                                        volumes[i] = getSquirrelNumber(vm, -1);
                                    sq_poptop(vm);
                                }
                            }
                            else
                                volumes[0] = volumes[1] = getSquirrelNumber(vm, 6);

                            if(top >= 7)
                            {
                                speed = getSquirrelNumber(vm, 7);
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
                return sq_throwerror(vm, "unknown channel\n");
        }
        else
            return sq_throwerror(vm, "unknown sfx index\n");
    }
    else
        return sq_throwerror(vm, "invalid sfx params\n");

    return 0;
}

static SQInteger squirrel_vbank(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    s32 prev = core->state.vbank.id;

    if(sq_gettop(vm) == 2)
        core->api.vbank(tic, getSquirrelNumber(vm, 2));

    sq_pushinteger(vm, prev);
    return 1;
}

static SQInteger squirrel_sync(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    bool toCart = false;
    u32 mask = 0;
    s32 bank = 0;

    if(sq_gettop(vm) >= 2)
    {
        mask = getSquirrelNumber(vm, 2);

        if(sq_gettop(vm) >= 3)
        {
            bank = getSquirrelNumber(vm, 3);

            if(sq_gettop(vm) >= 4)
            {
                SQBool b = SQFalse;
                sq_getbool(vm, 4, &b);
                toCart = (b != SQFalse);
            }
        }
    }

    if(bank >= 0 && bank < TIC_BANKS)
        core->api.sync(tic, mask, bank, toCart);
    else
        return sq_throwerror(vm, "sync() error, invalid bank");

    return 0;
}

static SQInteger squirrel_reset(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);

    core->state.initialized = false;

    return 0;
}

static SQInteger squirrel_key(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = &core->memory;

    SQInteger top = sq_gettop(vm);

    if(top == 1)
    {
        sq_pushbool(vm, core->api.key(tic, tic_key_unknown) ? SQTrue : SQFalse);
    }
    else if(top == 2)
    {
        tic_key key = (tic_key)(getSquirrelNumber(vm, 2));

        if(key < tic_keys_count)
            sq_pushbool(vm, core->api.key(tic, key) ? SQTrue : SQFalse);
        else
        {
            return sq_throwerror(vm, "unknown keyboard code\n");
        }
    }
    else
    {
        return sq_throwerror(vm, "invalid params, key [code]\n");
    }

    return 1;
}

static SQInteger squirrel_keyp(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = &core->memory;

    SQInteger top = sq_gettop(vm);

    if(top == 1)
    {
        sq_pushbool(vm, core->api.keyp(tic, tic_key_unknown, -1, -1) ? SQTrue : SQFalse);
    }
    else
    {
        tic_key key = (tic_key)(getSquirrelNumber(vm, 2));

        if(key >= tic_keys_count)
        {
            return sq_throwerror(vm, "unknown keyboard code\n");
        }
        else
        {
            if(top == 2)
            {
                sq_pushbool(vm, core->api.keyp(tic, key, -1, -1) ? SQTrue : SQFalse);
            }
            else if(top == 4)
            {
                u32 hold = getSquirrelNumber(vm, 3);
                u32 period = getSquirrelNumber(vm, 4);

                sq_pushbool(vm, core->api.keyp(tic, key, hold, period) ? SQTrue : SQFalse);
            }
            else
            {
                return sq_throwerror(vm, "invalid params, keyp [ code [ hold period ] ]\n");
            }
        }
    }

    return 1;
}

static SQInteger squirrel_keyr(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = &core->memory;

    SQInteger top = sq_gettop(vm);

    if(top == 1)
    {
        sq_pushbool(vm, core->api.keyr(tic, tic_key_unknown) ? SQTrue : SQFalse);
    }
    else if(top == 2)
    {
        tic_key key = (tic_key)(getSquirrelNumber(vm, 2));

        if(key < tic_keys_count)
            sq_pushbool(vm, core->api.keyr(tic, key) ? SQTrue : SQFalse);
        else
        {
            return sq_throwerror(vm, "unknown keyboard code\n");
        }
    }
    else
    {
        return sq_throwerror(vm, "invalid params, keyr [code]\n");
    }

    return 1;
}

static SQInteger squirrel_memcpy(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top == 4)
    {
        s32 dest = getSquirrelNumber(vm, 2);
        s32 src = getSquirrelNumber(vm, 3);
        s32 size = getSquirrelNumber(vm, 4);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.memcpy(tic, dest, src, size);
        return 0;
    }

    return sq_throwerror(vm, "invalid params, memcpy(dest,src,size)\n");
}

static SQInteger squirrel_memset(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top == 4)
    {
        s32 dest = getSquirrelNumber(vm, 2);
        u8 value = (u8)(getSquirrelNumber(vm, 3));
        s32 size = getSquirrelNumber(vm, 4);

        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        core->api.memset(tic, dest, value, size);
        return 0;
    }

    return sq_throwerror(vm, "invalid params, memset(dest,val,size)\n");
}

// NB we leave the string on the stack so that the char* pointer remains valid.
static const char* printString(HSQUIRRELVM vm, s32 index)
{
    const SQChar* text = "";
    if(SQ_SUCCEEDED(sq_tostring(vm, index)))
    {
        sq_getstring(vm, -1, &text);
    }

    return (const char*)text;
}

static SQInteger squirrel_font(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;
    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        const char* text = printString(vm, 2);
        s32 x = 0;
        s32 y = 0;
        s32 width = TIC_SPRITESIZE;
        s32 height = TIC_SPRITESIZE;
        u8 chromakey = 0;
        bool fixed = false;
        bool alt = false;
        s32 scale = 1;

        if(top >= 4)
        {
            x = getSquirrelNumber(vm, 3);
            y = getSquirrelNumber(vm, 4);

            if(top >= 5)
            {
                chromakey = (u8)(getSquirrelNumber(vm, 5));

                if(top >= 7)
                {
                    width = getSquirrelNumber(vm, 6);
                    height = getSquirrelNumber(vm, 7);

                    if(top >= 8)
                    {
                        SQBool b = SQFalse;
                        sq_getbool(vm, 8, &b);
                        fixed = (b != SQFalse);

                        if(top >= 9)
                        {
                            scale = getSquirrelNumber(vm, 9);

                            if(top >= 10)
                            {
                                SQBool altFlag = SQFalse;
                                sq_getbool(vm, 10, &altFlag);
                                alt = (altFlag != SQFalse);
                            }
                        }
                    }
                }
            }
        }

        if(scale == 0)
        {
            sq_pushinteger(vm, 0);
            return 1;
        }

        s32 size = core->api.font(tic, text, x, y, &chromakey, 1, width, height, fixed, scale, alt);

        sq_pushinteger(vm, size);
        return 1;
    }

    return 0;
}

static SQInteger squirrel_print(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        tic_core* core = getSquirrelCore(vm);
        tic_mem* tic = (tic_mem*)core;

        s32 x = 0;
        s32 y = 0;
        s32 color = TIC_DEFAULT_COLOR;
        bool fixed = false;
        bool alt = false;
        s32 scale = 1;

        const char* text = printString(vm, 2);

        if(top >= 4)
        {
            x = getSquirrelNumber(vm, 3);
            y = getSquirrelNumber(vm, 4);

            if(top >= 5)
            {
                color = getSquirrelNumber(vm, 5) % TIC_PALETTE_SIZE;

                if(top >= 6)
                {
                    SQBool b = SQFalse;
                    sq_getbool(vm, 6, &b);
                    fixed = (b != SQFalse);

                    if(top >= 7)
                    {
                        scale = getSquirrelNumber(vm, 7);

                        if(top >= 8)
                        {
                            SQBool altFlag = SQFalse;
                            sq_getbool(vm, 8, &altFlag);
                            alt = (altFlag != SQFalse);
                        }
                    }
                }
            }
        }

        if(scale == 0)
        {
            sq_pushinteger(vm, 0);
            return 1;
        }

        s32 size = core->api.print(tic, text ? text : "nil", x, y, (u8)(color), fixed, scale, alt);

        sq_pushinteger(vm, size);

        return 1;
    }

    return 0;
}

static SQInteger squirrel_trace(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    if(top >= 2)
    {
        const char* text = printString(vm, 2);
        u8 color = TIC_DEFAULT_COLOR;

        if(top >= 3)
        {
            color = (u8)(getSquirrelNumber(vm, 3));
        }

        core->api.trace(tic, text, color);
    }

    return 0;
}

static SQInteger squirrel_pmem(HSQUIRRELVM vm)
{
    SQInteger top = sq_gettop(vm);
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    if(top >= 2)
    {
        u32 index = getSquirrelNumber(vm, 2);

        if(index < TIC_PERSISTENT_SIZE)
        {
            u32 val = core->api.pmem(tic, index, 0, false);

            if(top >= 3)
            {
                SQInteger i = 0;
                sq_getinteger(vm, 3, &i);
                core->api.pmem(tic, index, (u32)i, true);
            }

            sq_pushinteger(vm, val);

            return 1;
        }
        return sq_throwerror(vm, "invalid persistent tic index\n");
    }
    else
        return sq_throwerror(vm, "invalid params, pmem(index [val]) -> val\n");
}

static SQInteger squirrel_time(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    sq_pushfloat(vm, (SQFloat)(core->api.time(tic)));

    return 1;
}

static SQInteger squirrel_tstamp(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    sq_pushinteger(vm, core->api.tstamp(tic));

    return 1;
}

static SQInteger squirrel_exit(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;
    core->api.exit(tic);

    return 0;
}

static SQInteger squirrel_mouse(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);

    const tic80_mouse* mouse = &core->memory.ram->input.mouse;

    sq_newarray(vm, 0);

    {
        tic_point pos = core->api.mouse((tic_mem*)core);

        sq_pushinteger(vm, pos.x);
        sq_arrayappend(vm, -2);
        sq_pushinteger(vm, pos.y);
        sq_arrayappend(vm, -2);
    }

    sq_pushbool(vm, mouse->left ? SQTrue : SQFalse);
    sq_arrayappend(vm, -2);
    sq_pushbool(vm, mouse->middle ? SQTrue : SQFalse);
    sq_arrayappend(vm, -2);
    sq_pushbool(vm, mouse->right ? SQTrue : SQFalse);
    sq_arrayappend(vm, -2);
    sq_pushinteger(vm, mouse->scrollx);
    sq_arrayappend(vm, -2);
    sq_pushinteger(vm, mouse->scrolly);
    sq_arrayappend(vm, -2);

    return 1;
}

static SQInteger squirrel_fget(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        u32 index = getSquirrelNumber(vm, 2);

        if(top >= 3)
        {
            u32 flag = getSquirrelNumber(vm, 3);
            sq_pushbool(vm, core->api.fget(tic, index, (u8)(flag)));
            return 1;
        }
    }

    return sq_throwerror(vm, "invalid params, fget(index, flag) -> val\n");
}

static SQInteger squirrel_fset(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        u32 index = getSquirrelNumber(vm, 2);

        if(top >= 3)
        {
            u32 flag = getSquirrelNumber(vm, 3);

            if(top >= 4)
            {
                SQBool value = SQFalse;
                sq_getbool(vm, 4, &value);

                core->api.fset(tic, index, (u8)(flag), value);
                return 0;
            }
        }
    }

    return sq_throwerror(vm, "invalid params, fset(index, flag, value)\n");
}

static SQInteger squirrel_vqt(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        double bin = getSquirrelNumber(vm, 2);

        sq_pushfloat(vm, (SQFloat)(core->api.vqt(tic, (s32)bin)));
        return 1;
    }

    return sq_throwerror(vm, "invalid params, vqt(bin)\n");
}

static SQInteger squirrel_vqts(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        double bin = getSquirrelNumber(vm, 2);

        sq_pushfloat(vm, (SQFloat)(core->api.vqts(tic, (s32)bin)));
        return 1;
    }

    return sq_throwerror(vm, "invalid params, vqts(bin)\n");
}

static SQInteger squirrel_vqtr(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        double bin = getSquirrelNumber(vm, 2);

        sq_pushfloat(vm, (SQFloat)(core->api.vqtr(tic, (s32)bin)));
        return 1;
    }

    return sq_throwerror(vm, "invalid params, vqtr(bin)\n");
}

static SQInteger squirrel_vqtrs(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        double bin = getSquirrelNumber(vm, 2);

        sq_pushfloat(vm, (SQFloat)(core->api.vqtrs(tic, (s32)bin)));
        return 1;
    }

    return sq_throwerror(vm, "invalid params, vqtrs(bin)\n");
}

static SQInteger squirrel_vqtw(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        double bin = getSquirrelNumber(vm, 2);

        sq_pushfloat(vm, (SQFloat)(core->api.vqtw(tic, (s32)bin)));
        return 1;
    }

    return sq_throwerror(vm, "invalid params, vqtw(bin)\n");
}

static SQInteger squirrel_vqtsw(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        double bin = getSquirrelNumber(vm, 2);

        sq_pushfloat(vm, (SQFloat)(core->api.vqtsw(tic, (s32)bin)));
        return 1;
    }

    return sq_throwerror(vm, "invalid params, vqtsw(bin)\n");
}

static SQInteger squirrel_vqtrw(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        double bin = getSquirrelNumber(vm, 2);

        sq_pushfloat(vm, (SQFloat)(core->api.vqtrw(tic, (s32)bin)));
        return 1;
    }

    return sq_throwerror(vm, "invalid params, vqtrw(bin)\n");
}

static SQInteger squirrel_vqtrsw(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        double bin = getSquirrelNumber(vm, 2);

        sq_pushfloat(vm, (SQFloat)(core->api.vqtrsw(tic, (s32)bin)));
        return 1;
    }

    return sq_throwerror(vm, "invalid params, vqtrsw(bin)\n");
}

static SQInteger squirrel_fft(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        double start_freq = getSquirrelNumber(vm, 2);
        double end_freq = -1;

        if(top >= 3)
        {
            end_freq = getSquirrelNumber(vm, 3);
        }

        sq_pushfloat(vm, (SQFloat)(core->api.fft(tic, (s32)(start_freq), (s32)end_freq)));
        return 1;
    }

    return sq_throwerror(vm, "invalid params, fft(start_freq, end_freq)\n");
}

static SQInteger squirrel_fftr(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        double start_freq = getSquirrelNumber(vm, 2);
        double end_freq = -1;

        if(top >= 3)
        {
            end_freq = getSquirrelNumber(vm, 3);
        }

        sq_pushfloat(vm, (SQFloat)(core->api.fftr(tic, (s32)(start_freq), (s32)end_freq)));
        return 1;
    }

    return sq_throwerror(vm, "invalid params, fftr(start_freq, end_freq)\n");
}

static SQInteger squirrel_fftrs(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        double start_freq = getSquirrelNumber(vm, 2);
        double end_freq = -1;

        if(top >= 3)
        {
            end_freq = getSquirrelNumber(vm, 3);
        }

        sq_pushfloat(vm, (SQFloat)(core->api.fftrs(tic, (s32)(start_freq), (s32)end_freq)));
        return 1;
    }

    return sq_throwerror(vm, "invalid params, fftrs(start_freq, end_freq)\n");
}

static SQInteger squirrel_ffts(HSQUIRRELVM vm)
{
    tic_core* core = getSquirrelCore(vm);
    tic_mem* tic = (tic_mem*)core;

    SQInteger top = sq_gettop(vm);

    if(top >= 2)
    {
        double start_freq = getSquirrelNumber(vm, 2);
        double end_freq = -1;

        if(top >= 3)
        {
            end_freq = getSquirrelNumber(vm, 3);
        }

        sq_pushfloat(vm, (SQFloat)(core->api.ffts(tic, (s32)(start_freq), (s32)end_freq)));
        return 1;
    }

    return sq_throwerror(vm, "invalid params, ffts(start_freq, end_freq)\n");
}

static SQInteger squirrel_dofile(HSQUIRRELVM vm)
{
    return sq_throwerror(vm, "unknown method: \"dofile\"\n");
}

static SQInteger squirrel_loadfile(HSQUIRRELVM vm)
{
    return sq_throwerror(vm, "unknown method: \"loadfile\"\n");
}

static void squirrel_open_builtins(HSQUIRRELVM vm)
{
    sq_pushroottable(vm);
    sqstd_register_mathlib(vm);
    sqstd_register_stringlib(vm);
    sqstd_register_bloblib(vm);
    sq_poptop(vm);
}

static void initAPI(tic_core* core)
{
    HSQUIRRELVM vm = core->currentVM;

    sq_setcompilererrorhandler(vm, squirrel_compilerError);

    sq_pushregistrytable(vm);
    sq_pushstring(vm, TicCore, -1);
    sq_pushuserpointer(core->currentVM, core);
    sq_newslot(vm, -3, SQTrue);
    sq_poptop(vm);

#if USE_FOREIGN_POINTER
    sq_setforeignptr(vm, core);
#endif

#define API_FUNC_DEF(name, ...) {squirrel_##name, #name},
    static const struct
    {
        SQFUNCTION func;
        const char* name;
    } ApiItems[] = {TIC_API_LIST(API_FUNC_DEF)};
#undef API_FUNC_DEF

    for(s32 i = 0; i < COUNT_OF(ApiItems); i++)
        registerSquirrelFunction(core, ApiItems[i].func, ApiItems[i].name);

    registerSquirrelFunction(core, squirrel_dofile, "dofile");
    registerSquirrelFunction(core, squirrel_loadfile, "loadfile");

    sq_enabledebuginfo(vm, SQTrue);
}

static void closeSquirrel(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;

    if(core->currentVM)
    {
        sq_close(core->currentVM);
        core->currentVM = NULL;
    }
}

static bool initSquirrel(tic_mem* tic, const char* code)
{
    tic_core* core = (tic_core*)tic;

    closeSquirrel(tic);

    HSQUIRRELVM vm = core->currentVM = sq_open(100);
    squirrel_open_builtins(vm);

    sq_newclosure(vm, squirrel_errorHandler, 0);
    sq_seterrorhandler(vm);

    initAPI(core);

    {
        HSQUIRRELVM current = core->currentVM;

        sq_settop(current, 0);

        // compile error already reported
        if(SQ_FAILED(sq_compilebuffer(current, code, strlen(code), "squirrel", SQTrue)))
            return false;

        sq_pushroottable(current);

        if(SQ_FAILED(sq_call(current, 1, SQFalse, SQTrue)))
        {
            sq_getlasterror(current);
            sq_tostring(current, -1);
            const SQChar* errorString = "unknown error";
            sq_getstring(current, -1, &errorString);

            if(core->data)
                core->data->error(core->data->data, errorString);

            sq_pop(current, 2); // error and error string

            return false;
        }
    }

    return true;
}

static void errorReport(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;

    HSQUIRRELVM vm = core->currentVM;

    sq_getlasterror(vm);
    sq_tostring(vm, -1);
    const SQChar* errorString = "unknown error";
    sq_getstring(vm, -1, &errorString);

    if(core->data)
        core->data->error(core->data->data, errorString);
    sq_pop(vm, 3); // remove string, error and root table.
}

static void callSquirrelTick(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;

    HSQUIRRELVM vm = core->currentVM;

    if(vm)
    {
        sq_collectgarbage(vm);
        sq_pushroottable(vm);
        sq_pushstring(vm, TIC_FN, -1);

        if(SQ_SUCCEEDED(sq_get(vm, -2)))
        {
            sq_pushroottable(vm);
            if(SQ_FAILED(sq_call(vm, 1, SQFalse, SQTrue)))
            {
                errorReport(tic);
                sq_poptop(vm);
                return;
            }

            sq_pop(vm, 2);

#if defined(BUILD_DEPRECATED)
            // call OVR() callback for backward compatibility
            {
                sq_pushroottable(vm);
                sq_pushstring(vm, OVR_FN, -1);

                if(SQ_SUCCEEDED(sq_get(vm, -2)))
                {
                    OVR(core)
                    {
                        sq_pushroottable(vm);

                        if(SQ_FAILED(sq_call(vm, 1, SQFalse, SQTrue)))
                        {
                            errorReport(tic);
                        }
                        else
                            sq_poptop(vm);
                    }
                }
                sq_poptop(vm);
            }
#endif
        }
        else
        {
            sq_pop(vm, 1);
            if(core->data)
                core->data->error(core->data->data, "'function TIC()...' isn't found :(");
        }
    }
}

static void callSquirrelBoot(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;

    HSQUIRRELVM vm = core->currentVM;

    if(vm)
    {
        sq_pushroottable(vm);
        sq_pushstring(vm, BOOT_FN, -1);

        if(SQ_SUCCEEDED(sq_get(vm, -2)))
        {
            sq_pushroottable(vm);
            if(SQ_FAILED(sq_call(vm, 1, SQFalse, SQTrue)))
            {
                errorReport(tic);
                sq_poptop(vm);
                return;
            }

            sq_poptop(vm);
        }

        sq_poptop(vm);

#if defined(BUILD_RENDER_CACHE)
        sq_pushroottable(vm);
        sq_pushstring(vm, SCN_FN, -1);
        bool has_scn = SQ_SUCCEEDED(sq_get(vm, -2));
        if(has_scn) sq_pop(vm, 1);
        if(!has_scn)
        {
            sq_pushstring(vm, "scanline", -1);
            has_scn = SQ_SUCCEEDED(sq_get(vm, -2));
            if(has_scn) sq_pop(vm, 1);
        }

        sq_pushstring(vm, BDR_FN, -1);
        bool has_bdr = SQ_SUCCEEDED(sq_get(vm, -2));
        if(has_bdr) sq_pop(vm, 1);

        sq_pop(vm, 1); // pop root table

        core->state.has_scn = has_scn;
        core->state.has_bdr = has_bdr;
#endif
    }
}

static void callSquirrelIntCallback(tic_mem* tic, s32 value, void* data, const char* name)
{
    (void)data;
    tic_core* core = (tic_core*)tic;
    HSQUIRRELVM vm = core->currentVM;

    if(!vm) return;

    sq_pushroottable(vm);        // [root]
    sq_pushstring(vm, name, -1); // [root, name]

    if(SQ_FAILED(sq_get(vm, -2))) // [root] (name not found)
    {
        sq_poptop(vm); // []
        return;
    }
    // [root, fn]
    sq_pushroottable(vm);      // [root, fn, root]
    sq_pushinteger(vm, value); // [root, fn, root, value]

    if(SQ_FAILED(sq_call(vm, 2, SQFalse, SQTrue))) // [root, fn]
    {
        sq_getlasterror(vm); // [root, fn, err]
        sq_tostring(vm, -1); // [root, fn, err, str]

        const SQChar* errorString = "unknown error";
        sq_getstring(vm, -1, &errorString);
        if(core->data)
            core->data->error(core->data->data, errorString);
        sq_pop(vm, 3); // [root]  (error string, error, function)
    }
    else
    {
        sq_poptop(vm); // [root]  (fn)
    }

    sq_poptop(vm); // []      (root)
}

static void callSquirrelScanline(tic_mem* tic, s32 row, void* data)
{
    callSquirrelIntCallback(tic, row, data, SCN_FN);

    // try to call old scanline
    callSquirrelIntCallback(tic, row, data, "scanline");
}

static void callSquirrelBorder(tic_mem* tic, s32 row, void* data)
{
    callSquirrelIntCallback(tic, row, data, BDR_FN);
}

static void callSquirrelMenu(tic_mem* tic, s32 index, void* data)
{
    callSquirrelIntCallback(tic, index, data, MENU_FN);
}

static const char* const SquirrelKeywords[] =
    {
        "base", "break", "case", "catch", "class", "clone",
        "continue", "const", "default", "delete", "else", "enum",
        "extends", "for", "foreach", "function", "if", "in",
        "local", "null", "resume", "return", "switch", "this",
        "throw", "try", "typeof", "while", "yield", "constructor",
        "instanceof", "true", "false", "static", "__LINE__", "__FILE__"};

static inline bool isalnum_(char c)
{
    return isalnum((u8)c) || c == '_';
}

static const tic_outline_item* getSquirrelOutline(const char* code, s32* size)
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
        static const char FuncString[] = "function ";

        ptr = strstr(ptr, FuncString);

        if(ptr)
        {
            ptr += sizeof FuncString - 1;

            const char* start = ptr;
            const char* end = start;

            while(*ptr)
            {
                char c = *ptr;

                if(isalnum_(c) || c == ':')
                    ;
                else if(c == '(')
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
                tic_outline_item* next = realloc(items, (*size + 1) * Size);
                if(!next)
                {
                    // if realloc fails, free items and bail
                    free(items);
                    items = NULL;
                    *size = 0;
                    return NULL;
                }
                items = next;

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

void evalSquirrel(tic_mem* tic, const char* code)
{
    tic_core* core = (tic_core*)tic;
    HSQUIRRELVM vm = core->currentVM;

    // make sure that the Squirrel interpreter is initialized.
    if(vm == NULL)
    {
        if(!initSquirrel(tic, ""))
            return;
        vm = core->currentVM;
    }

    sq_settop(vm, 0);

    // compile error already reported
    if(SQ_FAILED(sq_compilebuffer(vm, code, strlen(code), "squirrel", SQTrue)))
        return;

    sq_pushroottable(vm);

    if(SQ_FAILED(sq_call(vm, 1, SQFalse, SQTrue)))
    {
        sq_getlasterror(vm);
        sq_tostring(vm, -1);
        const SQChar* errorString = "unknown error";
        sq_getstring(vm, -1, &errorString);
        if(core->data)
            core->data->error(core->data->data, errorString);
    }

    sq_settop(vm, 0);
}

static const u8 DemoRom[] =
    {
#include "../build/assets/squirreldemo.tic.dat"
};

static const u8 MarkRom[] =
    {
#include "../build/assets/squirrelmark.tic.dat"
};

TIC_EXPORT const tic_script EXPORT_SCRIPT(Squirrel) =
    {
        .id = 15,
        .name = "squirrel",
        .fileExtension = ".nut",
        .projectComment = "//",
        {
            .init = initSquirrel,
            .close = closeSquirrel,
            .tick = callSquirrelTick,
            .boot = callSquirrelBoot,

            .callback =
                {
                    .scanline = callSquirrelScanline,
                    .border = callSquirrelBorder,
                    .menu = callSquirrelMenu,
                },
        },

        .getOutline = getSquirrelOutline,
        .eval = evalSquirrel,

        .blockCommentStart = "/*",
        .blockCommentEnd = "*/",
        .blockCommentStart2 = NULL,
        .blockCommentEnd2 = NULL,
        .singleComment = "//",
        .blockStringStart = "@\"",
        .blockStringEnd = "\"",
        .blockEnd = "}",

        .keywords = SquirrelKeywords,
        .keywordsCount = COUNT_OF(SquirrelKeywords),

        .demo = {DemoRom, sizeof DemoRom, NULL},
        .mark = {MarkRom, sizeof MarkRom, "squirrelmark.tic"},
        .unicode = false,
        .byteEscape = "\\x%02X",
};

#if !defined(TIC_RUNTIME_STATIC)

#include "../../build/runtime_versions.h"
TIC_EXPORT const char* SCRIPT_RUNTIME_VERSION = TIC_RUNTIME_VERSION_SQUIRREL;

#endif