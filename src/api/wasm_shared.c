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

// The `wasm` script for the Emscripten build, without wasm3.
//
// The interpreter build (wasm.c) runs the cart inside wasm3, an interpreter
// compiled into the player: wasm inside wasm, every cart instruction paid for
// twice. Here the cart is a second, real WebAssembly instance, run by the
// browser's own engine, and the two modules share ONE linear memory:
//
//   address 0 .. 256K   the cart's region. The first 96K (TIC_RAM_SIZE) are
//                       the console RAM, so `core->memory.ram` is simply
//                       address 0 and both modules read and write the same
//                       bytes with no copying. The rest is the cart's own
//                       data, stack and heap.
//   address 256K ..     the player: static data, stack, malloc heap.
//                       (the link flag -sGLOBAL_BASE moves it up there)
//
// The cart's `env.memory` is the player's WebAssembly.Memory. A cart that
// defines its own memory is rewritten on load to import it instead (see
// `patch` below). The TIC-80 API the cart imports from "env" is handed
// straight from the player's exports (`wasmtic_*`): a call from the cart is a
// plain wasm-to-wasm call, and pointers it passes are already valid in the
// player, being the same address space.
//
// Limits compared to wasm3: the cart must stay inside its 256K (wasm3 bounds
// it with a 4 page memory, here an access above that lands in the player's
// data instead of trapping, and memory.grow would grow the player's heap), and
// the module is compiled asynchronously, since browsers refuse to compile
// anything bigger than a few KB synchronously on the main thread: the cart
// starts a few frames after it is loaded.

#include "core/core.h"

#include "tools.h"

#include <ctype.h>
#include <emscripten.h>
#include <stdint.h>
#include <stdio.h>

// The linear memory below this address belongs to the cart (4 wasm pages).
// Keep in step with -sGLOBAL_BASE in cmake/wasm.cmake.
#define WASM_SHARED_REGION (TIC_WASM_PAGE_COUNT * 64 * 1024)

enum
{
    SlotTIC,
    SlotBOOT,
    SlotSCN,
    SlotBDR,
    SlotMENU,
};

enum
{
    StateNone,
    StatePending,
    StateReady,
    StateFailed,
};

static struct
{
    tic_core* core;
    int state;
    bool bootWanted;
} wasmShared;

// ---------------------------------------------------------------- JS side --

// Rewrites a cart so that it can be instantiated over the player's memory:
//  - a defined memory becomes an import ("env", "memory"),
//  - the function table is exported (map() callbacks are table indexes).
// The cart's wasm3 build could reach both without their being exported.
// Returns the patched bytes.
EM_JS(void, tic_wasm_js_load, (const void* ptr, int size), {
    function leb(n)
    {
        const o = [];
        do {
            let b = n & 127;
            n >>>= 7;
            if(n) b |= 128;
            o.push(b);
        } while(n);
        return o;
    }

    function rd(a, p)
    {
        let r = 0, s = 0, b;
        do {
            b = a[p.i++];
            r |= (b & 127) << s;
            s += 7;
        } while(b & 128);
        return r >>> 0;
    }

    function str(s)
    {
        const u = new TextEncoder().encode(s);
        return [...leb(u.length), ...u];
    }

    function patch(a)
    {
        const secs = [];
        const p = {i : 8};
        while(p.i < a.length)
        {
            const id = a[p.i++];
            const len = rd(a, p);
            secs.push({id, data : a.subarray(p.i, p.i + len)});
            p.i += len;
        }

        // memory section: drop it, keep the minimum size for the import
        let memMin = null;
        const mi = secs.findIndex(s => s.id == 5);
        if(mi >= 0)
        {
            const q = {i : 0};
            const data = secs[mi].data;
            rd(data, q); // count, always 1
            const flags = data[q.i++];
            if(flags & 2) throw new Error("shared memory is not supported");
            memMin = rd(data, q);
            secs.splice(mi, 1);
        }

        // table section: make sure the table is exported
        let needTableExport = secs.some(s => s.id == 4);
        const ei = secs.findIndex(s => s.id == 7);
        if(needTableExport && ei >= 0)
        {
            const q = {i : 0};
            const data = secs[ei].data;
            const n = rd(data, q);
            for(let k = 0; k < n; k++)
            {
                const l = rd(data, q);
                q.i += l;
                const kind = data[q.i++];
                rd(data, q);
                if(kind == 1) needTableExport = false;
            }
        }
        if(needTableExport)
        {
            const entry = [...str("__indirect_function_table"), 1, 0];
            if(ei >= 0)
            {
                const q = {i : 0};
                const data = secs[ei].data;
                const n = rd(data, q);
                secs[ei].data = Uint8Array.from([...leb(n + 1), ...data.subarray(q.i), ...entry]);
            }
            else
            {
                const at = secs.findIndex(s => s.id > 7);
                const sec = {id : 7, data : Uint8Array.from([1, ...entry])};
                if(at < 0) secs.push(sec); else secs.splice(at, 0, sec);
            }
        }

        // import section: an imported memory may declare a maximum the
        // player's memory is far above, so it is dropped; a memory the cart
        // defined (above) is added as an import
        const extra = memMin !== null ? [...str("env"), ...str("memory"), 2, 0, ...leb(memMin)] : [];
        const ii = secs.findIndex(s => s.id == 2);
        if(ii >= 0 || extra.length)
        {
            const q = {i : 0};
            const data = ii >= 0 ? secs[ii].data : Uint8Array.of(0);
            const n = rd(data, q);
            const out = [];
            const limits = () => {
                const flags = data[q.i++];
                const min = rd(data, q);
                if(flags & 1) rd(data, q);
                return {flags, min};
            };
            for(let k = 0; k < n; k++)
            {
                const st = q.i;
                let l1 = rd(data, q);
                q.i += l1;
                l1 = rd(data, q);
                q.i += l1;
                const kind = data[q.i++];
                if(kind == 0) rd(data, q);
                else if(kind == 1) { q.i++; limits(); }
                else if(kind == 2)
                {
                    const head = data.subarray(st, q.i);
                    const l = limits();
                    if(l.flags & 2) throw new Error("shared memory is not supported");
                    out.push(...head, 0, ...leb(l.min));
                    continue;
                }
                else if(kind == 3) q.i += 2;
                else if(kind == 4) { q.i++; rd(data, q); }
                out.push(...data.subarray(st, q.i));
            }
            const sec = {id : 2, data : Uint8Array.from([...leb(n + (extra.length ? 1 : 0)), ...out, ...extra])};
            if(ii >= 0) secs[ii] = sec;
            else
            {
                const at = secs.findIndex(s => s.id > 2);
                if(at < 0) secs.push(sec); else secs.splice(at, 0, sec);
            }
        }

        const out = [...a.subarray(0, 8)];
        for(const s of secs)
        {
            out.push(s.id, ...leb(s.data.length));
            for(let k = 0; k < s.data.length; k += 8192) out.push(...s.data.subarray(k, k + 8192));
        }
        return Uint8Array.from(out);
    }

    const S = {state : 1, err : "", fn : [], tbl : null, inst : null};
    Module.ticWasm = S;

    const fail = e => {
        if(Module.ticWasm !== S) return;
        S.err = String(e && e.message || e);
        S.state = -1;
    };

    try
    {
        // Module.cartWasmUrl: the cart's wasm is a file of its own, next to
        // the page, and the binary section of the .tic (if any) is ignored
        const source = Module.cartWasmUrl
            ? fetch(Module.cartWasmUrl).then(r => {
                  if(!r.ok) throw new Error("cannot load " + Module.cartWasmUrl);
                  return r.arrayBuffer();
              }).then(b => new Uint8Array(b))
            : Promise.resolve(HEAPU8.slice(ptr, ptr + size));
        source
            .then(bytes => WebAssembly.compile(patch(bytes)))
            .then(mod => {
                const io = {};
                for(const i of WebAssembly.Module.imports(mod))
                {
                    const m = io[i.module] || (io[i.module] = {});
                    if(i.kind == "memory") m[i.name] = wasmMemory;
                    else if(i.kind == "function")
                    {
                        const f = i.module == "env" ? Module["_wasmtic_" + i.name] : undefined;
                        m[i.name] = f || (() => { throw new Error("unknown import " + i.module + "." + i.name); });
                    }
                }
                return WebAssembly.instantiate(mod, io);
            })
            .then(inst => {
                if(Module.ticWasm !== S) return;
                const ex = inst.exports;
                S.inst = inst;
                S.tbl = ex.__indirect_function_table || null;
                S.fn = ["TIC", "BOOT", "SCN", "BDR", "MENU"].map(n => typeof ex[n] == "function" ? ex[n] : null);
                if(!S.fn[0]) throw new Error("WASM must export a TIC function.");
                S.state = 2;
            })
            .catch(fail);
    }
    catch(e)
    {
        fail(e);
    }
});

// the page names the cart's wasm file with Module.cartWasmUrl
EM_JS(int, tic_wasm_js_external, (), {
    return Module.cartWasmUrl ? 1 : 0;
});

// 0: nothing loaded, 1: compiling, 2: ready, -1: failed
EM_JS(int, tic_wasm_js_state, (), {
    return Module.ticWasm ? Module.ticWasm.state : 0;
});

// bit n is set when the cart exports function slot n
EM_JS(int, tic_wasm_js_has, (), {
    const S = Module.ticWasm;
    let r = 0;
    if(S) S.fn.forEach((f, i) => { if(f) r |= 1 << i; });
    return r;
});

EM_JS(void, tic_wasm_js_error, (char* buf, int size), {
    const S = Module.ticWasm;
    stringToUTF8(S ? S.err : "", buf, size);
});

// calls an export of the cart, 1 if it threw (trap, or an error from the API)
EM_JS(int, tic_wasm_js_call, (int slot, int arg), {
    const S = Module.ticWasm;
    const f = S && S.fn[slot];
    if(!f) return 0;
    try
    {
        f(arg);
        return 0;
    }
    catch(e)
    {
        S.err = String(e && e.message || e);
        return 1;
    }
});

EM_JS(int, tic_wasm_js_table_call, (int index, int data, int x, int y, int result), {
    const S = Module.ticWasm;
    try
    {
        S.tbl.get(index)(data, x, y, result);
        return 0;
    }
    catch(e)
    {
        S.err = String(e && e.message || e);
        return 1;
    }
});

EM_JS(void, tic_wasm_js_close, (), {
    Module.ticWasm = null;
});

// ---------------------------------------------------------------- API ------
//
// Every function is imported by the cart as env.<name> and must keep the exact
// wasm signature the cart declares: ints are i32, floats f32.

#define API(ret, name, ...) EMSCRIPTEN_KEEPALIVE ret wasmtic_##name(__VA_ARGS__)

#define CORE tic_core* core = wasmShared.core
#define TIC  tic_mem* tic = (tic_mem*)core

static void apiError(const char* msg)
{
    if(wasmShared.core)
        wasmShared.core->data->error(wasmShared.core->data->data, msg);
}

API(void, line, float x0, float y0, float x1, float y1, int32_t color)
{
    CORE; TIC;
    core->api.line(tic, x0, y0, x1, y1, color);
}

API(void, circ, int32_t x, int32_t y, int32_t radius, int32_t color)
{
    CORE; TIC;
    if(radius >= 0)
        core->api.circ(tic, x, y, radius, color);
}

API(void, circb, int32_t x, int32_t y, int32_t radius, int32_t color)
{
    CORE; TIC;
    if(radius >= 0)
        core->api.circb(tic, x, y, radius, color);
}

API(void, elli, int32_t x, int32_t y, int32_t a, int32_t b, int32_t color)
{
    CORE; TIC;
    if(a >= 0 && b >= 0)
        core->api.elli(tic, x, y, a, b, color);
}

API(void, ellib, int32_t x, int32_t y, int32_t a, int32_t b, int32_t color)
{
    CORE; TIC;
    if(a >= 0 && b >= 0)
        core->api.ellib(tic, x, y, a, b, color);
}

API(void, paint, int32_t x, int32_t y, int32_t color, int32_t bordercolor)
{
    CORE; TIC;
    core->api.paint(tic, x, y, color, (int8_t)bordercolor);
}

API(void, rect, int32_t x, int32_t y, int32_t w, int32_t h, int32_t color)
{
    CORE; TIC;
    core->api.rect(tic, x, y, w, h, color);
}

API(void, rectb, int32_t x, int32_t y, int32_t w, int32_t h, int32_t color)
{
    CORE; TIC;
    core->api.rectb(tic, x, y, w, h, color);
}

API(void, rrect, int32_t x, int32_t y, int32_t w, int32_t h, int32_t color, int32_t radius, float exponent)
{
    CORE; TIC;
    core->api.rrect(tic, x, y, w, h, color, radius, exponent);
}

API(void, rrectb, int32_t x, int32_t y, int32_t w, int32_t h, int32_t color, int32_t radius, float exponent)
{
    CORE; TIC;
    core->api.rrectb(tic, x, y, w, h, color, radius, exponent);
}

API(void, tri, float x1, float y1, float x2, float y2, float x3, float y3, int32_t color)
{
    CORE; TIC;
    core->api.tri(tic, x1, y1, x2, y2, x3, y3, color);
}

API(void, trib, float x1, float y1, float x2, float y2, float x3, float y3, int32_t color)
{
    CORE; TIC;
    core->api.trib(tic, x1, y1, x2, y2, x3, y3, color);
}

// x1 y1 x2 y2 x3 y3 u1 v1 u2 v2 u3 v3 texsrc trans_colors colorCount z1 z2 z3 depth
API(void, ttri, float x1, float y1, float x2, float y2, float x3, float y3,
    float u1, float v1, float u2, float v2, float u3, float v3,
    int32_t texsrc, uint32_t trans_colors, int32_t colorCount, float z1, float z2, float z3, int32_t depth)
{
    CORE; TIC;
    u8* colors = (u8*)(uintptr_t)trans_colors;
    int8_t count = trans_colors ? (int8_t)colorCount : 0;
    core->api.ttri(tic, x1, y1, x2, y2, x3, y3, u1, v1, u2, v2, u3, v3, texsrc, colors, count, z1, z2, z3, depth != 0);
}

API(void, cls, int32_t color)
{
    CORE; TIC;
    color = ((int8_t)color == -1) ? 0 : color;
    core->api.cls(tic, (int8_t)color);
}

API(int32_t, btn, int32_t index)
{
    CORE;
    return core->api.btn((tic_mem*)core, index);
}

API(int32_t, btnp, int32_t index, int32_t hold, int32_t period)
{
    CORE;
    return core->api.btnp((tic_mem*)core, index, hold, period) ? 1 : 0;
}

API(int32_t, btnr, int32_t index)
{
    CORE;
    return core->api.btnr((tic_mem*)core, index);
}

API(int32_t, key, int32_t index)
{
    CORE;
    if(index == -1)
        index = tic_key_unknown;
    return core->api.key((tic_mem*)core, (tic_key)index);
}

API(int32_t, keyp, int32_t index, int32_t hold, int32_t period)
{
    CORE;
    index = (int8_t)index;
    if(index == -1)
        index = tic_key_unknown;
    return core->api.keyp((tic_mem*)core, (tic_key)index, hold, period);
}

API(int32_t, keyr, int32_t index)
{
    CORE;
    if(index == -1)
        index = tic_key_unknown;
    return core->api.keyr((tic_mem*)core, (tic_key)index);
}

API(int32_t, fget, int32_t sprite_index, int32_t flag)
{
    CORE; TIC;
    return core->api.fget(tic, sprite_index, (int8_t)flag) ? 1 : 0;
}

API(void, fset, int32_t sprite_index, int32_t flag, int32_t value)
{
    CORE; TIC;
    core->api.fset(tic, sprite_index, (int8_t)flag, value != 0);
}

API(int32_t, mget, int32_t x, int32_t y)
{
    CORE; TIC;
    return core->api.mget(tic, x, y);
}

API(void, mset, int32_t x, int32_t y, int32_t value)
{
    CORE; TIC;
    core->api.mset(tic, x, y, (u8)value);
}

API(int32_t, peek, int32_t address, int32_t bits)
{
    CORE; TIC;
    return core->api.peek(tic, address, (int8_t)bits);
}

API(int32_t, peek4, int32_t address)
{
    CORE; TIC;
    return core->api.peek4(tic, address);
}

API(int32_t, peek2, int32_t address)
{
    CORE; TIC;
    return core->api.peek2(tic, address);
}

API(int32_t, peek1, int32_t address)
{
    CORE; TIC;
    return core->api.peek1(tic, address);
}

API(void, poke, int32_t address, int32_t value, int32_t bits)
{
    CORE; TIC;
    core->api.poke(tic, address, (int8_t)value, (int8_t)bits);
}

API(void, poke4, int32_t address, int32_t value)
{
    CORE; TIC;
    core->api.poke4(tic, address, (int8_t)value);
}

API(void, poke2, int32_t address, int32_t value)
{
    CORE; TIC;
    core->api.poke2(tic, address, (int8_t)value);
}

API(void, poke1, int32_t address, int32_t value)
{
    // the wasm3 build links this as a no-op too
    (void)address;
    (void)value;
}

API(uint32_t, pmem, int32_t address, int64_t value)
{
    CORE; TIC;
    // -1 reads, anything else writes
    bool writeToStorage = value != -1;

    if(address < 0 || address >= (s32)TIC_PERSISTENT_SIZE)
        return 0;

    return core->api.pmem(tic, address, (u32)value, writeToStorage);
}

API(int32_t, pix, int32_t x, int32_t y, int32_t color)
{
    CORE; TIC;
    int8_t c = (int8_t)color;
    return (u8)core->api.pix(tic, x, y, c, c < 0);
}

API(void, spr, int32_t index, int32_t x, int32_t y, uint32_t trans_colors, int32_t colorCount,
    int32_t scale, int32_t flip, int32_t rotate, int32_t w, int32_t h)
{
    CORE; TIC;
    u8* colors = (u8*)(uintptr_t)trans_colors;
    int8_t count = trans_colors ? (int8_t)colorCount : 0;

    if(scale == -1) scale = 1;
    if(flip == -1) flip = 0;
    if(rotate == -1) rotate = 0;
    if(w == -1) w = 1;
    if(h == -1) h = 1;

    core->api.spr(tic, index, x, y, w, h, colors, count, scale, flip, rotate);
}

API(void, clip, int32_t x, int32_t y, int32_t w, int32_t h)
{
    CORE; TIC;
    if(x == -1) x = 0;
    if(y == -1) y = 0;
    if(w == -1) w = TIC80_WIDTH;
    if(h == -1) h = TIC80_HEIGHT;

    core->api.clip(tic, x, y, w, h);
}

// what the cart passes to map() to remap tiles
struct MapData
{
    int32_t func_index;
    uint32_t user_data;
    uint32_t res_ptr;
};

struct RemapInfo
{
    struct MapData* map_data;
    tic_core* core;
};

static void wasmRemap(void* data, s32 x, s32 y, RemapResult* result)
{
    if(data == NULL)
        return;

    struct RemapInfo* info = (struct RemapInfo*)data;
    RemapResult* cartResult = (RemapResult*)(uintptr_t)info->map_data->res_ptr;

    *cartResult = *result;

    if(tic_wasm_js_table_call(info->map_data->func_index, (int)info->map_data->user_data, x, y,
           (int)info->map_data->res_ptr))
    {
        char err[256];
        tic_wasm_js_error(err, sizeof err);
        info->core->data->error(info->core->data->data, err);
        return;
    }

    *result = *cartResult;
}

API(void, map, int32_t x, int32_t y, int32_t w, int32_t h, int32_t sx, int32_t sy,
    uint32_t trans_colors, int32_t colorCount, int32_t scale, int32_t map_data_ptr)
{
    CORE; TIC;
    u8* colors = (u8*)(uintptr_t)trans_colors;
    int8_t count = trans_colors ? (int8_t)colorCount : 0;

    struct RemapInfo info = {.core = core};

    // an offset that does not land on a map leaves the call without a remapper
    struct MapData* map_data = map_data_ptr > 0 ? (struct MapData*)(uintptr_t)map_data_ptr : NULL;
    info.map_data = map_data;

    if(x == -1) x = 0;
    if(y == -1) y = 0;
    if(w == -1) w = 30;
    if(h == -1) h = 17;
    if((int8_t)scale == -1) scale = 1;

    core->api.map(tic, x, y, w, h, sx, sy, colors, count, (int8_t)scale,
        map_data ? &wasmRemap : NULL, map_data ? &info : NULL);
}

API(int32_t, print, uint32_t text, int32_t x, int32_t y, int32_t color, int32_t fixed, int32_t scale, int32_t alt)
{
    CORE; TIC;
    if((int8_t)scale == 0)
        return 0;

    return core->api.print(tic, (const char*)(uintptr_t)text, x, y, (int8_t)color, (int8_t)fixed, (int8_t)scale, (int8_t)alt);
}

API(int32_t, font, uint32_t text, int32_t x, int32_t y, uint32_t trans_colors, int32_t trans_count,
    int32_t char_width, int32_t char_height, int32_t fixed, int32_t scale, int32_t alt)
{
    CORE; TIC;
    u8* colors = (u8*)(uintptr_t)trans_colors;
    int8_t count = trans_colors ? (int8_t)trans_count : 0;
    int8_t cw = (int8_t)char_width, ch = (int8_t)char_height, sc = (int8_t)scale;

    if(sc == -1) sc = 1;
    if(cw == -1) cw = TIC_SPRITESIZE;
    if(ch == -1) ch = TIC_SPRITESIZE;

    if(sc == 0)
        return 0;

    return core->api.font(tic, (const char*)(uintptr_t)text, x, y, colors, count, cw, ch, (fixed & 0xff) != 0, sc, (alt & 0xff) != 0);
}

API(void, sfx, int32_t sfx_id, int32_t note, int32_t octave, int32_t duration, int32_t channel,
    int32_t volumeLeft, int32_t volumeRight, int32_t speed)
{
    CORE; TIC;
    if(channel >= 0 && channel < TIC_SOUND_CHANNELS)
        core->api.sfx(tic, sfx_id, note, octave, duration, channel, volumeLeft & 0xf, volumeRight & 0xf, speed);
}

API(void, music, int32_t track, int32_t frame, int32_t row, int32_t loop, int32_t sustain, int32_t tempo, int32_t speed)
{
    CORE; TIC;
    if(track > MUSIC_TRACKS - 1)
    {
        apiError("invalid music track index");
        return;
    }

    core->api.music(tic, track, frame, row, (loop & 0xff) != 0, (sustain & 0xff) != 0, tempo, speed);
}

API(void, memset, int32_t address, int32_t value, int32_t length)
{
    CORE; TIC;
    core->api.memset(tic, address, (u8)value, length);
}

API(void, memcpy, int32_t dest, int32_t src, int32_t length)
{
    CORE; TIC;
    core->api.memcpy(tic, dest, src, length);
}

API(void, exit)
{
    CORE; TIC;
    core->api.exit(tic);
}

API(void, sync, int32_t mask, int32_t bank, int32_t tocart)
{
    CORE; TIC;
    int8_t b = (int8_t)bank;
    int8_t t = (int8_t)tocart;

    if(mask == -1) mask = 0;
    if(b == -1) b = 0;

    bool toCart = !(t == -1 || t == 0);

    if(b >= 0 && b < TIC_BANKS)
        core->api.sync(tic, mask, b, toCart);
}

API(float, time)
{
    CORE; TIC;
    return (float)core->api.time(tic);
}

API(uint32_t, tstamp)
{
    CORE; TIC;
    return core->api.tstamp(tic);
}

API(void, trace, uint32_t text, int32_t color)
{
    CORE; TIC;
    int8_t c = (int8_t)color;
    core->api.trace(tic, (const char*)(uintptr_t)text, c == -1 ? 15 : c);
}

API(int32_t, vbank, int32_t bank)
{
    CORE; TIC;
    return (uint8_t)core->api.vbank(tic, (int8_t)bank);
}

API(void, mouse, uint32_t ptr)
{
    CORE; TIC;
    struct Mouse
    {
        int16_t x;
        int16_t y;
        int8_t scrollx;
        int8_t scrolly;
        bool left;
        bool middle;
        bool right;
    };

    struct Mouse* data = (struct Mouse*)(uintptr_t)ptr;
    const tic80_mouse* mouse = &tic->ram->input.mouse;
    tic_point pos = core->api.mouse(tic);

    data->x = (int16_t)pos.x;
    data->y = (int16_t)pos.y;
    data->left = (bool)mouse->left;
    data->middle = (bool)mouse->middle;
    data->right = (bool)mouse->right;
    data->scrollx = (int8_t)mouse->scrollx;
    data->scrolly = (int8_t)mouse->scrolly;
}

// ------------------------------------------------------------- script ------

// A pointer the compiler cannot prove is NULL: the console RAM lives at
// address 0 of the shared memory, which is a valid place for it here (the
// player is built with -fno-delete-null-pointer-checks).
static tic_ram* volatile cartRam = (tic_ram*)0;

static void closeWasm(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;

    if(core->currentVM)
    {
        // a cart loading, or just loaded, writes into its RAM before the
        // next VM is up; hand that RAM back to the common area on the way out
        memcpy(core->memory.base_ram, (const void*)cartRam, TIC_RAM_SIZE);

        tic_wasm_js_close();
        wasmShared.state = StateNone;
        wasmShared.bootWanted = false;
        wasmShared.core = NULL;

        core->currentVM = NULL;
        core->memory.ram = NULL;
    }
}

static bool initWasm(tic_mem* tic, const char* code)
{
    (void)code;

    tic_core* core = (tic_core*)tic;

    if(tic->cart.binary.size == 0 && !tic_wasm_js_external())
    {
        core->data->error(core->data->data, "Error: WASM cart has no binary.");
        return false;
    }

    wasmShared.core = core;
    wasmShared.state = StatePending;
    wasmShared.bootWanted = false;

    // a fresh cart region, the console RAM carried over into its first 96K
    u8* region = (u8*)cartRam;
    memset(region, 0, WASM_SHARED_REGION);
    memcpy(region, core->memory.ram, TIC_RAM_SIZE);

    core->memory.ram = cartRam;
    core->currentVM = &wasmShared;

    tic_wasm_js_load(tic->cart.binary.data, tic->cart.binary.size);

    return true;
}

static void failWasm(tic_core* core)
{
    char err[512];
    tic_wasm_js_error(err, sizeof err);
    wasmShared.state = StateFailed;
    core->data->error(core->data->data, err);
}

static void reportCall(tic_core* core, int failed)
{
    if(failed)
    {
        char err[512];
        tic_wasm_js_error(err, sizeof err);
        core->data->error(core->data->data, err);
    }
}

// true once the cart is running; picks up the compile finishing between frames
static bool wasmReady(tic_core* core)
{
    if(wasmShared.state == StatePending)
    {
        int state = tic_wasm_js_state();

        if(state < 0)
        {
            failWasm(core);
        }
        else if(state == 2)
        {
            wasmShared.state = StateReady;

#if defined(BUILD_RENDER_CACHE)
            int has = tic_wasm_js_has();
            core->state.has_scn = (has & (1 << SlotSCN)) != 0;
            core->state.has_bdr = (has & (1 << SlotBDR)) != 0;
#endif

            if(wasmShared.bootWanted)
            {
                wasmShared.bootWanted = false;
                reportCall(core, tic_wasm_js_call(SlotBOOT, 0));
            }
        }
    }

    return wasmShared.state == StateReady;
}

static void callWasmTick(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;

    if(core->currentVM && wasmReady(core))
        reportCall(core, tic_wasm_js_call(SlotTIC, 0));
}

static void callWasmBoot(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;

#if defined(BUILD_RENDER_CACHE)
    // not known until the module is compiled: assume both, the safe side
    core->state.has_scn = true;
    core->state.has_bdr = true;
#endif

    if(!core->currentVM)
        return;

    // the cart is still compiling: BOOT runs as soon as it is up
    wasmShared.bootWanted = true;
    wasmReady(core);
}

static void callWasmIntFunc(tic_mem* tic, int slot, s32 value)
{
    tic_core* core = (tic_core*)tic;

    if(core->currentVM && wasmShared.state == StateReady)
        reportCall(core, tic_wasm_js_call(slot, value));
}

static void callWasmScanline(tic_mem* tic, s32 row, void* data)
{
    (void)data;
    callWasmIntFunc(tic, SlotSCN, row);
}

static void callWasmBorder(tic_mem* tic, s32 row, void* data)
{
    (void)data;
    callWasmIntFunc(tic, SlotBDR, row);
}

static void callWasmMenu(tic_mem* tic, s32 index, void* data)
{
    (void)data;
    callWasmIntFunc(tic, SlotMENU, index);
}

static inline bool isalnum_(char c)
{
    return isalnum((u8)c) || c == '_';
}

static const tic_outline_item* getWasmOutline(const char* code, s32* size)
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

void evalWasm(tic_mem* tic, const char* code)
{
    (void)code;
    (void)tic;
    printf("TODO: Wasm eval not yet implemented\n.");
}

static const u8 DemoRom[] =
    {
#include "../build/assets/wasmdemo.tic.dat"
};

static const u8 MarkRom[] =
    {
#include "../build/assets/wasmmark.tic.dat"
};

TIC_EXPORT const tic_script EXPORT_SCRIPT(Wasm) =
    {
        .id = 17,
        .name = "wasm",
        .fileExtension = ".wasmp",
        .projectComment = "--",
        {
            .init = initWasm,
            .close = closeWasm,
            .tick = callWasmTick,
            .boot = callWasmBoot,

            .callback =
                {
                    .scanline = callWasmScanline,
                    .border = callWasmBorder,
                    .menu = callWasmMenu,
                },
        },

        .getOutline = getWasmOutline,
        .eval = evalWasm,

        .blockCommentStart = "(;",
        .blockCommentEnd = ";)",
        .blockCommentStart2 = NULL,
        .blockCommentEnd2 = NULL,
        .blockStringStart = "**",
        .blockStringEnd = "**",
        .singleComment = "--",

        .keywords = NULL,
        .keywordsCount = 0,
        .useBinarySection = true,

        .demo = {DemoRom, sizeof DemoRom, NULL},
        .mark = {MarkRom, sizeof MarkRom, "wasmmark.tic"},
};

#if !defined(TIC_RUNTIME_STATIC)

#include "../../build/runtime_versions.h"
TIC_EXPORT const char* SCRIPT_RUNTIME_VERSION = TIC_RUNTIME_VERSION_WASM;

#endif
