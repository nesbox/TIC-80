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

#include "fontmap.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <quickjs.h>

extern bool parse_note(const char* noteStr, s32* note, s32* octave);

static inline tic_core* getCore(JSContext* ctx)
{
    return JS_GetContextOpaque(ctx);
}

static s32 getInteger(JSContext* ctx, JSValueConst val)
{
    s32 res;
    JS_ToInt32(ctx, &res, val);
    return res;
}

static s32 getInteger2(JSContext* ctx, JSValueConst val, s32 defValue)
{
    s32 res;
    if(JS_IsUndefined(val))
    {
        res = defValue;
    }
    else
    {
        JS_ToInt32(ctx, &res, val);
    }

    return res;
}

static float getNumber(JSContext* ctx, JSValueConst val)
{
    double res;
    JS_ToFloat64(ctx, &res, val);

    return (float)res;
}

static bool isArray(JSContext* ctx, JSValueConst val)
{
    // QuickJS-ng's JS_IsArray checks the object itself; keep accepting arrays
    // wrapped in proxies, as the original context-taking API did.
    if(!JS_IsProxy(val)) return JS_IsArray(val);

    JSValue target = JS_GetProxyTarget(ctx, val);
    while(JS_IsProxy(target))
    {
        JSValue next = JS_GetProxyTarget(ctx, target);
        JS_FreeValue(ctx, target);
        target = next;
    }

    bool result = JS_IsArray(target);
    JS_FreeValue(ctx, target);
    return result;
}

static void js_report_error(JSContext* ctx, JSValueConst exception_val)
{
    tic_core* core = getCore(ctx);
    JSValue stack_val = JS_UNDEFINED;
    const char* message = JS_ToCString(ctx, exception_val);
    const char* stack = NULL;

    if(JS_IsError(exception_val))
    {
        stack_val = JS_GetPropertyStr(ctx, exception_val, "stack");
        if(!JS_IsUndefined(stack_val))
            stack = JS_ToCString(ctx, stack_val);
    }

    if(message)
    {
        char* text = NULL;

        if(stack)
        {
            size_t size = strlen(message) + strlen(stack) + sizeof "\n";
            text = malloc(size);

            if(text)
                snprintf(text, size, "%s\n%s", message, stack);
        }

        core->data->error(core->data->data, text ? text : message);
        free(text);
    }
    else
        core->data->error(core->data->data, "[exception]\n");

    JS_FreeCString(ctx, stack);
    JS_FreeCString(ctx, message);
    JS_FreeValue(ctx, stack_val);
}

static void js_std_dump_error(JSContext* ctx)
{
    JSValue exception_val = JS_GetException(ctx);

    js_report_error(ctx, exception_val);
    JS_FreeValue(ctx, exception_val);
}

// A QuickJS stack line is "    at TIC (index.js:8:9)"; the cart's global eval
// file is "index.js", while an eval snippet runs as "<eval>".
static s32 jsErrorLine(tic_mem* memory, const char* text)
{
    (void)memory;

    for(const char* line = text; *line;)
    {
        const char* end = strchr(line, '\n');
        if(!end)
            end = line + strlen(line);

        const char* ptr = line;
        while(ptr < end && isspace((u8)*ptr))
            ptr++;

        if(end - ptr > 3 && memcmp(ptr, "at ", 3) == 0)
        {
            static const char File[] = "index.js:";
            const char* file = strstr(ptr, File);

            if(file && file < end)
            {
                const char* num = file + sizeof File - 1;
                s32 value = 0;

                while(num < end && isdigit((u8)*num))
                    value = value * 10 + (*num++ - '0');

                if(num > file + sizeof File - 1 && (num >= end || *num == ':' || *num == ')'))
                    return value;
            }
        }

        line = *end ? end + 1 : end;
    }

    return 0;
}

static void closeJavascript(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;
    JSContext* ctx = core->currentVM;

    if(ctx)
    {
        JSRuntime* rt = JS_GetRuntime(ctx);
        JS_FreeContext(ctx);
        JS_FreeRuntime(rt);
        core->currentVM = NULL;
    }
}

static JSValue throwError(JSContext* ctx, const char* message);

static JSValue js_print(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc == 0)
        return JS_UNDEFINED;

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    const char* text = JS_ToCStringLen(ctx, NULL, argv[0]);
    s32 x = getInteger2(ctx, argv[1], 0);
    s32 y = getInteger2(ctx, argv[2], 0);
    s32 color = getInteger2(ctx, argv[3], TIC_DEFAULT_COLOR);
    bool fixed = JS_ToBool(ctx, argv[4]);
    s32 scale = getInteger2(ctx, argv[5], 1);
    bool alt = JS_ToBool(ctx, argv[6]);

    const char* source = text ? text : "nil";
    char* slots = tic_font_slots_from_utf8(source);

    s32 size = core->api.print(tic, slots ? slots : source, x, y, (u8)(color), fixed, scale, alt);

    free(slots);
    JS_FreeCString(ctx, text);

    return JS_NewInt32(ctx, size);
}

static JSValue js_cls(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    s32 color = getInteger2(ctx, argv[0], tic_color_black);

    core->api.cls(tic, (u8)(color));

    return JS_UNDEFINED;
}

static JSValue js_pix(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 2)
        return throwError(ctx, "invalid parameters, pix(x y [color])");

    s32 x = getInteger2(ctx, argv[0], 0);
    s32 y = getInteger2(ctx, argv[1], 0);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    if(JS_IsUndefined(argv[2]))
    {
        return JS_NewInt32(ctx, core->api.pix(tic, x, y, 0, true));
    }
    else
    {
        s32 color = getInteger(ctx, argv[2]);
        core->api.pix(tic, x, y, (u8)(color), false);
    }

    return JS_UNDEFINED;
}

static JSValue js_line(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 5)
        return throwError(ctx, "invalid parameters, line(x0 y0 x1 y1 color)");

    float x0 = getNumber(ctx, argv[0]);
    float y0 = getNumber(ctx, argv[1]);
    float x1 = getNumber(ctx, argv[2]);
    float y1 = getNumber(ctx, argv[3]);
    s32 color = getInteger2(ctx, argv[4], tic_color_black);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    core->api.line(tic, x0, y0, x1, y1, (u32)(color));

    return JS_UNDEFINED;
}

static JSValue js_rect(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 5)
        return throwError(ctx, "invalid parameters, rect(x y w h color)");

    s32 x = getInteger2(ctx, argv[0], 0);
    s32 y = getInteger2(ctx, argv[1], 0);
    s32 w = getInteger2(ctx, argv[2], 0);
    s32 h = getInteger2(ctx, argv[3], 0);
    s32 color = getInteger2(ctx, argv[4], 0);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    core->api.rect(tic, x, y, w, h, (u32)(color));

    return JS_UNDEFINED;
}

static JSValue js_rectb(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 5)
        return throwError(ctx, "invalid parameters, rectb(x y w h color)");

    s32 x = getInteger2(ctx, argv[0], 0);
    s32 y = getInteger2(ctx, argv[1], 0);
    s32 w = getInteger2(ctx, argv[2], 0);
    s32 h = getInteger2(ctx, argv[3], 0);
    s32 color = getInteger2(ctx, argv[4], 0);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    core->api.rectb(tic, x, y, w, h, (u32)(color));

    return JS_UNDEFINED;
}

static JSValue js_rrect(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;
    s32 x = getInteger2(ctx, argv[0], 0);
    s32 y = getInteger2(ctx, argv[1], 0);
    s32 w = getInteger2(ctx, argv[2], 0);
    s32 h = getInteger2(ctx, argv[3], 0);
    s32 color = getInteger2(ctx, argv[4], 0);
    s32 radius = argc >= 6 ? getInteger2(ctx, argv[5], 0) : -1;
    float exponent = argc >= 7 ? getNumber(ctx, argv[6]) : 2;

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    core->api.rrect(tic, x, y, w, h, (u32)color, radius, exponent);

    return JS_UNDEFINED;
}

static JSValue js_rrectb(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;
    s32 x = getInteger2(ctx, argv[0], 0);
    s32 y = getInteger2(ctx, argv[1], 0);
    s32 w = getInteger2(ctx, argv[2], 0);
    s32 h = getInteger2(ctx, argv[3], 0);
    s32 color = getInteger2(ctx, argv[4], 0);
    s32 radius = argc >= 6 ? getInteger2(ctx, argv[5], 0) : -1;
    float exponent = argc >= 7 ? getNumber(ctx, argv[6]) : 2;

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    core->api.rrectb(tic, x, y, w, h, (u32)color, radius, exponent);

    return JS_UNDEFINED;
}

static JSValue js_spr(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;
    static u8 colors[TIC_PALETTE_SIZE];
    s32 count = 0;

    s32 index = getInteger2(ctx, argv[0], 0);
    s32 x = getInteger2(ctx, argv[1], 0);
    s32 y = getInteger2(ctx, argv[2], 0);

    if(argc >= 4)
    {
        if(isArray(ctx, argv[3]))
        {
            for(s32 i = 0; i < TIC_PALETTE_SIZE; i++)
            {
                JSValue val = JS_GetPropertyUint32(ctx, argv[3], i);
                colors[i] = (u8)(getInteger2(ctx, val, -1));
                JS_FreeValue(ctx, val);
                count++;
            }
        }
        else
        {
            colors[0] = (u8)(getInteger2(ctx, argv[3], -1));
            count = 1;
        }
    }

    s32 scale = getInteger2(ctx, argv[4], 1);

    tic_flip flip = JS_IsBool(argv[5])
                        ? JS_ToBool(ctx, argv[5]) ? tic_horz_flip : tic_no_flip
                        : getInteger2(ctx, argv[5], tic_no_flip);

    tic_rotate rotate = getInteger2(ctx, argv[6], tic_no_rotate);
    s32 w = getInteger2(ctx, argv[7], 1);
    s32 h = getInteger2(ctx, argv[8], 1);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    core->api.spr(tic, index, x, y, w, h, colors, (u8)(count), scale, flip, rotate);

    return JS_UNDEFINED;
}

static JSValue js_btn(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    return JS_IsUndefined(argv[0])
               ? JS_NewUint32(ctx, core->api.btn(tic, -1))
               : JS_NewBool(ctx, core->api.btn(tic, getInteger(ctx, argv[0]) & 0x1f));
}

static JSValue js_btnp(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    if(JS_IsUndefined(argv[0]))
    {
        return JS_NewUint32(ctx, core->api.btnp(tic, -1, -1, -1));
    }

    s32 index = getInteger(ctx, argv[0]);
    u32 hold = getInteger2(ctx, argv[1], -1);
    u32 period = getInteger2(ctx, argv[2], -1);

    return JS_NewBool(ctx, core->api.btnp(tic, index & 0x1f, hold, period));
}

static JSValue js_btnr(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    return JS_IsUndefined(argv[0])
               ? JS_NewUint32(ctx, core->api.btnr(tic, -1))
               : JS_NewBool(ctx, core->api.btnr(tic, getInteger(ctx, argv[0]) & 0x1f));
}

static JSValue js_key(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = &core->memory;

    if(JS_IsUndefined(argv[0]))
        return JS_NewBool(ctx, core->api.key(tic, tic_key_unknown));

    tic_key key = (tic_key)(getInteger(ctx, argv[0]));

    if(key >= tic_keys_count)
        return JS_NewBool(ctx, false);

    return JS_NewBool(ctx, core->api.key(tic, key));
}

static JSValue js_keyr(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = &core->memory;

    if(JS_IsUndefined(argv[0]))
        return JS_NewBool(ctx, core->api.keyr(tic, tic_key_unknown));

    tic_key key = (tic_key)(getInteger(ctx, argv[0]));

    if(key >= tic_keys_count)
        return JS_NewBool(ctx, false);

    return JS_NewBool(ctx, core->api.keyr(tic, key));
}

static JSValue throwError(JSContext* ctx, const char* message)
{
    JSValue err = JS_NewError(ctx);
    JS_SetPropertyStr(ctx, err, "message", JS_NewString(ctx, message));
    return JS_Throw(ctx, err);
}

static JSValue js_keyp(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = &core->memory;

    if(JS_IsUndefined(argv[0]))
        return JS_NewBool(ctx, core->api.keyp(tic, tic_key_unknown, -1, -1));

    tic_key key = (tic_key)(getInteger(ctx, argv[0]));

    if(key >= tic_keys_count)
        return JS_NewBool(ctx, false);

    u32 hold = getInteger2(ctx, argv[1], -1);
    u32 period = getInteger2(ctx, argv[2], -1);

    return JS_NewBool(ctx, core->api.keyp(tic, key, hold, period));
}

static JSValue js_sfx(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    if(argc < 1)
        return throwError(ctx, "invalid sfx index");

    s32 index = getInteger2(ctx, argv[0], -1);

    s32 note = -1;
    s32 octave = -1;
    s32 speed = SFX_DEF_SPEED;

    if(index < SFX_COUNT)
    {
        if(index >= 0)
        {
            tic_sample* effect = tic->ram->sfx.samples.data + index;

            note = effect->note;
            octave = effect->octave;
            speed = effect->speed;

            if(!JS_IsUndefined(argv[1]))
            {
                if(JS_IsString(argv[1]))
                {
                    const char* noteStr = JS_ToCStringLen(ctx, NULL, argv[1]);

                    if(!parse_note(noteStr, &note, &octave))
                    {
                        JS_FreeCString(ctx, noteStr);
                        return throwError(ctx, "invalid note, should be like C#4");
                    }

                    JS_FreeCString(ctx, noteStr);
                }
                else
                {
                    s32 id = getInteger(ctx, argv[1]);
                    note = id % NOTES;
                    octave = id / NOTES;
                }
            }
        }
    }
    else
    {
        return throwError(ctx, "unknown sfx index");
    }

    s32 duration = getInteger2(ctx, argv[2], -1);
    s32 channel = getInteger2(ctx, argv[3], 0);
    s32 volumes[TIC80_SAMPLE_CHANNELS];

    if(isArray(ctx, argv[4]))
    {
        for(s32 i = 0; i < COUNT_OF(volumes); i++)
        {
            JSValue val = JS_GetPropertyUint32(ctx, argv[4], i);
            volumes[i] = getInteger(ctx, val);
            JS_FreeValue(ctx, val);
        }
    }
    else
        volumes[0] = volumes[1] = getInteger2(ctx, argv[4], MAX_VOLUME);

    speed = getInteger2(ctx, argv[5], speed);

    if(channel >= 0 && channel < TIC_SOUND_CHANNELS)
    {
        core->api.sfx(tic, index, note, octave, duration, channel, volumes[0] & 0xf, volumes[1] & 0xf, speed);
    }
    else
        return throwError(ctx, "unknown channel");

    return JS_UNDEFINED;
}

typedef struct
{
    JSContext* ctx;
    JSValueConst func;
} RemapData;

static void remapCallback(void* data, s32 x, s32 y, RemapResult* result)
{
    RemapData* remap = (RemapData*)data;
    JSContext* ctx = remap->ctx;

    JSValue res = JS_Call(ctx, remap->func, JS_UNDEFINED, 3,
                          (JSValueConst[]){
                              JS_NewInt32(ctx, result->index),
                              JS_NewInt32(ctx, x),
                              JS_NewInt32(ctx, y),
                          });

    if(isArray(ctx, res))
    {
        JSValue val = JS_GetPropertyUint32(ctx, res, 0);
        result->index = (u8)(getInteger(ctx, val));
        JS_FreeValue(ctx, val);
        val = JS_GetPropertyUint32(ctx, res, 1);
        result->flip = getInteger2(ctx, val, result->flip);
        JS_FreeValue(ctx, val);
        val = JS_GetPropertyUint32(ctx, res, 2);
        result->rotate = getInteger2(ctx, val, result->rotate);
        JS_FreeValue(ctx, val);
    }
    else
    {
        result->index = JS_IsUndefined(res) ? 0 : (u8)(getInteger(ctx, res));
    }
    JS_FreeValue(ctx, res);
}

static JSValue js_map(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;
    s32 x = getInteger2(ctx, argv[0], 0);
    s32 y = getInteger2(ctx, argv[1], 0);
    s32 w = getInteger2(ctx, argv[2], TIC_MAP_SCREEN_WIDTH);
    s32 h = getInteger2(ctx, argv[3], TIC_MAP_SCREEN_HEIGHT);
    s32 sx = getInteger2(ctx, argv[4], 0);
    s32 sy = getInteger2(ctx, argv[5], 0);
    s32 scale = getInteger2(ctx, argv[7], 1);

    static u8 colors[TIC_PALETTE_SIZE];
    s32 count = 0;

    if(argc >= 7)
    {
        if(isArray(ctx, argv[6]))
        {
            for(s32 i = 0; i < TIC_PALETTE_SIZE; i++)
            {
                JSValue val = JS_GetPropertyUint32(ctx, argv[6], i);
                colors[i] = (u8)(getInteger2(ctx, val, -1));
                JS_FreeValue(ctx, val);
                count++;
            }
        }
        else
        {
            colors[0] = (u8)(getInteger2(ctx, argv[6], 0));
            count = 1;
        }
    }

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    if(JS_IsFunction(ctx, argv[8]))
    {
        RemapData data = {ctx, argv[8]};
        core->api.map((tic_mem*)getCore(ctx), x, y, w, h, sx, sy, colors, (u8)(count), scale, remapCallback, &data);
    }
    else
    {
        core->api.map(tic, x, y, w, h, sx, sy, colors, (u8)(count), scale, NULL, NULL);
    }

    return JS_UNDEFINED;
}

static JSValue js_mget(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 2)
        return throwError(ctx, "invalid parameters, mget(x y)");

    s32 x = getInteger2(ctx, argv[0], 0);
    s32 y = getInteger2(ctx, argv[1], 0);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    u8 value = core->api.mget(tic, x, y);
    return JS_NewInt32(ctx, value);
}

static JSValue js_mset(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 3)
        return throwError(ctx, "invalid parameters, mset(x y tile_id)");

    s32 x = getInteger2(ctx, argv[0], 0);
    s32 y = getInteger2(ctx, argv[1], 0);
    u8 value = (u8)(getInteger2(ctx, argv[2], 0));

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    core->api.mset(tic, x, y, value);

    return JS_UNDEFINED;
}

static JSValue js_peek(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 1)
        return throwError(ctx, "invalid parameters, peek(addr [bits])");

    s32 address = getInteger(ctx, argv[0]);
    s32 bits = getInteger2(ctx, argv[1], BITS_IN_BYTE);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    return JS_NewInt32(ctx, core->api.peek(tic, address, bits));
}

static JSValue js_poke(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 2)
        return throwError(ctx, "invalid parameters, poke(addr value [bits])");

    s32 address = getInteger(ctx, argv[0]);
    u8 value = (u8)(getInteger(ctx, argv[1]));
    s32 bits = getInteger2(ctx, argv[2], BITS_IN_BYTE);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    core->api.poke(tic, address, value, bits);

    return JS_UNDEFINED;
}

static JSValue js_peek1(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    s32 address = getInteger(ctx, argv[0]);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    return JS_NewInt32(ctx, core->api.peek1(tic, address));
}

static JSValue js_poke1(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    s32 address = getInteger(ctx, argv[0]);
    u8 value = (u8)(getInteger(ctx, argv[1]));

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    core->api.poke1(tic, address, value);

    return JS_UNDEFINED;
}

static JSValue js_peek2(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    s32 address = getInteger(ctx, argv[0]);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    return JS_NewInt32(ctx, core->api.peek2(tic, address));
}

static JSValue js_poke2(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    s32 address = getInteger(ctx, argv[0]);
    u8 value = (u8)(getInteger(ctx, argv[1]));

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    core->api.poke2(tic, address, value);

    return JS_UNDEFINED;
}

static JSValue js_peek4(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    s32 address = getInteger(ctx, argv[0]);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    return JS_NewInt32(ctx, core->api.peek4(tic, address));
}

static JSValue js_poke4(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    s32 address = getInteger(ctx, argv[0]);
    u8 value = (u8)(getInteger(ctx, argv[1]));

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    core->api.poke4(tic, address, value);

    return JS_UNDEFINED;
}

static JSValue js_memcpy(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    s32 dest = getInteger(ctx, argv[0]);
    s32 src = getInteger(ctx, argv[1]);
    s32 size = getInteger(ctx, argv[2]);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    core->api.memcpy(tic, dest, src, size);

    return JS_UNDEFINED;
}

static JSValue js_memset(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    s32 dest = getInteger(ctx, argv[0]);
    u8 value = (u8)(getInteger(ctx, argv[1]));
    s32 size = getInteger(ctx, argv[2]);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    core->api.memset(tic, dest, value, size);

    return JS_UNDEFINED;
}

static JSValue js_trace(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    const char* text = JS_ToCString(ctx, argv[0]);
    u8 color = (u8)(getInteger2(ctx, argv[1], TIC_DEFAULT_COLOR));

    core->api.trace(tic, text, color);

    JS_FreeCString(ctx, text);
    return JS_UNDEFINED;
}

static JSValue js_pmem(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    u32 index = getInteger(ctx, argv[0]);

    if(index < TIC_PERSISTENT_SIZE)
    {
        u32 val = core->api.pmem(tic, index, 0, false);

        if(!JS_IsUndefined(argv[1]))
        {
            core->api.pmem(tic, index, getInteger(ctx, argv[1]), true);
        }

        return JS_NewInt32(ctx, val);
    }

    return throwError(ctx, "invalid persistent tic index");
}

static JSValue js_time(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)argv;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    return JS_NewFloat64(ctx, core->api.time(tic));
}

static JSValue js_tstamp(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)argv;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    return JS_NewInt32(ctx, core->api.tstamp(tic));
}

static JSValue js_exit(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)argv;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    core->api.exit(tic);

    return JS_UNDEFINED;
}

static JSValue js_font(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    const char* text = JS_ToCString(ctx, argv[0]);
    s32 x = getInteger(ctx, argv[1]);
    s32 y = getInteger(ctx, argv[2]);
    u8 chromakey = (u8)(getInteger(ctx, argv[3]));
    s32 width = getInteger2(ctx, argv[4], TIC_SPRITESIZE);
    s32 height = getInteger2(ctx, argv[5], TIC_SPRITESIZE);
    bool fixed = JS_ToBool(ctx, argv[6]);
    s32 scale = getInteger2(ctx, argv[7], 1);
    bool alt = JS_ToBool(ctx, argv[8]);

    char* slots = tic_font_slots_from_utf8(text);

    s32 size = scale ? core->api.font(tic, slots ? slots : text, x, y, &chromakey, 1, width, height, fixed, scale, alt) : 0;

    free(slots);
    JS_FreeCString(ctx, text);
    return JS_NewInt32(ctx, size);
}

static JSValue js_mouse(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)argv;
    (void)this_val;
    tic_core* core = getCore(ctx);

    const tic80_mouse* mouse = &core->memory.ram->input.mouse;

    JSValue arr = JS_NewArray(ctx);

    tic_point pos = core->api.mouse((tic_mem*)core);

    JS_SetPropertyUint32(ctx, arr, 0, JS_NewInt32(ctx, pos.x));
    JS_SetPropertyUint32(ctx, arr, 1, JS_NewInt32(ctx, pos.y));
    JS_SetPropertyUint32(ctx, arr, 2, JS_NewBool(ctx, (bool)(mouse->left)));
    JS_SetPropertyUint32(ctx, arr, 3, JS_NewBool(ctx, (bool)(mouse->middle)));
    JS_SetPropertyUint32(ctx, arr, 4, JS_NewBool(ctx, (bool)(mouse->right)));
    JS_SetPropertyUint32(ctx, arr, 5, JS_NewInt32(ctx, mouse->scrollx));
    JS_SetPropertyUint32(ctx, arr, 6, JS_NewInt32(ctx, mouse->scrolly));

    return arr;
}

static JSValue js_circ(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 4)
        return throwError(ctx, "invalid parameters, circ(x y radius color)");

    s32 x = getInteger(ctx, argv[0]);
    s32 y = getInteger(ctx, argv[1]);
    s32 radius = getInteger(ctx, argv[2]);
    s32 color = getInteger(ctx, argv[3]);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    core->api.circ(tic, x, y, radius, (u32)(color));

    return JS_UNDEFINED;
}

static JSValue js_circb(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 4)
        return throwError(ctx, "invalid parameters, circb(x y radius color)");

    s32 x = getInteger(ctx, argv[0]);
    s32 y = getInteger(ctx, argv[1]);
    s32 radius = getInteger(ctx, argv[2]);
    s32 color = getInteger(ctx, argv[3]);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    core->api.circb(tic, x, y, radius, (u32)(color));

    return JS_UNDEFINED;
}

static JSValue js_elli(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 5)
        return throwError(ctx, "invalid parameters, elli(x y a b color)");

    s32 x = getInteger(ctx, argv[0]);
    s32 y = getInteger(ctx, argv[1]);
    s32 a = getInteger(ctx, argv[2]);
    s32 b = getInteger(ctx, argv[3]);
    s32 color = getInteger(ctx, argv[4]);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    core->api.elli(tic, x, y, a, b, (u32)(color));

    return JS_UNDEFINED;
}

static JSValue js_ellib(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 5)
        return throwError(ctx, "invalid parameters, ellib(x y a b color)");

    s32 x = getInteger(ctx, argv[0]);
    s32 y = getInteger(ctx, argv[1]);
    s32 a = getInteger(ctx, argv[2]);
    s32 b = getInteger(ctx, argv[3]);
    s32 color = getInteger(ctx, argv[4]);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    core->api.ellib(tic, x, y, a, b, (u32)(color));

    return JS_UNDEFINED;
}

static JSValue js_paint(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 3)
        return throwError(ctx, "invalid parameters, paint(x y color [bordercolor])");

    s32 x = getInteger(ctx, argv[0]);
    s32 y = getInteger(ctx, argv[1]);
    s32 color = getInteger(ctx, argv[2]);
    s32 bordercolor = getInteger2(ctx, argv[3], -1);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    core->api.paint(tic, x, y, (u32)(color), (u8)(bordercolor));

    return JS_UNDEFINED;
}

static JSValue js_tri(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 7)
        return throwError(ctx, "invalid parameters, tri(x1 y1 x2 y2 x3 y3 color)");

    float pt[6];

    for(s32 i = 0; i < COUNT_OF(pt); i++)
        pt[i] = getNumber(ctx, argv[i]);

    s32 color = getInteger(ctx, argv[6]);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    core->api.tri(tic, pt[0], pt[1], pt[2], pt[3], pt[4], pt[5], (u32)(color));

    return JS_UNDEFINED;
}

static JSValue js_trib(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 7)
        return throwError(ctx, "invalid parameters, trib(x1 y1 x2 y2 x3 y3 color)");

    float pt[6];

    for(s32 i = 0; i < COUNT_OF(pt); i++)
        pt[i] = getNumber(ctx, argv[i]);

    s32 color = getInteger(ctx, argv[6]);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    core->api.trib(tic, pt[0], pt[1], pt[2], pt[3], pt[4], pt[5], (u32)(color));

    return JS_UNDEFINED;
}

#if defined(BUILD_DEPRECATED)

static JSValue js_textri(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    float pt[12];

    for(s32 i = 0; i < COUNT_OF(pt); i++)
        pt[i] = getNumber(ctx, argv[i]);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    bool use_map = JS_ToBool(ctx, argv[12]);

    static u8 colors[TIC_PALETTE_SIZE];
    s32 count = 0;
    if(isArray(ctx, argv[13]))
    {
        for(s32 i = 0; i < TIC_PALETTE_SIZE; i++)
        {
            JSValue val = JS_GetPropertyUint32(ctx, argv[13], i);
            colors[i] = (u8)(getInteger2(ctx, val, -1));
            JS_FreeValue(ctx, val);
            count++;
        }
    }
    else
    {
        colors[0] = (u8)(getInteger2(ctx, argv[13], 0));
        count = 1;
    }

    core->api.textri(tic,
                     pt[0], pt[1],   //  xy 1
                     pt[2], pt[3],   //  xy 2
                     pt[4], pt[5],   //  xy 3
                     pt[6], pt[7],   //  uv 1
                     pt[8], pt[9],   //  uv 2
                     pt[10], pt[11], //  uv 3
                     use_map,        //  use_map
                     colors, count); //  chroma

    return JS_UNDEFINED;
}

#endif

static JSValue js_ttri(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;
    float pt[12];

    for(s32 i = 0; i < COUNT_OF(pt); i++)
        pt[i] = getNumber(ctx, argv[i]);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    tic_texture_src src = argc >= 13 ? getInteger(ctx, argv[12]) : tic_tiles_texture;

    static u8 colors[TIC_PALETTE_SIZE];
    s32 count = 0;
    if(argc >= 14)
    {
        if(isArray(ctx, argv[13]))
        {
            for(s32 i = 0; i < TIC_PALETTE_SIZE; i++)
            {
                JSValue val = JS_GetPropertyUint32(ctx, argv[13], i);
                colors[i] = (u8)(getInteger2(ctx, val, -1));
                JS_FreeValue(ctx, val);
                count++;
            }
        }
        else
        {
            colors[0] = (u8)(getInteger2(ctx, argv[13], 0));
            count = 1;
        }
    }

    float z[3] = {0, 0, 0};
    bool depth = argc >= 17;

    if(depth)
    {
        for(s32 i = 0; i < COUNT_OF(z); i++)
        {
            if(JS_IsUndefined(argv[14 + i]))
                depth = false;
            else
                z[i] = getNumber(ctx, argv[14 + i]);
        }
    }

    core->api.ttri(tic, pt[0], pt[1],        //  xy 1
                   pt[2], pt[3],             //  xy 2
                   pt[4], pt[5],             //  xy 3
                   pt[6], pt[7],             //  uv 1
                   pt[8], pt[9],             //  uv 2
                   pt[10], pt[11],           //  uv 3
                   src,                      //  texture source
                   colors, count,            //  chroma
                   z[0], z[1], z[2], depth); //  depth

    return JS_UNDEFINED;
}

static JSValue js_clip(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    s32 x = getInteger(ctx, argv[0]);
    s32 y = getInteger(ctx, argv[1]);
    s32 w = getInteger2(ctx, argv[2], TIC80_WIDTH);
    s32 h = getInteger2(ctx, argv[3], TIC80_HEIGHT);

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    core->api.clip(tic, x, y, w, h);

    return JS_UNDEFINED;
}

static JSValue js_music(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    s32 track = getInteger2(ctx, argv[0], -1);
    core->api.music(tic, -1, 0, 0, false, false, -1, -1);

    if(track >= 0)
    {
        if(track > MUSIC_TRACKS - 1)
        {
            return throwError(ctx, "invalid music track index");
        }

        s32 frame = getInteger2(ctx, argv[1], -1);
        s32 row = getInteger2(ctx, argv[2], -1);
        bool loop = JS_IsUndefined(argv[3]) ? true : JS_ToBool(ctx, argv[3]);
        bool sustain = JS_ToBool(ctx, argv[4]);
        s32 tempo = getInteger2(ctx, argv[5], -1);
        s32 speed = getInteger2(ctx, argv[6], -1);

        core->api.music(tic, track, frame, row, loop, sustain, tempo, speed);
    }

    return JS_UNDEFINED;
}

static JSValue js_vbank(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    s32 prev = core->state.vbank.id;

    if(!JS_IsUndefined(argv[0]))
        core->api.vbank(tic, getInteger2(ctx, argv[0], 0));

    return JS_NewUint32(ctx, prev);
}

static JSValue js_sync(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    u32 mask = getInteger2(ctx, argv[0], 0);
    s32 bank = getInteger2(ctx, argv[1], 0);
    bool toCart = JS_ToBool(ctx, argv[2]);

    if(bank >= 0 && bank < TIC_BANKS)
        core->api.sync(tic, mask, bank, toCart);
    else
        return throwError(ctx, "sync() error, invalid bank");

    return JS_UNDEFINED;
}

static JSValue js_reset(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)argv;
    (void)this_val;
    tic_core* core = getCore(ctx);

    core->state.initialized = false;

    return JS_UNDEFINED;
}

static JSValue js_fget(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    u32 index = getInteger2(ctx, argv[0], 0);
    u32 flag = getInteger2(ctx, argv[1], 0);

    bool value = core->api.fget(tic, index, (u8)(flag));

    return JS_NewBool(ctx, value);
}

static JSValue js_fset(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)this_val;

    if(argc < 3)
        return throwError(ctx, "invalid parameters, fset(sprite_id flag bool)");

    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;

    u32 index = getInteger2(ctx, argv[0], 0);
    u32 flag = getInteger2(ctx, argv[1], 0);
    bool value = JS_ToBool(ctx, argv[2]);

    core->api.fset(tic, index, (u8)(flag), value);

    return JS_UNDEFINED;
}

static JSValue js_vqt(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    s32 bin = getInteger(ctx, argv[0]);

    return JS_NewFloat64(ctx, core->api.vqt(tic, bin));
}

static JSValue js_vqts(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    s32 bin = getInteger(ctx, argv[0]);

    return JS_NewFloat64(ctx, core->api.vqts(tic, bin));
}

static JSValue js_vqtr(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    s32 bin = getInteger(ctx, argv[0]);

    return JS_NewFloat64(ctx, core->api.vqtr(tic, bin));
}

static JSValue js_vqtrs(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    s32 bin = getInteger(ctx, argv[0]);

    return JS_NewFloat64(ctx, core->api.vqtrs(tic, bin));
}

static JSValue js_vqtw(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    s32 bin = getInteger(ctx, argv[0]);

    return JS_NewFloat64(ctx, core->api.vqtw(tic, bin));
}

static JSValue js_vqtsw(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    s32 bin = getInteger(ctx, argv[0]);

    return JS_NewFloat64(ctx, core->api.vqtsw(tic, bin));
}

static JSValue js_vqtrw(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    s32 bin = getInteger(ctx, argv[0]);

    return JS_NewFloat64(ctx, core->api.vqtrw(tic, bin));
}

static JSValue js_vqtrsw(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    s32 bin = getInteger(ctx, argv[0]);

    return JS_NewFloat64(ctx, core->api.vqtrsw(tic, bin));
}

static JSValue js_fft(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    s32 start_freq = getInteger(ctx, argv[0]);
    s32 end_freq = getInteger2(ctx, argv[1], -1);

    return JS_NewFloat64(ctx, core->api.fft(tic, start_freq, end_freq));
}

static JSValue js_fftr(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    s32 start_freq = getInteger(ctx, argv[0]);
    s32 end_freq = getInteger2(ctx, argv[1], -1);

    return JS_NewFloat64(ctx, core->api.fftr(tic, start_freq, end_freq));
}

static JSValue js_fftrs(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    s32 start_freq = getInteger(ctx, argv[0]);
    s32 end_freq = getInteger2(ctx, argv[1], -1);

    return JS_NewFloat64(ctx, core->api.fftrs(tic, start_freq, end_freq));
}

static JSValue js_ffts(JSContext* ctx, JSValueConst this_val, s32 argc, JSValueConst* argv)
{
    (void)argc;
    (void)this_val;
    tic_core* core = getCore(ctx);
    tic_mem* tic = (tic_mem*)core;
    s32 start_freq = getInteger(ctx, argv[0]);
    s32 end_freq = getInteger2(ctx, argv[1], -1);

    return JS_NewFloat64(ctx, core->api.ffts(tic, start_freq, end_freq));
}

static bool initJavascript(tic_mem* tic, const char* code)
{
    closeJavascript(tic);

    JSRuntime* rt = JS_NewRuntime();
#ifndef NDEBUG
    JS_SetDumpFlags(rt, JS_DUMP_LEAKS);
#endif
    JSContext* ctx = JS_NewContext(rt);

    tic_core* core = (tic_core*)tic;
    core->currentVM = ctx;
    JS_SetContextOpaque(ctx, core);

    {
        JSValue global = JS_GetGlobalObject(ctx);

#define API_FUNC_DEF(name, _, __, paramsCount, ...) \
    JS_SetPropertyStr(ctx, global, #name, JS_NewCFunction(ctx, js_##name, #name, paramsCount));

        TIC_API_LIST(API_FUNC_DEF)

#if defined(BUILD_DEPRECATED)
        API_FUNC_DEF(textri, _, _, 14)
#endif

#undef API_FUNC_DEF

        JS_FreeValue(ctx, global);
    }

    JSValue ret = JS_Eval(ctx, code, strlen(code), "index.js", JS_EVAL_TYPE_GLOBAL);
    if(JS_IsException(ret))
    {
        js_std_dump_error(ctx);
        closeJavascript(tic);
        return false;
    }
    else
        JS_FreeValue(ctx, ret);

    return true;
}

static bool callFunc1(JSContext* ctx, JSValue func, JSValue this_val, JSValue value)
{
    JSValue ret = JS_Call(ctx, func, this_val, 1, (JSValueConst[]){value});
    if(JS_IsException(ret))
    {
        js_std_dump_error(ctx);
        return false;
    }
    else
        JS_FreeValue(ctx, ret);

    return true;
}

static bool callFunc(JSContext* ctx, JSValue func, JSValue this_val)
{
    JSValue ret = JS_Call(ctx, func, this_val, 0, NULL);
    if(JS_IsException(ret))
    {
        js_std_dump_error(ctx);
        return false;
    }
    else
        JS_FreeValue(ctx, ret);

    return true;
}

static void callJavascriptTick(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;
    JSContext* ctx = core->currentVM;

    if(ctx)
    {
        JSValue global = JS_GetGlobalObject(ctx);
        JSValue func = JS_GetPropertyStr(ctx, global, TIC_FN);

        if(JS_IsFunction(ctx, func))
        {
            {
                JSContext* ctx1;

                for(;;)
                {
                    s32 err = JS_ExecutePendingJob(JS_GetRuntime(ctx), &ctx1);
                    if(err <= 0)
                    {
                        if(err < 0)
                        {
                            js_std_dump_error(ctx);
                        }
                        break;
                    }
                }
            }

            if(callFunc(ctx, func, global))
            {
#if defined(BUILD_DEPRECATED)
                // call OVR() callback for backward compatibility
                {
                    JSValue ovrfunc = JS_GetPropertyStr(ctx, global, OVR_FN);

                    if(JS_IsFunction(ctx, ovrfunc))
                    {
                        OVR(core)
                        {
                            callFunc(ctx, ovrfunc, global);
                        }
                    }

                    JS_FreeValue(ctx, ovrfunc);
                }
#endif
            }
        }
        else
            core->data->error(core->data->data, "'function TIC()...' isn't found :(");

        JS_FreeValue(ctx, func);
        JS_FreeValue(ctx, global);
    }
}

static void callJavascriptIntCallback(tic_mem* tic, s32 value, void* data, const char* name)
{
    (void)data;
    tic_core* core = (tic_core*)tic;
    JSContext* ctx = core->currentVM;

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue func = JS_GetPropertyStr(ctx, global, name);

    if(JS_IsFunction(ctx, func))
    {
        callFunc1(ctx, func, global, JS_NewInt32(ctx, value));
    }

    JS_FreeValue(ctx, func);
    JS_FreeValue(ctx, global);
}

static void callJavascriptScanline(tic_mem* tic, s32 row, void* data)
{
    callJavascriptIntCallback(tic, row, data, SCN_FN);

    // try to call old scanline
    callJavascriptIntCallback(tic, row, data, "scanline");
}

static void callJavascriptBorder(tic_mem* tic, s32 row, void* data)
{
    callJavascriptIntCallback(tic, row, data, BDR_FN);
}

static void callJavascriptMenu(tic_mem* tic, s32 index, void* data)
{
    callJavascriptIntCallback(tic, index, data, MENU_FN);
}

static void callJavascriptBoot(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;
    JSContext* ctx = core->currentVM;

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue func = JS_GetPropertyStr(ctx, global, BOOT_FN);

    if(JS_IsFunction(ctx, func))
    {
        callFunc(ctx, func, global);
    }

    JS_FreeValue(ctx, func);

#if defined(BUILD_RENDER_CACHE)
    JSValue scn_func = JS_GetPropertyStr(ctx, global, SCN_FN);
    bool has_scn = JS_IsFunction(ctx, scn_func);
    JS_FreeValue(ctx, scn_func);

    if(!has_scn)
    {
        JSValue scanline_func = JS_GetPropertyStr(ctx, global, "scanline");
        has_scn = JS_IsFunction(ctx, scanline_func);
        JS_FreeValue(ctx, scanline_func);
    }

    JSValue bdr_func = JS_GetPropertyStr(ctx, global, BDR_FN);
    bool has_bdr = JS_IsFunction(ctx, bdr_func);
    JS_FreeValue(ctx, bdr_func);
#endif

    JS_FreeValue(ctx, global);

#if defined(BUILD_RENDER_CACHE)
    core->state.has_scn = has_scn;
    core->state.has_bdr = has_bdr;
#endif
}

static const char* const JsKeywords[] =
    {
        "await", "break", "case", "catch", "class", "const", "continue", "debugger",
        "default", "delete", "do", "else", "enum", "export", "extends", "false",
        "finally", "for", "function", "if", "implements", "import", "in", "instanceof",
        "interface", "let", "new", "null", "package", "private", "protected",
        "public", "return", "super", "switch", "static", "this", "throw", "try",
        "true", "typeof", "var", "void", "while", "with", "yield", "of"};

static inline bool isalnum_(char c)
{
    return isalnum((u8)c) || c == '_';
}

static const tic_outline_item* getJsOutline(const char* code, s32* size)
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

                if(isalnum_(c))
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

static void evalJs(tic_mem* tic, const char* code)
{
    tic_core* core = (tic_core*)tic;
    JSContext* ctx = core->currentVM;

    // Nothing has been run yet, so there is no context to evaluate against
    // and nowhere to report to either: core->data is assigned in
    // tic_core_tick, and the error report below reaches through it. Reporting
    // the absence of a context is what used to crash here.
    if(!ctx) return;

    JSValue ret = JS_Eval(ctx, code, strlen(code), "<eval>", JS_EVAL_TYPE_GLOBAL);

    if(JS_IsException(ret))
        js_std_dump_error(ctx);
    else
        JS_FreeValue(ctx, ret);
}

static const u8 DemoRom[] =
    {
#include "../build/assets/jsdemo.tic.dat"
};

static const u8 MarkRom[] =
    {
#include "../build/assets/jsmark.tic.dat"
};

static const u8 DemoFontMap[] =
    {
#include "../build/assets/fontmap.tic.dat"
};

TIC_EXPORT const tic_script EXPORT_SCRIPT(Js) =
    {
        .id = 12,
        .name = "js",
        .fileExtension = ".js",
        .projectComment = "//",
        {
            .init = initJavascript,
            .close = closeJavascript,
            .tick = callJavascriptTick,
            .boot = callJavascriptBoot,
            .callback =
                {
                    .scanline = callJavascriptScanline,
                    .border = callJavascriptBorder,
                    .menu = callJavascriptMenu,
                },
        },

        .getOutline = getJsOutline,
        .eval = evalJs,
        .errorLine = jsErrorLine,

        .blockCommentStart = "/*",
        .blockCommentEnd = "*/",
        .blockCommentStart2 = "<!--",
        .blockCommentEnd2 = "-->",
        .blockStringStart = NULL,
        .blockStringEnd = NULL,
        .singleComment = "//",
        .blockEnd = "}",

        .keywords = JsKeywords,
        .keywordsCount = COUNT_OF(JsKeywords),

        .demo = {DemoRom, sizeof DemoRom, NULL},
        .mark = {MarkRom, sizeof MarkRom, "jsmark.tic"},

        .demos = (struct tic_demo[]){
            {DemoFontMap, sizeof DemoFontMap, "fontmap.tic"},
            {0},
        },
        .unicode = true,
        .byteEscape = NULL,
};

#if !defined(TIC_RUNTIME_STATIC)

#include "../../build/runtime_versions.h"
TIC_EXPORT const char* SCRIPT_RUNTIME_VERSION = TIC_RUNTIME_VERSION_JS;

#endif