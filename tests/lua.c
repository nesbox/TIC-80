/* The Lua binding's error line: a message places an error only on the cart's
 * own chunk, so eval snippets and files never point into the cart's code.
 * Configure with -DBUILD_WITH_LUA=ON -DBUILD_TESTS=ON; ctest -R lua-test runs it.
 */
#include "core/core.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32) && !defined(TIC_RUNTIME_STATIC)
__declspec(dllimport)
#endif
extern const tic_script EXPORT_SCRIPT(Lua);

static const tic_script* Script = &EXPORT_SCRIPT(Lua);

static void onError(void* data, const char* message)
{
    (void)data;
    (void)message;
}

static u64 screenHash(tic_mem* tic)
{
    const u8* screen = tic->ram->vram.screen.data;
    u64 hash = 14695981039346656037ull;

    for(s32 i = 0; i < TIC80_WIDTH * TIC80_HEIGHT / 2; i++)
    {
        hash ^= screen[i];
        hash *= 1099511628211ull;
    }

    return hash;
}

// The picker inserts the character into the source; Lua hands the UTF-8 bytes
// to the core, which draws the same collection glyph as a C print.
static void testUtf8Print(tic_mem* tic)
{
    static tic_tick_data data = {.error = onError};
    tic_core* core = (tic_core*)tic;

    core->data = &data;
    core->currentScript = Script;

    assert(Script->init(tic, "function TIC() print(\"\xE2\x94\x82\", 0, 0, 15, true) end"));

    tic_api_cls(tic, 0);
    Script->boot(tic);
    Script->tick(tic);

    const u64 scripted = screenHash(tic);

    tic_api_cls(tic, 0);
    tic_api_print(tic, "\xE2\x94\x82", 0, 0, 15, true, 1, false);

    assert(screenHash(tic) == scripted);

    puts("lua utf8 print ok");
}

static void setCode(tic_mem* tic, const char* code)
{
    snprintf(tic->cart.code.data, sizeof(tic->cart.code.data), "%s", code);
}

static s32 BootErrorCalls;
static s32 BootTraceCalls;
static char BootErrorText[TICNAME_MAX];

static void onBootError(void* data, const char* message)
{
    (void)data;
    BootErrorCalls++;
    snprintf(BootErrorText, sizeof BootErrorText, "%s", message);
}

static void onBootTrace(void* data, const char* text, u8 color)
{
    (void)data;
    (void)text;
    (void)color;
    BootTraceCalls++;
}

static u64 onBootCounter(void* data)
{
    (void)data;
    return 0;
}

static u64 onBootFreq(void* data)
{
    (void)data;
    return 1;
}

static void testBootErrorHalts(tic_mem* tic)
{
    tic_api_reset(tic);
    setCode(tic, "function BOOT() error('BOOT error') end\nfunction TIC() trace('TIC ran') end\n");
    tic->cart.lang = 0;

    BootErrorCalls = BootTraceCalls = 0;
    BootErrorText[0] = '\0';

    static tic_tick_data data = {
        .error = onBootError,
        .trace = onBootTrace,
        .counter = onBootCounter,
        .freq = onBootFreq,
    };

    tic_core_tick(tic, &data);
    assert(BootErrorCalls == 1);
    assert(strstr(BootErrorText, "BOOT error"));
    assert(BootTraceCalls == 0);

    // The halted runtime leaves initialized off: the blit reaches no script
    // callbacks, and a second frame does not run TIC either.
    tic_core* core = (tic_core*)tic;
    assert(core->state.failed);
    assert(!core->state.initialized);
    tic_core_blit(tic);

    tic_core_tick(tic, &data);
    assert(BootErrorCalls == 1);
    assert(BootTraceCalls == 0);

    puts("boot error halts ok");
}

static tic_mem* ResetTic;

static void onBootResetError(void* data, const char* message)
{
    (void)data;
    (void)message;
    tic_api_reset(ResetTic);
}

static void testBootErrorHostReset(tic_mem* tic)
{
    tic_api_reset(tic);
    setCode(tic, "function BOOT() error('BOOT error') end\nfunction TIC() trace('TIC ran') end\n");
    tic->cart.lang = 0;

    ResetTic = tic;
    static tic_tick_data data = {
        .error = onBootResetError,
        .trace = onBootTrace,
        .counter = onBootCounter,
        .freq = onBootFreq,
    };

    tic_core_tick(tic, &data);

    // The host's reset from its error callback stands, and the blit is safe.
    tic_core* core = (tic_core*)tic;
    assert(!core->state.initialized);
    assert(!core->state.failed);
    tic_core_blit(tic);

    puts("boot error host reset ok");
}

static s32 TraceCalls;
static s32 TraceErrorCalls;
static char TraceText[4][32];
static u8 TraceColor[4];

static void onTraceError(void* data, const char* message)
{
    (void)data;
    (void)message;
    TraceErrorCalls++;
}

static void onTrace(void* data, const char* text, u8 color)
{
    (void)data;

    if(TraceCalls < 4)
    {
        snprintf(TraceText[TraceCalls], sizeof TraceText[TraceCalls], "%s", text);
        TraceColor[TraceCalls] = color;
    }

    TraceCalls++;
}

// A function that returns nothing passes no argument at all, so trace(f())
// is trace() with no message; it traces "nil", as trace(nil) does, and the
// cart runs on (#1798).
static void testTraceNoArgs(tic_mem* tic)
{
    tic_api_reset(tic);
    setCode(tic, "local function none() end\n"
                 "function TIC()\n"
                 " trace()\n"
                 " trace(none())\n"
                 " trace(nil, 5)\n"
                 " trace('after')\n"
                 "end\n");
    tic->cart.lang = 0;

    TraceCalls = TraceErrorCalls = 0;

    static tic_tick_data data = {
        .error = onTraceError,
        .trace = onTrace,
        .counter = onBootCounter,
        .freq = onBootFreq,
    };

    tic_core_tick(tic, &data);

    assert(TraceErrorCalls == 0);
    assert(TraceCalls == 4);
    assert(strcmp(TraceText[0], "nil") == 0 && TraceColor[0] == TIC_DEFAULT_COLOR);
    assert(strcmp(TraceText[1], "nil") == 0 && TraceColor[1] == TIC_DEFAULT_COLOR);
    assert(strcmp(TraceText[2], "nil") == 0 && TraceColor[2] == 5);
    assert(strcmp(TraceText[3], "after") == 0);

    puts("trace no args ok");
}

int main(void)
{
    tic_mem* tic = tic_core_create(TIC80_SAMPLERATE, TIC80_PIXEL_COLOR_RGBA8888);
    assert(tic);
    assert(Script->errorLine);

    setCode(tic, "-- title:  game\nfunction TIC()\nend\n");

    // The message's own position.
    assert(Script->errorLine(tic, "[string \"-- title:  game...\"]:8: attempt to index a nil value") == 8);

    // A message without a position falls back to the first cart frame.
    assert(Script->errorLine(tic,
                             "boom\n"
                             "stack traceback:\n"
                             "\t[C]: in ?\n"
                             "\t[string \"-- title:  game...\"]:5: in function 'TIC'") == 5);

    // An eval chunk and a file chunk are not the cart.
    assert(Script->errorLine(tic, "[string \"foo()\"]:1: boom") == 0);
    assert(Script->errorLine(tic, "@err.lua:3: boom") == 0);

    // A position in the message names the error's chunk: another chunk's
    // position is not replaced by a cart frame from the traceback.
    assert(Script->errorLine(tic,
                             "[string \"snippet...\"]:1: boom\n"
                             "stack traceback:\n"
                             "\t[string \"-- title:  game...\"]:8: in function 'TIC'") == 0);

    // A chunk id Lua did not cut can only be a one-line source, not a line of
    // a multi-line cart.
    setCode(tic, "function TIC()\nend\n");
    assert(Script->errorLine(tic, "[string \"function TIC(\"]:1: boom") == 0);
    assert(Script->errorLine(tic, "[string \"function TIC()\"]:1: boom") == 0);

    // A one-line cart's chunk id is the whole source and has no "...".
    setCode(tic, "function TIC() end");
    assert(Script->errorLine(tic, "[string \"function TIC() end\"]:1: boom") == 1);

    // Text without a chunk id places nothing.
    setCode(tic, "-- title:  game\nfunction TIC()\nend\n");
    assert(Script->errorLine(tic, "the code is empty") == 0);

    // An empty first line makes the chunk id ambiguous; it is rejected.
    setCode(tic, "\nfunction TIC() end\n");
    assert(Script->errorLine(tic, "[string \"...\"]:3: boom") == 0);

    // luaO_chunkid cuts a long first line at 45 bytes and appends "...".
    setCode(tic, "-- title:  a very long cart title that goes on and on and on forever\nfunction TIC() end\n");
    assert(Script->errorLine(tic, "[string \"-- title:  a very long cart title that goes o...\"]:5: boom") == 5);

    testUtf8Print(tic);
    testBootErrorHalts(tic);
    testBootErrorHostReset(tic);
    testTraceNoArgs(tic);

    tic_core_close(tic);
    puts("Lua runtime tests passed");
    return 0;
}
