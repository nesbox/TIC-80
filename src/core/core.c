// MIT License

// Copyright (c) 2020 Vadim Grigoruk @nesbox // grigoruk@gmail.com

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

#include "fftdata.h"
#include "../ext/fft.h"
#include "../ext/vqt.h"

#include "api.h"
#include "core.h"
#if defined(BUILD_RENDER_CACHE)
#include "draw_cache.h"
#endif
#include "tilesheet.h"

#include <assert.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <stddef.h>
#include <time.h>

#include "tic_assert.h"

#ifdef __3DS__
#include <3ds.h>
#endif

#include "blip_buf.h"

static_assert(TIC_BANK_BITS == 3, "tic_bank_bits");
static_assert(sizeof(tic_map) < 1024 * 32, "tic_map");
static_assert(sizeof(tic_rgb) == 3, "tic_rgb");
static_assert(sizeof(tic_palette) == 48, "tic_palette");
static_assert(sizeof(((tic_vram*)0)->vars) == 4, "tic_vram vars");
static_assert(sizeof(tic_vram) == TIC_VRAM_SIZE, "tic_vram");
static_assert(sizeof(tic_ram) == TIC_RAM_SIZE, "tic_ram");
static_assert(offsetof(tic_ram, font) == 0x14604, "tic_ram font");
static_assert(offsetof(tic_ram, mapping) == 0x14E04, "tic_ram mapping");
static_assert(offsetof(tic_ram, pcm) == 0x14E24, "tic_ram pcm");
static_assert(offsetof(tic_ram, fontAlt) == 0x14EA4, "tic_ram fontAlt");
static_assert(sizeof(tic_font_data) == 2048, "tic_font_data");

u8 tic_api_peek(tic_mem* memory, s32 address, s32 bits)
{
    if(address < 0)
        return 0;

    const u8* ram = (u8*)memory->ram;
    enum
    {
        RamBits = sizeof(tic_ram) * BITS_IN_BYTE
    };

    switch(bits)
    {
        case 1:
            if(address < RamBits / 1) return tic_tool_peek1(ram, address);
            // fall through - the address may still fit a narrower read
        case 2:
            if(address < RamBits / 2) return tic_tool_peek2(ram, address);
            // fall through
        case 4:
            if(address < RamBits / 4) return tic_tool_peek4(ram, address);
            // fall through
        case 8:
            if(address < RamBits / 8) return ram[address];
    }

    return 0;
}

void tic_api_poke(tic_mem* memory, s32 address, u8 value, s32 bits)
{
    if(address < 0)
        return;

    u8* ram = (u8*)memory->ram;
    enum
    {
        RamBits = sizeof(tic_ram) * BITS_IN_BYTE
    };

    switch(bits)
    {
        case 1:
            if(address < RamBits / 1) tic_tool_poke1(ram, address, value);
            break;
        case 2:
            if(address < RamBits / 2) tic_tool_poke2(ram, address, value);
            break;
        case 4:
            if(address < RamBits / 4) tic_tool_poke4(ram, address, value);
            break;
        case 8:
            if(address < RamBits / 8) ram[address] = value;
            break;
    }
}

u8 tic_api_peek4(tic_mem* memory, s32 address)
{
    return tic_api_peek(memory, address, 4);
}

u8 tic_api_peek1(tic_mem* memory, s32 address)
{
    return tic_api_peek(memory, address, 1);
}

void tic_api_poke1(tic_mem* memory, s32 address, u8 value)
{
    tic_api_poke(memory, address, value, 1);
}

u8 tic_api_peek2(tic_mem* memory, s32 address)
{
    return tic_api_peek(memory, address, 2);
}

void tic_api_poke2(tic_mem* memory, s32 address, u8 value)
{
    tic_api_poke(memory, address, value, 2);
}

void tic_api_poke4(tic_mem* memory, s32 address, u8 value)
{
    tic_api_poke(memory, address, value, 4);
}

void tic_api_memcpy(tic_mem* memory, s32 dst, s32 src, s32 size)
{
    s32 bound = sizeof(tic_ram) - size;

    if(size >= 0 && size <= (s32)sizeof(tic_ram) && dst >= 0 && src >= 0 && dst <= bound && src <= bound)
    {
        u8* base = (u8*)memory->ram;
        memmove(base + dst, base + src, size);
    }
}

void tic_api_memset(tic_mem* memory, s32 dst, u8 val, s32 size)
{
    s32 bound = sizeof(tic_ram) - size;

    if(size >= 0 && size <= (s32)sizeof(tic_ram) && dst >= 0 && dst <= bound)
    {
        u8* base = (u8*)memory->ram;
        memset(base + dst, val, size);
    }
}

void tic_api_trace(tic_mem* memory, const char* text, u8 color)
{
    tic_core* core = (tic_core*)memory;
    core->data->trace(core->data->data, text ? text : "nil", color);
}

u32 tic_api_pmem(tic_mem* tic, s32 index, u32 value, bool set)
{
    u32 old = tic->ram->persistent.data[index];

    if(set)
        tic->ram->persistent.data[index] = value;

    return old;
}

void tic_api_exit(tic_mem* tic)
{
    tic_core* core = (tic_core*)tic;
    core->data->exit(core->data->data);
}

static inline void sync(void* dst, void* src, s32 size, bool rev)
{
    if(rev)
        SWAP(dst, src, void*);

    memcpy(dst, src, size);
}

static inline tic_vram* vbank0(tic_core* core)
{
    return core->state.vbank.id ? &core->state.vbank.mem : &core->memory.ram->vram;
}

static inline tic_vram* vbank1(tic_core* core)
{
    return core->state.vbank.id ? &core->memory.ram->vram : &core->state.vbank.mem;
}

void tic_api_sync(tic_mem* tic, u32 mask, s32 bank, bool toCart)
{
    tic_core* core = (tic_core*)tic;

    static const struct
    {
        s32 bank;
        s32 ram;
        s32 size;
        u8 mask;
    } Sections[] =
        {
#define TIC_SYNC_DEF(CART, RAM, ...) {offsetof(tic_bank, CART), offsetof(tic_ram, RAM), sizeof(tic_##CART), tic_sync_##CART},
            TIC_SYNC_LIST(TIC_SYNC_DEF)
#undef TIC_SYNC_DEF
        };

    enum
    {
        Count = COUNT_OF(Sections),
        Mask = (1 << Count) - 1
    };

    if(mask == 0) mask = Mask;

    mask &= ~core->state.synced & Mask;

    assert(bank >= 0 && bank < TIC_BANKS);

    for(s32 i = 0; i < Count; i++)
    {
        u32 sectionMask = Sections[i].mask;
        if(mask & sectionMask)
        {
            tic_bank* bankPtr = &tic->cart.banks[bank];
            s32 size = Sections[i].size;

            if(sectionMask == tic_sync_palette)
            {
                // palette syncing is a special case where we copy both vbank0 and vbank1 palettes
                sync(vbank0(core)->palette.data, bankPtr->palette.vbank0.data, size, toCart);

                if(!EMPTY(bankPtr->palette.vbank1.data))
                    sync(vbank1(core)->palette.data, bankPtr->palette.vbank1.data, size, toCart);
            }
            else
            {
                sync(tic->ram->data + Sections[i].ram, (u8*)bankPtr + Sections[i].bank, size, toCart);
            }
        }
    }

    core->state.synced |= mask;
}

double tic_api_time(tic_mem* memory)
{
    tic_core* core = (tic_core*)memory;
    return (double)(core->data->counter(core->data->data) - core->data->start) * 1000.0 / core->data->freq(core->data->data);
}

s32 tic_api_tstamp(tic_mem* memory)
{
    (void)memory;
    return (s32)time(NULL);
}

static void updateSaveid(tic_mem* memory)
{
    memset(memory->saveid, 0, sizeof memory->saveid);
    const char* saveid = tic_tool_metatag(memory->cart.code.data, "saveid", NULL);
    if(*saveid)
    {
        strncpy(memory->saveid, saveid, TIC_SAVEID_SIZE - 1);
    }
}

static void soundClear(tic_mem* memory)
{
    tic_core* core = (tic_core*)memory;

    for(s32 i = 0; i < TIC_SOUND_CHANNELS; i++)
    {
        static const tic_channel_data EmptyChannel =
            {
                .tick = -1,
                .pos = NULL,
                .index = -1,
                .note = 0,
                .volume = {0, 0},
                .speed = 0,
                .duration = -1,
            };

        memcpy(&core->state.music.channels[i], &EmptyChannel, sizeof EmptyChannel);
        memcpy(&core->state.sfx.channels[i], &EmptyChannel, sizeof EmptyChannel);

        memset(core->state.sfx.channels[i].pos = &memory->ram->sfxpos[i], -1, sizeof(tic_sfx_pos));
        memset(core->state.music.channels[i].pos = &core->state.music.sfxpos[i], -1, sizeof(tic_sfx_pos));
    }

    memset(&memory->ram->registers, 0, sizeof memory->ram->registers);
    memset(&memory->ram->pcm, 0, sizeof memory->ram->pcm);
    memset(memory->product.samples.buffer, 0, memory->product.samples.count * TIC80_SAMPLESIZE);

    tic_api_music(memory, -1, 0, 0, false, false, -1, -1);
}

static void resetVbank(tic_mem* memory)
{
    ZEROMEM(memory->ram->vram.vars);

    static const u8 DefaultMapping[] = {0x10, 0x32, 0x54, 0x76, 0x98, 0xba, 0xdc, 0xfe};
    memcpy(memory->ram->vram.mapping, DefaultMapping, sizeof DefaultMapping);
    memory->ram->vram.palette = memory->cart.bank0.palette.vbank0;
    memory->ram->vram.blit.segment = TIC_DEFAULT_BLIT_MODE;
}

static void font2ram(tic_mem* memory)
{
    memory->ram->font =
        (tic_font_data){
            .data =
                {
#include "font.inl"
                },
            {{
                .width = TIC_FONT_WIDTH,
                .height = TIC_FONT_HEIGHT,
            }}};

    memory->ram->fontAlt =
        (tic_font_data){
            .data =
                {
#include "altfont.inl"
                },
            {{
                .width = TIC_ALTFONT_WIDTH,
                .height = TIC_FONT_HEIGHT,
            }}};
}

void tic_api_reset(tic_mem* memory)
{
    tic_core* core = (tic_core*)memory;
    core->resets++;

    // keyboard state is critical and must be preserved across API resets.
    // Often `tic_api_reset` is called to effect transitions between modes
    // yet we still need to know when the key WAS pressed after the
    // transition - to prevent it from counting as a second keypress.
    //
    // So why presev `now` not `previous`?  this is most often called in
    // the middle of a tick... so we preserve now, which during `tick_end`
    // is copied to previous. This duplicates the prior behavior of
    // `ram.input.keyboard` (which existing outside `state`).
    u32 kb_now = core->state.keyboard.now.data;
    u32 gp_now = core->state.gamepads.now.data;
    ZEROMEM(core->state);
    core->state.keyboard.now.data = kb_now;
    core->state.gamepads.now.data = gp_now;
    tic_api_clip(memory, 0, 0, TIC80_WIDTH, TIC80_HEIGHT);

    resetVbank(memory);

    VBANK(memory, 1)
    {
        resetVbank(memory);
    }

    memory->ram->vram.vars.cursor.sprite = tic_cursor_arrow;
    memory->ram->vram.vars.cursor.system = true;
    memory->ram->input.mouse.relative = 0;

#if defined(BUILD_RENDER_CACHE)
    core->saved_vram.valid = false;
    core->screen_dirty = true;
#endif

    soundClear(memory);
    updateSaveid(memory);
    font2ram(memory);
}

static void cart2ram(tic_mem* memory)
{
    font2ram(memory);

    enum
    {
#define TIC_SYNC_DEF(NAME, _, INDEX) sync_##NAME = INDEX,
        TIC_SYNC_LIST(TIC_SYNC_DEF)
#undef TIC_SYNC_DEF
            count,
        all = (1 << count) - 1,
        noscreen = BITCLEAR(all, sync_screen)
    };

    // don't sync empty screen
    tic_api_sync(memory, EMPTY(memory->cart.bank0.screen.data) ? noscreen : all, 0, false);
}

static void tic_close_current_vm(tic_core* core)
{
    // close previous VM if any
    if(core->currentVM)
    {
        // printf("Closing VM of %s, %d\n", core->currentScript->name, core->currentVM);
        core->currentScript->close((tic_mem*)core);
        core->currentVM = NULL;
    }
    if(core->memory.ram == NULL)
    {
        core->memory.ram = core->memory.base_ram;
    }
}

static bool tic_init_vm(tic_core* core, const char* code, const tic_script* config)
{
    tic_close_current_vm(core);
    // set current script config and init
    core->currentScript = config;

    bool done = config->init((tic_mem*)core, code);
    if(!done)
    {
        // if it couldn't init, make sure the VM is not left dirty by the implementation
        core->currentVM = NULL;
    }

    return done;
}

s32 tic_api_vbank(tic_mem* tic, s32 bank)
{
    tic_core* core = (tic_core*)tic;

    s32 prev = core->state.vbank.id;

    switch(bank)
    {
        case 0:
        case 1:
            if(core->state.vbank.id != bank)
            {
                SWAP(tic->ram->vram, core->state.vbank.mem, tic_vram);
                core->state.vbank.id = bank;
            }
    }

    return prev;
}

// The script bindings report a BOOT error through the host's callback; the
// boot call watches it so TIC never runs on top of a failed BOOT.
static struct
{
    ErrorOutput error;
    bool failed;
} BootError;

static void onBootError(void* data, const char* info)
{
    BootError.failed = true;
    BootError.error(data, info);
}

void tic_core_tick(tic_mem* tic, tic_tick_data* data)
{
    tic_core* core = (tic_core*)tic;

    core->data = data;

    if(core->state.failed)
        return;

#ifndef TIC80_FFT_UNSUPPORTED
    if(fftEnabled)
    {
        FFT_GetFFT(fftData);
        VQT_ProcessAudio();
    }
#endif
    if(!core->state.initialized)
    {
        const char* code = tic->cart.code.data;

        bool done = false;
        const tic_script* config = tic_get_script(tic);

        if(config && strlen(code))
        {
            cart2ram(tic);

            core->state.synced = 0;
            tic->input.data = 0;

            if(strcmp(tic_tool_metatag(code, "input", config->singleComment), "mouse") == 0)
                tic->input.mouse = 1;
            else if(strcmp(tic_tool_metatag(code, "input", config->singleComment), "gamepad") == 0)
                tic->input.gamepad = 1;
            else if(strcmp(tic_tool_metatag(code, "input", config->singleComment), "keyboard") == 0)
                tic->input.keyboard = 1;
            else
                tic->input.data = (u8)-1; // default is all enabled

            data->start = data->counter(core->data->data);

            if(config->useBinarySection)
                code = tic->cart.binary.data;

            done = tic_init_vm(core, code, config);
        }
        else
        {
            core->data->error(core->data->data, "the code is empty");
        }

        if(done)
        {
            const u32 resets = core->resets;

            BootError.error = data->error;
            BootError.failed = false;
            data->error = onBootError;

            config->boot(tic);

            data->error = BootError.error;

            // The host may reset the core from its error callback: that state
            // is the host's, not ours to overwrite.
            if(core->resets != resets)
                return;

            if(BootError.failed)
            {
                // The error is reported and the runtime stays uninitialized:
                // the blit's callbacks are not reached and TIC never runs.
                core->state.failed = true;
                return;
            }

            core->state.tick = config->tick;
            core->state.callback = config->callback;
            core->state.initialized = true;
        }
        else
            return;
    }

    core->state.tick(tic);
}

bool tic_core_script_ready(tic_mem* memory)
{
    return ((tic_core*)memory)->currentVM != NULL;
}

void tic_core_pause(tic_mem* memory)
{
    tic_core* core = (tic_core*)memory;

    memcpy(&core->pause.state, &core->state, sizeof(tic_core_state_data));
    memcpy(&core->pause.ram, memory->ram, sizeof(tic_ram));
    core->pause.input = memory->input.data;

    if(core->data)
    {
        core->pause.time.start = core->data->start;
        core->pause.time.paused = core->data->counter(core->data->data);
    }
}

void tic_core_resume(tic_mem* memory)
{
    tic_core* core = (tic_core*)memory;

    if(core->data)
    {
        memcpy(&core->state, &core->pause.state, sizeof(tic_core_state_data));
        memcpy(memory->ram, &core->pause.ram, sizeof(tic_ram));
        core->data->start = core->pause.time.start + core->data->counter(core->data->data) - core->pause.time.paused;
        memory->input.data = core->pause.input;
    }
    else
    {
        tic_api_reset(memory);
    }
}

void tic_core_close(tic_mem* memory)
{
    tic_core* core = (tic_core*)memory;

    core->state.initialized = false;

    tic_close_current_vm(core);

    blip_delete(core->blip.left);
    blip_delete(core->blip.right);

#ifdef __3DS__
    linearFree(memory->product.screen);
#else
    free(memory->product.screen);
#endif
    free(memory->product.samples.buffer);
#if defined(BUILD_RENDER_CACHE)
    tic_core_draw_cache_free(core);
#endif

    free(core);
}

void tic_core_tick_start(tic_mem* memory)
{
    tic_core* core = (tic_core*)memory;
#if defined(BUILD_RENDER_CACHE)
    tic_core_draw_cache_start(core);
#endif
    tic_core_sound_tick_start(memory);
    tic_core_tick_io(memory);

    // SECURITY: preserve the system keyboard/game controller input state
    // (and restore it post-tick, see below) to prevent user cartridges
    // from being able to corrupt and take control of the inputs in
    // nefarious ways.
    //
    // Related: https://github.com/nesbox/TIC-80/issues/1785
    core->state.keyboard.now.data = core->memory.ram->input.keyboard.data;
    core->state.gamepads.now.data = core->memory.ram->input.gamepads.data;

    core->state.synced = 0;
}

void tic_core_tick_end(tic_mem* memory)
{
    tic_core* core = (tic_core*)memory;
    tic80_input* input = &core->memory.ram->input;

    core->state.gamepads.previous.data = input->gamepads.data;
    // SECURITY: we do not use `memory.ram.input` here because it is
    // untrustworthy since the cartridge could have modified it to
    // inject artificial keyboard/gamepad events.
    core->state.keyboard.previous.data = core->state.keyboard.now.data;
    core->state.gamepads.previous.data = core->state.gamepads.now.data;

    tic_core_sound_tick_end(memory);
#if defined(BUILD_RENDER_CACHE)
    tic_core_draw_cache_end(core);
#endif
}

// copied from SDL2
static inline void memset4(void* dst, u32 val, u32 dwords)
{
#if defined(__GNUC__) && defined(i386)
    s32 u0, u1, u2;
    __asm__ __volatile__(
        "cld \n\t"
        "rep ; stosl \n\t"
        : "=&D"(u0), "=&a"(u1), "=&c"(u2)
        : "0"(dst), "1"(val), "2"(dwords)
        : "memory");
#else
    u32 _n = (dwords + 3) / 4;
    u32* _p = (u32*)dst;
    u32 _val = (val);
    if(dwords == 0)
        return;
    switch(dwords % 4)
    {
        case 0:
            do
            {
                *_p++ = _val;
                    // fall through - Duff's device
                case 3:
                    *_p++ = _val;
                    // fall through
                case 2:
                    *_p++ = _val;
                    // fall through
                case 1: *_p++ = _val;
            } while(--_n);
    }
#endif
}

static inline void updpal(tic_mem* tic, tic_blitpal* pal0, tic_blitpal* pal1)
{
    tic_core* core = (tic_core*)tic;
    *pal0 = tic_tool_palette_blit(&vbank0(core)->palette, core->screen_format);
    *pal1 = tic_tool_palette_blit(&vbank1(core)->palette, core->screen_format);
}

// Returns true when the callbacks changed a palette: the converted colors
// and the byte-pair tables are stale then.
static inline bool updbdr(tic_mem* tic, s32 row, u32* ptr, tic_blit_callback clb, tic_blitpal* pal0, tic_blitpal* pal1,
                          tic_palette* src0, tic_palette* src1)
{
    tic_core* core = (tic_core*)tic;

    if(clb.border) clb.border(tic, row, clb.data);

    if(clb.scanline)
    {
        if(row == 0)
            clb.scanline(tic, 0, clb.data);
        else if(row > TIC80_MARGIN_TOP && row < (TIC80_HEIGHT + TIC80_MARGIN_TOP))
            clb.scanline(tic, row - TIC80_MARGIN_TOP, clb.data);
    }

    bool changed = false;

    if(clb.border || clb.scanline)
    {
        if(memcmp(&vbank0(core)->palette, src0, sizeof(tic_palette)) != 0 ||
           memcmp(&vbank1(core)->palette, src1, sizeof(tic_palette)) != 0)
        {
            updpal(tic, pal0, pal1);
            *src0 = vbank0(core)->palette;
            *src1 = vbank1(core)->palette;
            changed = true;
        }
    }

    memset4(ptr, pal0->data[vbank0(core)->vars.border], TIC80_FULLWIDTH);

    return changed;
}

static inline bool rowIsClear(const u8* src, u8 clearPair)
{
    enum
    {
        Words = TIC80_WIDTH / 2 / sizeof(u64)
    };
    const u64 want = 0x0101010101010101ull * clearPair;

    for(s32 i = 0; i < Words; i++)
    {
        u64 word;
        memcpy(&word, src + i * sizeof(word), sizeof(word));

        if(word != want) return false;
    }

    return true;
}

// No nibble of the row equals the clear color: the layer is fully opaque.
static inline bool rowHasNoClear(const u8* src, u8 clear)
{
    enum
    {
        Words = TIC80_WIDTH / 2 / sizeof(u64)
    };
    const u64 pattern = 0x1111111111111111ull * clear;
    const u64 ones = 0x1111111111111111ull;
    const u64 high = 0x8888888888888888ull;

    for(s32 i = 0; i < Words; i++)
    {
        u64 word;
        memcpy(&word, src + i * sizeof(word), sizeof(word));
        const u64 x = word ^ pattern;

        if((x - ones) & ~x & high) return false;
    }

    return true;
}

static inline void buildPairs(u64* pairs, const tic_blitpal* pal)
{
    for(s32 i = 0; i < 0x100; i++)
        pairs[i] = pal->data[i & 0x0f] | (u64)pal->data[i >> 4] << 32;
}

static inline void storePair(u32* dst, u64 pair)
{
#if RETRO_IS_BIG_ENDIAN
    dst[0] = (u32)pair;
    dst[1] = (u32)(pair >> 32);
#else
    memcpy(dst, &pair, sizeof(pair));
#endif
}

static inline u32* blitPairByte(const u8* src0, const u8* src1, s32 i, u32* dst, const u32* colors0,
                                const u32* colors1, const u64* pairs0, const u64* pairs1, u8 clear, u8 clearPair)
{
    const u8 b1 = src1[i];

    if((b1 & 0x0f) != clear && (b1 >> 4) != clear)
    {
        storePair(dst, pairs1[b1]);
        return dst + 2;
    }

    if(b1 == clearPair)
    {
        storePair(dst, pairs0[src0[i]]);
        return dst + 2;
    }

    const u8 b0 = src0[i];
    *dst++ = (b1 & 0x0f) != clear ? colors1[b1 & 0x0f] : colors0[b0 & 0x0f];
    *dst++ = (b1 >> 4) != clear ? colors1[b1 >> 4] : colors0[b0 >> 4];

    return dst;
}

// Compose a 240-pixel row from two 120-byte source rows; two pixels share a
// source byte, so classify the byte once and expand it.
static inline void blitPairs(const u8* src0, const u8* src1, u32* dst, const tic_blitpal* pal0, const tic_blitpal* pal1,
                             u8 clear, const u64* pairs0, const u64* pairs1)
{
    const u8 clearPair = clear | clear << 4;

    // The whole layer1 row may be the clear color; then layer0 expands alone.
    if(rowIsClear(src1, clearPair))
    {
        if(pairs0)
        {
            for(s32 i = 0; i < TIC80_WIDTH / 2; i += 4)
            {
                storePair(dst, pairs0[src0[i]]);
                storePair(dst + 2, pairs0[src0[i + 1]]);
                storePair(dst + 4, pairs0[src0[i + 2]]);
                storePair(dst + 6, pairs0[src0[i + 3]]);
                dst += 8;
            }
        }
        else
        {
            const u32* colors0 = pal0->data;

            for(s32 i = 0; i < TIC80_WIDTH / 2; i++)
            {
                const u8 b0 = src0[i];
                *dst++ = colors0[b0 & 0x0f];
                *dst++ = colors0[b0 >> 4];
            }
        }

        return;
    }

    if(rowHasNoClear(src1, clear))
    {
        if(pairs1)
        {
            for(s32 i = 0; i < TIC80_WIDTH / 2; i += 4)
            {
                storePair(dst, pairs1[src1[i]]);
                storePair(dst + 2, pairs1[src1[i + 1]]);
                storePair(dst + 4, pairs1[src1[i + 2]]);
                storePair(dst + 6, pairs1[src1[i + 3]]);
                dst += 8;
            }
        }
        else
        {
            const u32* colors1 = pal1->data;

            for(s32 i = 0; i < TIC80_WIDTH / 2; i++)
            {
                const u8 b1 = src1[i];
                *dst++ = colors1[b1 & 0x0f];
                *dst++ = colors1[b1 >> 4];
            }
        }

        return;
    }

    if(pairs0 && pairs1)
    {
        const u32* colors0 = pal0->data;
        const u32* colors1 = pal1->data;

        for(s32 i = 0; i < TIC80_WIDTH / 2; i += 2)
        {
            dst = blitPairByte(src0, src1, i, dst, colors0, colors1, pairs0, pairs1, clear, clearPair);
            dst = blitPairByte(src0, src1, i + 1, dst, colors0, colors1, pairs0, pairs1, clear, clearPair);
        }

        return;
    }

    {
        const u32* colors0 = pal0->data;
        const u32* colors1 = pal1->data;

        for(s32 i = 0; i < TIC80_WIDTH / 2; i++)
        {
            const u8 b1 = src1[i];

            if((b1 & 0x0f) != clear && (b1 >> 4) != clear)
            {
                *dst++ = colors1[b1 & 0x0f];
                *dst++ = colors1[b1 >> 4];
            }
            else if(b1 == clearPair)
            {
                const u8 b0 = src0[i];
                *dst++ = colors0[b0 & 0x0f];
                *dst++ = colors0[b0 >> 4];
            }
            else
            {
                const u8 b0 = src0[i];
                *dst++ = (b1 & 0x0f) != clear ? colors1[b1 & 0x0f] : colors0[b0 & 0x0f];
                *dst++ = (b1 >> 4) != clear ? colors1[b1 >> 4] : colors0[b0 >> 4];
            }
        }
    }
}

static inline void blitRowFlat(const tic_vram* v0, const tic_vram* v1, const tic_blitpal* pal0, const tic_blitpal* pal1,
                               u32* dst, s32 row, const u64* pairs0, const u64* pairs1)
{
    const s32 offset = (row - TIC80_MARGIN_TOP) * (TIC80_WIDTH / 2);

    blitPairs(v0->screen.data + offset, v1->screen.data + offset, dst, pal0, pal1, v1->vars.clear, pairs0, pairs1);
}

// Turn a row into the 120 bytes that start at pixel `pixels`, wrapping at the
// row end; the composition then reads both rows linearly.
static inline void rotateRow(u8* dst, const u8* src, s32 pixels)
{
    enum
    {
        Bytes = TIC80_WIDTH / 2
    };
    const s32 by = pixels / 2;

    if(pixels & 1)
    {
#if RETRO_IS_BIG_ENDIAN
        s32 i = 0;
        for(; i + by + 1 < Bytes; i++)
            dst[i] = (u8)(src[by + i] >> 4 | src[by + i + 1] << 4);

        dst[i++] = (u8)(src[Bytes - 1] >> 4 | src[0] << 4);

        for(s32 j = 0; i < Bytes; i++, j++)
            dst[i] = (u8)(src[j] >> 4 | src[j + 1] << 4);
#else
        // A four-bit shift over the whole cyclic row, a word at a time.
        u8 row[Bytes + sizeof(u64)] = {0};
        memcpy(row, src + by, Bytes - by);
        if(by) memcpy(row + Bytes - by, src, by);
        row[Bytes] = row[0];

        for(s32 i = 0; i < Bytes; i += sizeof(u64))
        {
            u64 curr, next;
            memcpy(&curr, row + i, sizeof(curr));
            memcpy(&next, row + i + sizeof(curr), sizeof(next));
            curr = curr >> 4 | next << 60;
            memcpy(dst + i, &curr, sizeof(curr));
        }
#endif
    }
    else
    {
        memcpy(dst, src + by, Bytes - by);

        if(by) memcpy(dst + Bytes - by, src, by);
    }
}

// The offsets scroll both banks at their own phase: rotate the two source
// rows and compose them like the plain case.
static inline void blitRowOffset(const tic_vram* v0, const tic_vram* v1, const tic_blitpal* pal0, const tic_blitpal* pal1,
                                 u32* dst, s32 row, const u64* pairs0, const u64* pairs1)
{
    enum
    {
        OffsetY = TIC80_HEIGHT - TIC80_MARGIN_TOP,
        Bytes = TIC80_WIDTH / 2
    };
    const s32 row0 = (row + v0->vars.offset.y + OffsetY) % TIC80_HEIGHT;
    const s32 row1 = (row + v1->vars.offset.y + OffsetY) % TIC80_HEIGHT;
    const s32 x0 = (v0->vars.offset.x % TIC80_WIDTH + TIC80_WIDTH) % TIC80_WIDTH;
    const s32 x1 = (v1->vars.offset.x % TIC80_WIDTH + TIC80_WIDTH) % TIC80_WIDTH;
    u8 src0[Bytes], src1[Bytes];

    rotateRow(src0, v0->screen.data + row0 * Bytes, x0);
    rotateRow(src1, v1->screen.data + row1 * Bytes, x1);

    blitPairs(src0, src1, dst, pal0, pal1, v1->vars.clear, pairs0, pairs1);
}

static inline void scanline(tic_mem* memory, s32 row, void* data);
static inline void border(tic_mem* memory, s32 row, void* data);

void tic_core_blit_ex(tic_mem* tic, tic_blit_callback clb)
{
    tic_core* core = (tic_core*)tic;

#if defined(BUILD_RENDER_CACHE)
    bool has_scanline = (clb.scanline == scanline) ? (core->state.initialized && core->state.has_scn) : (clb.scanline != NULL);
    bool has_border = (clb.border == border) ? (core->state.initialized && core->state.has_bdr) : (clb.border != NULL);

    if(!has_scanline && !has_border)
    {
        if(core->saved_vram.valid &&
           core->saved_vram.format == core->screen_format &&
           memcmp(&core->saved_vram.vbank0, vbank0(core), sizeof(tic_vram)) == 0 &&
           memcmp(&core->saved_vram.vbank1, vbank1(core), sizeof(tic_vram)) == 0)
        {
            core->screen_dirty = false;
            return;
        }
    }

    core->screen_dirty = true;
    memcpy(&core->saved_vram.vbank0, vbank0(core), sizeof(tic_vram));
    memcpy(&core->saved_vram.vbank1, vbank1(core), sizeof(tic_vram));
    core->saved_vram.format = core->screen_format;
    core->saved_vram.valid = true;
#endif

    tic_blitpal pal0, pal1;
    updpal(tic, &pal0, &pal1);

    // The palettes the converted colors and the pair tables were built from.
    // A callback that changes them invalidates both.
    tic_palette src0 = vbank0(core)->palette;
    tic_palette src1 = vbank1(core)->palette;

    buildPairs(core->blit_pairs[0], &pal0);
    buildPairs(core->blit_pairs[1], &pal1);
    const u64* pairs0 = core->blit_pairs[0];
    const u64* pairs1 = core->blit_pairs[1];

    s32 row = 0;
    u32* rowPtr = tic->product.screen;

#define UPDBDR() updbdr(tic, row, rowPtr, clb, &pal0, &pal1, &src0, &src1)

    for(; row != TIC80_MARGIN_TOP; ++row, rowPtr += TIC80_FULLWIDTH)
        if(UPDBDR()) pairs0 = pairs1 = NULL;

    for(; row != TIC80_FULLHEIGHT - TIC80_MARGIN_BOTTOM; ++row)
    {
        if(UPDBDR()) pairs0 = pairs1 = NULL;
        rowPtr += TIC80_MARGIN_LEFT;

        // Read the banks after the callbacks: an effect may have swapped them.
        const tic_vram* v0 = vbank0(core);
        const tic_vram* v1 = vbank1(core);

        if(v0->vars.offset.x == 0 && v0->vars.offset.y == 0 && v1->vars.offset.x == 0 && v1->vars.offset.y == 0)
            blitRowFlat(v0, v1, &pal0, &pal1, rowPtr, row, pairs0, pairs1);
        else
            blitRowOffset(v0, v1, &pal0, &pal1, rowPtr, row, pairs0, pairs1);

        rowPtr += TIC80_WIDTH + TIC80_MARGIN_RIGHT;
    }

    for(; row != TIC80_FULLHEIGHT; ++row, rowPtr += TIC80_FULLWIDTH)
        if(UPDBDR()) pairs0 = pairs1 = NULL;

#undef UPDBDR
}

static inline void scanline(tic_mem* memory, s32 row, void* data)
{
    tic_core* core = (tic_core*)memory;

    if(core->state.initialized)
        core->state.callback.scanline(memory, row, data);
}

static inline void border(tic_mem* memory, s32 row, void* data)
{
    tic_core* core = (tic_core*)memory;

    if(core->state.initialized)
        core->state.callback.border(memory, row, data);
}

void tic_core_blit(tic_mem* tic)
{
    tic_core_blit_ex(tic, (tic_blit_callback){.scanline = scanline, .border = border, .menu = NULL});
}

#if defined(BUILD_RENDER_CACHE)
bool tic_core_is_dirty(tic_mem* memory)
{
    tic_core* core = (tic_core*)memory;
    return core->screen_dirty;
}

void tic_core_invalidate(tic_mem* memory)
{
    tic_core* core = (tic_core*)memory;
    core->saved_vram.valid = false;
    core->screen_dirty = true;
}
#endif

#if defined BUILD_DEPRECATED
// Defined in draw_dep.c: the api struct carries its pointer, and there is no
// header for the two of them to share. Declared here, not in the block below,
// where MSVC reads a local declaration of a function as an extension (C4210).
void tic_api_textri(tic_mem* tic, float x1, float y1, float x2, float y2, float x3, float y3,
                    float u1, float v1, float u2, float v2, float u3, float v3, bool use_map, u8* colors, s32 count);
#endif

tic_mem* tic_core_create(s32 samplerate, tic80_pixel_color_format format)
{
    tic_core* core = (tic_core*)malloc(sizeof(tic_core));
    memset(core, 0, sizeof(tic_core));

    tic80* product = &core->memory.product;

    core->screen_format = format;
    core->memory.ram = (tic_ram*)malloc(TIC_RAM_SIZE);
    core->memory.base_ram = core->memory.ram;
    core->samplerate = samplerate;

    memset(core->memory.ram, 0, sizeof(tic_ram));
#ifdef __3DS__
    // To feed texture data directly to the 3DS GPU, linearly allocated memory is required, which is
    // not guaranteed by malloc.
    // Additionally, allocate TIC80_FULLHEIGHT + 1 lines to minimize glitches in linear scaling mode.
    product->screen = linearAlloc(TIC80_FULLWIDTH * (TIC80_FULLHEIGHT + 1) * sizeof(u32));
#else
    product->screen = malloc(TIC80_FULLWIDTH * TIC80_FULLHEIGHT * sizeof product->screen[0]);
#endif
    product->samples.count = samplerate * TIC80_SAMPLE_CHANNELS / TIC80_FRAMERATE;
    product->samples.buffer = malloc(product->samples.count * TIC80_SAMPLESIZE);

    core->blip.left = blip_new(samplerate / 10);
    core->blip.right = blip_new(samplerate / 10);

    blip_set_rates(core->blip.left, CLOCKRATE, samplerate);
    blip_set_rates(core->blip.right, CLOCKRATE, samplerate);

#if defined(BUILD_RENDER_CACHE)
    tic_core_draw_cache_init(core);
#endif

    {
#define API_FUNC_DEF(name, ...) core->api.name = tic_api_##name;
        TIC_API_LIST(API_FUNC_DEF)
#undef API_FUNC_DEF

#if defined BUILD_DEPRECATED
        core->api.textri = tic_api_textri;
#endif

#if defined(BUILD_RENDER_CACHE)
        tic_core_draw_cache_hook_api(core);
#endif
    }

    tic_api_reset(&core->memory);

    return &core->memory;
}
