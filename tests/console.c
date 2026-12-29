/* The console's face, one request at a time: the module links with the core and
 * the modules it names, and the host in miniature below takes what the console
 * asks for and answers it — the part of the console no running app can show.
 *
 * Target console-test in cmake/tests.cmake; `ctest -R console` runs it.
 */
#include "studio/screens/console.h"
#include "studio/account.h"
#include "studio/fs.h"
#include "studio/fsmount.h"
#include "core/core.h"
#include "fontmap.h"
#include "tools.h"
#include "ext/png.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// The platform the console and the modules under it reach for: nothing opens,
// the keyboard types nothing, and the clipboard is the test's own.
static char* Clipboard;

void tic_sys_open_path(const char* path)
{
}
void tic_sys_open_url(const char* url)
{
}
bool tic_sys_keyboard_text(char* text)
{
    return false;
}
void tic_sys_clipboard_set(const char* text)
{
    free(Clipboard);
    Clipboard = text ? strdup(text) : NULL;
}
bool tic_sys_clipboard_has()
{
    return Clipboard != NULL;
}
char* tic_sys_clipboard_get()
{
    return Clipboard ? strdup(Clipboard) : NULL;
}
void tic_sys_clipboard_free(const char* text)
{
    free((void*)text);
}

// The test's network, where net.c's own no-network shape would be: a request
// is held until the test answers it, so a command that waits on one is seen
// both waiting and answered. No socket is opened here either.
static net_get_callback netCallback;
static void* netCalldata;
static char netUrl[TICNAME_MAX];

void tic_net_get(tic_net* net, const char* url, net_get_callback callback, void* calldata)
{
    (void)net;
    assert(!netCallback);

    netCallback = callback;
    netCalldata = calldata;
    snprintf(netUrl, sizeof netUrl, "%s", url);
}

static void answerNet(net_get_data answer)
{
    assert(netCallback);

    answer.calldata = netCalldata;
    answer.url = netUrl;

    netCallback(&answer);
}

// The request is over: the callback goes before it runs, so a request this
// answer starts — the export page after its stub — is the one left pending.
static void answerNetLast(net_get_data answer)
{
    assert(netCallback);

    net_get_callback callback = netCallback;
    netCallback = NULL;

    answer.calldata = netCalldata;
    answer.url = netUrl;

    callback(&answer);
}

// The shelf's requests go through the primitive: one held request, answered
// by the test, so a pairing or a shelf command is seen both waiting and
// answered.
static net_request_callback requestCallback;
static void* requestCalldata;
static net_method requestMethod;
static char requestUrl[TICNAME_MAX * 2];
static char requestAuthorization[128];

static bool requestHeld(void)
{
    return requestCallback != NULL;
}

void tic_net_request(tic_net* net, net_method method, const char* url, const net_header* headers, s32 headersCount, const void* body, s32 bodySize, net_request_callback callback, void* calldata)
{
    (void)net;
    (void)body;
    (void)bodySize;
    assert(!requestCallback);

    requestCallback = callback;
    requestCalldata = calldata;
    requestMethod = method;
    requestAuthorization[0] = '\0';
    snprintf(requestUrl, sizeof requestUrl, "%s", url);

    for(s32 i = 0; i < headersCount; i++)
        if(strcmp(headers[i].name, "Authorization") == 0)
            snprintf(requestAuthorization, sizeof requestAuthorization, "%s", headers[i].value);
}

static void answerRequestBytes(s32 status, const u8* body, s32 size)
{
    assert(requestCallback);

    net_request_callback callback = requestCallback;
    void* calldata = requestCalldata;
    requestCallback = NULL;

    net_request_data answer = {
        .type = net_request_done,
        .done = {.status = status, .size = size, .data = (u8*)body},
        .calldata = calldata,
        .url = requestUrl,
    };

    callback(&answer);
}

static void answerRequest(s32 status, const char* json)
{
    answerRequestBytes(status, (const u8*)json, (s32)strlen(json));
}

static void answerNetProgress(s32 size, s32 total)
{
    answerNet((net_get_data){.type = net_get_progress, .progress = {.size = size, .total = total}});
}

static void answerNetDone(const void* data, s32 size)
{
    answerNetLast((net_get_data){.type = net_get_done, .done = {.size = size, .data = (u8*)data}});
}

static void answerNetError(void)
{
    answerNetLast((net_get_data){.type = net_get_error, .error = {.code = 404}});
}

typedef struct
{
    tic_mem* tic;
    tic_fs* fs;
    tic_account* account;
    Console* console;
    ConsoleView view;
    StudioConfig config;
    MouseState mouse[3];
    char* cmd;

} Host;

// A machine, a filesystem at the root the test names, an account over it, a
// config that prints nothing, and the console made out of them.
static Host* hostNewAt(const char* root, const char* cmd)
{
    Host* host = calloc(1, sizeof(Host));

    host->tic = tic_core_create(TIC80_SAMPLERATE, TIC80_PIXEL_COLOR_RGBA8888);
    host->fs = tic_fs_create(root, NULL);
    host->account = tic_account_create(host->fs, NULL);
    host->view.inFront = true;
    host->cmd = cmd ? strdup(cmd) : NULL;

    host->console = console_create(&(ConsoleDeps){
        .tic = host->tic,
        .fs = host->fs,
        .account = host->account,
        .config = &host->config,
        .mouse = host->mouse,
        .view = &host->view,

        .args = {.cmd = host->cmd},

        .boot = false,
    });

    return host;
}

// A machine, a filesystem pointing at nothing, a config that prints nothing,
// and the console made out of them — everything a host gives a module.
static Host* hostNew(const char* cmd)
{
    return hostNewAt("/tmp/", cmd);
}

static void hostFree(Host* host)
{
    console_free(host->console);
    tic_account_close(host->account);
    tic_core_close(host->tic);
    free(host->cmd);
    free(host);
}

// A frame of the console, and what it asked for: taken and left unanswered, so
// the caller answers for its kind, the way the studio's serving loop does.
static ConsoleAsk hostTick(Host* host)
{
    ConsoleAsk ask = {0};

    console_tick(host->console);

    if(!console_take(host->console, &ask))
        ask.kind = CONSOLE_ASK_NONE;

    return ask;
}

static ConsoleAsk hostTake(Host* host)
{
    ConsoleAsk ask = {0};

    assert(console_take(host->console, &ask));

    return ask;
}

static void hostAnswer(Host* host, ConsoleAnswer answer)
{
    console_answer(host->console, &answer);
}

enum
{
    ConsoleRow = TIC80_WIDTH / TIC_FONT_WIDTH,
    ConsoleRows = TIC80_HEIGHT / (TIC_FONT_HEIGHT + 1),
    ConsoleSpan = ConsoleRow * ConsoleRows * 4, // the test's messages stay in the first screens
};

// Whether the console has put `text` in its buffer. The buffer is a screen of
// rows whose first row is empty, so it is searched as flat bytes, not a string.
static bool said(Host* host, const char* text)
{
    const s32 len = (s32)strlen(text);

    for(s32 i = 0; i + len <= ConsoleSpan; i++)
        if(memcmp(host->console->text + i, text, len) == 0)
            return true;

    return false;
}

// The buffer offset of `text`, or -1.
static s32 found(Host* host, const char* text)
{
    const s32 len = (s32)strlen(text);

    for(s32 i = 0; i + len <= ConsoleSpan; i++)
        if(memcmp(host->console->text + i, text, len) == 0)
            return i;

    return -1;
}

// The console's non-blank rows from the one holding `from`, trailing blanks
// trimmed: the screen the user sees there, without the banner above it.
static void screenFrom(Host* host, const char* from, char* out, size_t size)
{
    const char* buffer = host->console->text;
    const s32 len = (s32)strlen(from);
    s32 offset = -1;
    s32 last = -1;

    for(s32 i = 0; i + len <= ConsoleSpan; i++)
        if(memcmp(buffer + i, from, len) == 0)
        {
            offset = i - i % ConsoleRow;
            break;
        }

    assert(offset >= 0);

    for(s32 i = 0; i < ConsoleSpan; i += ConsoleRow)
        for(s32 n = 0; n < ConsoleRow; n++)
            if(buffer[i + n] && buffer[i + n] != ' ')
            {
                last = i;
                break;
            }

    assert(last >= offset);

    char* dst = out;

    for(const char* row = buffer + offset; row <= buffer + last; row += ConsoleRow)
    {
        s32 n = ConsoleRow;

        while(n && (row[n - 1] == '\0' || row[n - 1] == ' '))
            n--;

        assert(dst + n + 1 < out + size);

        memcpy(dst, row, n);
        dst += n;
        *dst++ = '\n';
    }

    *dst = '\0';
}

// The prompt is where the input starts: nothing is printed after it.
static bool promptAtInput(Host* host)
{
    return host->console->input.text > host->console->text &&
           host->console->input.text[-1] == '>';
}

static void onSaved(const char* name, fs_result result, void* data)
{
    (void)name;
    *(bool*)data = result.code == FS_OK;
}

// A cart on the filesystem the console reads: the test's own, so a load has
// something real to find.
static void putCart(Host* host, const char* name)
{
    // A cart that is not all zeroes, so there is something to save at all.
    tic_tool_poke4(host->tic->cart.bank0.tiles.data[0].data, 0, 42);

    u8 buffer[TIC_CART_SAVE_SIZE];
    s32 size = tic_cart_save(&host->tic->cart, buffer);

    assert(size > 0);

    bool saved = false;
    tic_fs_save(host->fs, name, buffer, size, onSaved, &saved);
    assert(saved);
}

// The first frame loads the language's demo cart, so the cart's name is the
// first thing the console asks for; a move is what it reports and the host
// performs, and nothing of the command is over until the answer comes.
static void testMoves(void)
{
    Host* host = hostNew("run & resume & cls & exit");
    ConsoleAsk ask;

    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    assert(ask.clear);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_RUN);
    assert(console_active(host->console));
    hostAnswer(host, (ConsoleAnswer){0});

    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_RESUME);
    hostAnswer(host, (ConsoleAnswer){0});

    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_NONE); // cls prints, asks for nothing

    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_EXIT);
    hostAnswer(host, (ConsoleAnswer){0});

    hostFree(host);
}

// A command that would throw the cart away asks first, and the dialog is the
// host's to show: the console reports the rows and what a "yes" continues.
static void testConfirmNo(void)
{
    Host* host = hostNew("new");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    host->view.cartChanged = true;

    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CONFIRM);
    assert(ask.rowsCount == 3);

    hostAnswer(host, (ConsoleAnswer){.yes = false});

    assert(console_active(host->console));
    assert(!said(host, "new cart has been created"));

    hostFree(host);
}

// Answered yes, the console's own flow continues — and what it needs from the
// host next is another ask, raised from inside the answer: the loaded cart's
// name, which only the answer can bring back.
static void testLoad(void)
{
    Host* host = hostNew("load smoke.tic");

    putCart(host, "smoke.tic");

    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    host->view.cartChanged = true;

    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CONFIRM);
    hostAnswer(host, (ConsoleAnswer){.yes = true});

    ask = hostTake(host);
    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    assert(strcmp(ask.name, "smoke.tic") == 0);
    hostAnswer(host, (ConsoleAnswer){.name = "smoke.tic"});

    assert(said(host, "cart smoke.tic loaded!"));

    // The prompt follows the message, not the command: the load ends on the
    // host's answer, and nothing is printed after the input's `>`.
    char screen[1024];
    screenFrom(host, ">load smoke.tic", screen, sizeof screen);
    assert(strcmp(screen, ">load smoke.tic\n"
                          "cart smoke.tic loaded!\n"
                          "use RUN command to run it\n"
                          "\n"
                          ">\n") == 0);
    assert(promptAtInput(host));

    tic_fs_delfile(host->fs, "smoke.tic");

    hostFree(host);
}

// A command's error marks the console; a clean command does not. The CLI run
// turns the mark into its exit status.
static void testCommandFailure(void)
{
    {
        Host* host = hostNew("load no-such-cart.tic");
        ConsoleAsk ask = hostTick(host);
        assert(ask.kind == CONSOLE_ASK_CART_LOADED);
        hostAnswer(host, (ConsoleAnswer){.name = ""});

        hostTick(host);
        assert(console_failed(host->console));
        hostFree(host);
    }

    {
        Host* host = hostNew("help ls");
        ConsoleAsk ask = hostTick(host);
        assert(ask.kind == CONSOLE_ASK_CART_LOADED);
        hostAnswer(host, (ConsoleAnswer){.name = ""});

        hostTick(host);
        assert(!console_failed(host->console));
        hostFree(host);
    }

    {
        Host* host = hostNew("load");
        ConsoleAsk ask = hostTick(host);
        assert(ask.kind == CONSOLE_ASK_CART_LOADED);
        hostAnswer(host, (ConsoleAnswer){.name = ""});

        hostTick(host);
        assert(console_failed(host->console));
        hostFree(host);
    }

    {
        Host* setup = hostNew(NULL);
        static const u8 Data = 0;
        bool saved = false;
        tic_fs_save(setup->fs, "not-a-folder.tic", &Data, 1, onSaved, &saved);
        assert(saved);
        hostFree(setup);
    }

    {
        Host* host = hostNew("cd not-a-folder.tic");
        ConsoleAsk ask = hostTick(host);
        assert(ask.kind == CONSOLE_ASK_CART_LOADED);
        hostAnswer(host, (ConsoleAnswer){.name = ""});

        hostTick(host);
        assert(console_failed(host->console));
        tic_fs_delfile(host->fs, "not-a-folder.tic");
        hostFree(host);
    }
}

// A section load replaces one part and keeps the cart's name: the message says
// which part, and points at no RUN.
static void testLoadSection(void)
{
    Host* host = hostNew("load smoke.tic screen");
    putCart(host, "smoke.tic");

    ConsoleAsk ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    host->view.cartChanged = true;

    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CONFIRM);
    hostAnswer(host, (ConsoleAnswer){.yes = true});

    ask = hostTake(host);
    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    assert(ask.name == NULL);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    assert(said(host, "screen loaded!"));
    assert(!said(host, "use RUN"));

    tic_fs_delfile(host->fs, "smoke.tic");

    hostFree(host);
}

// A file the decoder rejects reports the file, whatever broke it.
static void assertScreenImportRejected(const char* file, const void* data, s32 size)
{
    char cmd[TICNAME_MAX + sizeof "import screen "];
    snprintf(cmd, sizeof cmd, "import screen %s", file);

    Host* host = hostNew(cmd);
    ConsoleAsk ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    bool saved = false;
    tic_fs_save(host->fs, file, data, size, onSaved, &saved);
    assert(saved);

    hostTick(host);

    char message[TICNAME_MAX + 64];
    snprintf(message, sizeof message, "%s is not a valid PNG file", file);
    assert(said(host, message));
    assert(!said(host, "not imported"));

    tic_fs_delfile(host->fs, file);
    hostFree(host);
}

// A screen import that fails says why: a file the decoder rejects, or one that
// is not the screen's size.
static void testImportScreenErrors(void)
{
    static const u8 NotPng[] = "not a png";
    static const u8 ShortPng[] = "abc";
    static const u8 CutPng[] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a, 0x00};

    assertScreenImportRejected("bad.png", NotPng, sizeof NotPng - 1);
    assertScreenImportRejected("abc.png", ShortPng, sizeof ShortPng - 1);
    assertScreenImportRejected("cut.png", CutPng, sizeof CutPng);

    Host* host = hostNew("import screen small.png");
    ConsoleAsk ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    png_rgba* pixels = calloc(4, sizeof(png_rgba));
    assert(pixels);
    png_img img = {.width = 2, .height = 2, .pixels = pixels};
    png_buffer png = png_write(img, (png_buffer){NULL, 0});
    free(pixels);
    assert(png.data);

    bool saved = false;
    tic_fs_save(host->fs, "small.png", png.data, png.size, onSaved, &saved);
    assert(saved);

    free(png.data);

    hostTick(host);
    assert(said(host, "small.png is 2x2, need 240x136"));
    assert(!said(host, "not imported"));

    tic_fs_delfile(host->fs, "small.png");
    hostFree(host);
}

// A full-size screen imports; the same file cut inside its image data fails
// after the decoder has allocated the image.
static void testImportScreenData(void)
{
    const s32 Pixels = TIC80_WIDTH * TIC80_HEIGHT;
    png_img img = {.width = TIC80_WIDTH, .height = TIC80_HEIGHT, .pixels = calloc(Pixels, sizeof(png_rgba))};
    assert(img.pixels);

    for(s32 i = 0; i < Pixels; i++)
        img.pixels[i] = (png_rgba){.r = (u8)i, .g = (u8)(i >> 8), .b = (u8)(i >> 16), .a = 0xff};

    png_buffer png = png_write(img, (png_buffer){NULL, 0});
    assert(png.data);
    assert(png.size > 100);

    free(img.pixels);

    {
        Host* host = hostNew("import screen full.png");
        ConsoleAsk ask = hostTick(host);
        assert(ask.kind == CONSOLE_ASK_CART_LOADED);
        hostAnswer(host, (ConsoleAnswer){.name = ""});

        bool saved = false;
        tic_fs_save(host->fs, "full.png", png.data, png.size, onSaved, &saved);
        assert(saved);

        hostTick(host);
        assert(said(host, "full.png imported :)"));

        tic_fs_delfile(host->fs, "full.png");
        hostFree(host);
    }

    assertScreenImportRejected("idat.png", png.data, png.size / 2);

    free(png.data);
}

// The cart the console saves is the host's to write; the answer carries what
// the console prints, and the host's other way in is its functions.
static void testSave(void)
{
    Host* host = hostNew("save smoke");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CART_SAVE);
    assert(strcmp(ask.name, "smoke") == 0);

    hostAnswer(host, (ConsoleAnswer){.result = {FS_OK, NULL}, .name = "smoke.tic"});
    assert(said(host, "cart smoke.tic saved!"));

    char screen[1024];
    screenFrom(host, ">save smoke", screen, sizeof screen);
    assert(strcmp(screen, ">save smoke\ncart smoke.tic saved!\n\n>\n") == 0);
    assert(promptAtInput(host));

    console_trace(host->console, "traced", tic_color_white);
    assert(said(host, "traced"));

    console_error(host->console, "gone wrong");
    assert(said(host, "gone wrong"));

    console_done(host->console);
    assert(console_active(host->console));

    hostFree(host);
}

// A config's demo cart is loaded through the same answer as `load`: the message
// and the prompt wait for the host's name, and neither comes before it.
static void testConfigDefault(void)
{
    Host* host = hostNew("config default");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CART_LOADED);

    char name[TICNAME_MAX];
    strcpy(name, ask.name);
    hostAnswer(host, (ConsoleAnswer){.name = name});

    assert(said(host, "loaded!"));

    // The demo's name can wrap the message, so the screen is checked by its
    // ends: the command first, the prompt alone at the end.
    char screen[1024];
    screenFrom(host, ">config default", screen, sizeof screen);
    assert(strncmp(screen, ">config default\ncart ", strlen(">config default\ncart ")) == 0);
    assert(strcmp(screen + strlen(screen) - strlen("\n>\n"), "\n>\n") == 0);
    assert(promptAtInput(host));

    hostFree(host);
}

// A native export's answer arrives on the network, after the command's own
// line is over: the result is one line under it, and then the prompt.
static void testExportNative(void)
{
    Host* host = hostNew("export linuxarm smoke");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host); // the command goes out and its request becomes the test's
    assert(netCallback);
    assert(strcmp(netUrl, "/export/" TIC_VERSION_DIR "/linuxarm") == 0);

    const u8 stub[] = "stub";
    answerNetDone(stub, sizeof stub - 1);

    char screen[1024];
    screenFrom(host, ">export linuxarm smoke", screen, sizeof screen);
    assert(strcmp(screen, ">export linuxarm smoke\nsmoke exported :)\n>\n") == 0);
    assert(promptAtInput(host));

    tic_fs_delfile(host->fs, "smoke");

    hostFree(host);
}

// An export named a .tic targets a cartridge's own path, whatever the case:
// the command refuses it before any request (#2508).
static void testExportOverCart(void)
{
    static const char* Commands[] = {"export linuxarm smoke.tic", "export linuxarm smoke.TIC"};

    for(s32 i = 0; i < COUNT_OF(Commands); i++)
    {
        Host* host = hostNew(Commands[i]);
        ConsoleAsk ask = hostTick(host);

        assert(ask.kind == CONSOLE_ASK_CART_LOADED);
        hostAnswer(host, (ConsoleAnswer){.name = ""});

        netCallback = NULL;
        netUrl[0] = '\0';
        hostTick(host);

        // Nothing was fetched, so nothing could have been written over the cart.
        assert(netCallback == NULL);
        assert(said(host, "is a cartridge"));

        hostFree(host);
    }
}

// The loaded cart is protected whatever its format: the console knows the
// name it loaded, so a PNG cart cannot be overwritten by a sprites export.
static void testExportOverLoadedCart(void)
{
    Host* host = hostNew("export sprites smoke.png");
    snprintf(host->console->loadedName, sizeof host->console->loadedName, "%s", "smoke.png");

    ConsoleAsk ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host);

    assert(said(host, "is a cartridge"));

    hostFree(host);
}

// An export that appends its extension is refused by the final name too: a
// sprites export named `game` would write `game.png`, the loaded PNG cart.
static void testExportBareNameOverLoadedCart(void)
{
    char root[] = "/tmp/tic80-export-XXXXXX";
    assert(mkdtemp(root));

    Host* host = hostNewAt(root, "export sprites game");
    snprintf(host->console->loadedName, sizeof host->console->loadedName, "%s", "game.png");

    ConsoleAsk ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host);

    char path[TICNAME_MAX];
    snprintf(path, sizeof path, "%s/game.png", root);

    assert(!fs_exists(path));
    assert(said(host, "is a cartridge"));

    hostFree(host);
    rmdir(root);
}

// The fetch reports every chunk; the console redraws one GET line instead of
// appending one per report, and the result takes its place.
static void testExportProgress(void)
{
    Host* host = hostNew("export linuxarm smoke");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host);
    assert(netCallback);

    answerNetProgress(10, 100);
    answerNetProgress(100, 100);

    assert(!said(host, "[10%]"));
    assert(said(host, "[100%]"));

    const u8 stub[] = "stub";
    answerNetDone(stub, sizeof stub - 1);

    char expected[TICNAME_MAX * 2];
    sprintf(expected, ">export linuxarm smoke\nGET %s [100%%]\nsmoke exported :)\n>\n", netUrl);

    char screen[1024];
    screenFrom(host, ">export linuxarm smoke", screen, sizeof screen);
    assert(strcmp(screen, expected) == 0);
    assert(promptAtInput(host));

    tic_fs_delfile(host->fs, "smoke");

    hostFree(host);
}

// An error after a progress report gets its own line, not the tail of the GET
// line, and the prompt still comes last.
static void testExportError(void)
{
    Host* host = hostNew("export linuxarm smoke");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host);
    assert(netCallback);

    answerNetProgress(50, 100);

    // Every failure is tried again; the error is reported when the attempts
    // are spent.
    answerNetError();
    assert(netCallback);
    answerNetError();
    assert(netCallback);
    answerNetError();
    assert(!netCallback);

    char expected[TICNAME_MAX * 2];
    sprintf(expected, ">export linuxarm smoke\nGET %s [50%%]\nfile downloading error :(\n>\n", netUrl);

    char screen[1024];
    screenFrom(host, ">export linuxarm smoke", screen, sizeof screen);
    assert(strcmp(screen, expected) == 0);
    assert(promptAtInput(host));

    hostFree(host);
}

// A sporadic download failure is tried again, and a later success is not
// reported as an error.
static void testExportRetry(void)
{
    Host* host = hostNew("export linuxarm smoke");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host);
    assert(netCallback);
    assert(strcmp(netUrl, "/export/" TIC_VERSION_DIR "/linuxarm") == 0);

    answerNetError();
    assert(netCallback);
    assert(strcmp(netUrl, "/export/" TIC_VERSION_DIR "/linuxarm") == 0);

    answerNetError();
    assert(netCallback);

    const u8 stub[] = "stub";
    answerNetDone(stub, sizeof stub - 1);

    assert(said(host, "smoke exported :)"));
    assert(!said(host, "file downloading error"));

    tic_fs_delfile(host->fs, "smoke");
    hostFree(host);

    puts("export retry ok");
}

// The export's page stage retries its own request, not the stub's.
static void testExportHtmlPageRetry(void)
{
    Host* host = hostNew("export html smoke");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host);
    assert(netCallback);
    assert(strcmp(netUrl, "/export/" TIC_VERSION_DIR "/html") == 0);

    // The stub arrives; the page is asked for.
    const u8 stub[] = "stub";
    answerNetDone(stub, sizeof stub - 1);
    assert(netCallback);

    char page[TICNAME_MAX];
    sprintf(page, "/js/" TIC_VERSION_DIR "/index.html");
    assert(strcmp(netUrl, page) == 0);

    answerNetError();
    assert(netCallback);
    assert(strcmp(netUrl, page) == 0);

    answerNetError();
    assert(netCallback);

    answerNetError();
    assert(!netCallback);
    assert(said(host, "file downloading error"));

    hostFree(host);

    puts("export page retry ok");
}

// The --cmd batch: when the launch keeps its commands and every one of them has
// run, the host is told to show the console again for the next run.
// A stub that needed a retry does not spend the page's attempts: the page
// stage starts its own three.
static void testExportHtmlStubRetry(void)
{
    Host* host = hostNew("export html smoke");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host);
    assert(netCallback);

    answerNetError();
    assert(netCallback);

    // The stub arrives on its second attempt; the page is then asked for.
    const u8 stub[] = "stub";
    answerNetDone(stub, sizeof stub - 1);
    assert(netCallback);

    char page[TICNAME_MAX];
    sprintf(page, "/js/" TIC_VERSION_DIR "/index.html");
    assert(strcmp(netUrl, page) == 0);

    // The page's own three attempts, none spent by the stub's retry.
    answerNetError();
    assert(netCallback);
    answerNetError();
    assert(netCallback);

    answerNetError();
    assert(!netCallback);
    assert(said(host, "file downloading error"));

    hostFree(host);

    puts("export stub retry ok");
}

static void testReplay(void)
{
    Host* host = hostNew("run");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_RUN);
    hostAnswer(host, (ConsoleAnswer){0});

    host->console->args.keepcmd = true;
    assert(console_replay(host->console));

    host->console->args.keepcmd = false;
    assert(!console_replay(host->console));

    hostFree(host);
}

// A batch's own run must not count itself before the host has run the cart:
// runGame reads that count the moment it is asked, for the rewind --keepcmd
// does, and a command already counted there would rewind instead of running.
static void testRunCountsOnAnswer(void)
{
    Host* host = hostNew("cls & run");
    ConsoleAsk ask = hostTick(host);

    host->console->args.keepcmd = true;

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    ask = hostTick(host); // cls asks nothing, so it counts here
    assert(ask.kind == CONSOLE_ASK_NONE);
    assert(host->console->commands.current == 1);

    ask = hostTick(host); // run
    assert(ask.kind == CONSOLE_ASK_RUN);
    assert(host->console->commands.current == 1);
    assert(!console_replay(host->console)); // the host may start the cart

    hostAnswer(host, (ConsoleAnswer){0}); // ... and it counts now
    assert(host->console->commands.current == 2);
    assert(!host->console->counting);

    hostFree(host);
}

// The export's answer is the host's word for the file it wrote, and the
// console's message is the one that follows from it.
static void testExport(bool written)
{
    Host* host = hostNew("export sfx smoke.wav id=1");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_EXPORT_SFX);
    assert(strcmp(ask.name, "smoke.wav") == 0);
    assert(ask.index == 1);

    hostAnswer(host, (ConsoleAnswer){.ok = written});

    assert(written ? said(host, "smoke.wav exported :)") : said(host, "not exported"));

    hostFree(host);
}

// An alias names the same command, so help on it shows that command's page.
static void testHelpAlias(void)
{
    Host* host = hostNew("help ls");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host);

    assert(said(host, "---=== COMMAND ===---"));
    assert(!said(host, "unknown topic"));

    hostFree(host);
}

// The fill help is one topic: the API pages point at it, and the document
// carries it once instead of in every primitive's row.
static void testHelpFill(void)
{
    Host* host = hostNew("help fill");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host);

    assert(said(host, "Fill patterns:"));
    assert(said(host, "Ordered-dither"));
    assert(said(host, "0x0001"));
    assert(said(host, "0xEFFF"));
    assert(!said(host, "$FILL_PATTERNS$"));

    hostFree(host);

    host = hostNew("help rect");
    ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host);

    assert(said(host, "`help fill`"));
    assert(!said(host, "$FILL_PATTERNS$"));

    hostFree(host);
}

// The RAM and VRAM layouts draw with the extended box bytes, one byte a
// glyph: the rules are 37 cells wide, so the sizes the rows report stay put.
static void assertTablePrompt(Host* host)
{
    const char* bottom = "\x0F"
                         "\x0B\x0B\x0B\x0B\x0B\x0B\x0B"
                         "\x14"
                         "\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B"
                         "\x14"
                         "\x0B\x0B\x0B\x0B\x0B\x0B\x0B"
                         "\x10";
    s32 at = found(host, bottom);
    assert(at >= 0);

    const char* buffer = host->console->text;
    s32 i = at - at % ConsoleRow + ConsoleRow;

    for(; i < ConsoleSpan && buffer[i] != '>'; i++)
        assert(buffer[i] == '\0' || buffer[i] == ' ');

    assert(i < ConsoleSpan);
    assert(host->console->input.text == buffer + i + 1);
}

static void testHelpRam(void)
{
    Host* host = hostNew("help ram");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host);

    assert(said(host, "\x0D\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x0E"));

    const s32 rule = found(host, "\x0D\x0B");
    assert(rule >= 0 && host->console->color[rule] == tic_color_dark_grey);
    assert(said(host, "\x11\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x13"));
    assert(said(host, "\x11\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x15"));
    assert(said(host, "\x0C ADDR  \x0C INFO              \x0C BYTES \x0C"));
    assert(said(host, "\x0C 14604 \x0C FONT"));
    assert(said(host, "\x0C 14EA4 \x0C ALT FONT"));
    assert(!said(host, "+-----------------------------------+"));
    assertTablePrompt(host);

    hostFree(host);

    host = hostNew("help vram");
    ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host);

    assert(said(host, "\x0C          16KB VRAM LAYOUT         \x0C"));
    assert(said(host, "\x0C 00000 \x0C SCREEN"));
    assert(!said(host, "+-------+-------------------+-------+"));
    assertTablePrompt(host);

    hostFree(host);
}

static bool validUtf8(const char* text)
{
    for(s32 i = 0; text[i];)
    {
        u32 codepoint = 0;
        const s32 length = tic_font_utf8_next(text + i, 4, &codepoint);

        if(codepoint == 0xFFFD)
            return false;

        i += length;
    }

    return true;
}

static void pressKey(Host* host, tic_key key, tic_key mod)
{
    memset(&host->tic->ram->input.keyboard, 0, sizeof host->tic->ram->input.keyboard);
    host->tic->ram->input.keyboard.keys[0] = key;

    if(mod)
        host->tic->ram->input.keyboard.keys[1] = mod;
}

// The RAM table copies as a UTF-8 document: every box byte becomes its code
// point, and the bottom rule is its last line.
static void testHelpRamCopy(void)
{
    Host* host = hostNew("help ram");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});
    hostTick(host);

    const s32 top = found(host, "\x0D\x0B");
    const s32 bottom = found(host, "\x0F\x0B\x0B\x0B\x0B\x0B\x0B\x0B\x14");
    assert(top >= 0 && bottom > top);

    host->console->select.start = host->console->text + top;
    host->console->select.end = host->console->text + bottom + 37;

    host->mouse[tic_mouse_middle].click = true;
    hostTick(host);
    memset(host->mouse, 0, sizeof host->mouse);

    assert(Clipboard);
    assert(validUtf8(Clipboard));
    assert(strstr(Clipboard, "\xE2\x95\x94\xE2\x95\x90")); // ╔═
    assert(strstr(Clipboard, "\xE2\x95\x91"));             // ║

    const char* end = Clipboard + strlen(Clipboard);
    const char* last = end;

    while(last > Clipboard && last[-1] != '\n')
        last--;

    assert(strncmp(last, "\xE2\x95\x9A", 3) == 0);    // ╚
    assert(strncmp(end - 3, "\xE2\x95\x9D", 3) == 0); // ╝
    assert(end - last == 37 * 3);

    // The console's own grid holds the same cells.
    assert(host->console->text[top] == 0x0D);
    assert(host->console->text[bottom] == 0x0F);
    assert(host->console->text[bottom + 36] == 0x10);

    free(Clipboard);
    Clipboard = NULL;
    hostFree(host);

    puts("help ram copy ok");
}

// A selection that crosses a row boundary has room for the newline the copy
// adds, even when both cells are four-byte glyphs.
static void testSelectionRowBreak(void)
{
    Host* host = hostNew(NULL);
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    char* buffer = host->console->text;
    const s32 at = ConsoleRow - 1;

    buffer[at] = (char)0xD5;     // the key, four UTF-8 bytes
    buffer[at + 1] = (char)0xD6; // the coin, four too

    host->console->select.start = buffer + at;
    host->console->select.end = buffer + at + 2;

    pressKey(host, tic_key_c, tic_key_ctrl);
    hostTick(host);

    assert(Clipboard);
    assert(validUtf8(Clipboard));
    assert(strcmp(Clipboard, "\xF0\x9F\x94\x91\n\xF0\x9F\xAA\x99") == 0);

    free(Clipboard);
    Clipboard = NULL;
    hostFree(host);

    puts("selection row break ok");
}

// Printed UTF-8 takes one cell per code point; a paste maps it back to slots.
static void testUtf8Input(void)
{
    Host* host = hostNew(NULL);
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    console_trace(host->console, "cart "
                                 "\xE2\x94\x82"
                                 ".tic",
                  tic_color_white);
    assert(said(host, "\x01"
                      ".tic"));
    assert(!said(host, "\xE2\x94\x82"));

    // The printed path copies back as the same UTF-8.
    {
        const s32 at = found(host, "cart \x01.tic");
        assert(at >= 0);

        host->console->select.start = host->console->text + at;
        host->console->select.end = host->console->text + at + (s32)strlen("cart \x01.tic");

        pressKey(host, tic_key_c, tic_key_ctrl);
        hostTick(host);

        assert(Clipboard && strcmp(Clipboard, "cart \xE2\x94\x82.tic") == 0);
    }

    tic_sys_clipboard_set("\xE2\x94\x82"
                          "x");

    pressKey(host, tic_key_v, tic_key_ctrl);
    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_NONE);

    assert(host->console->input.pos == 2);
    assert(host->console->input.text[0] == (char)0x01);
    assert(host->console->input.text[1] == 'x');
    assert(host->console->input.text[2] == '\0');
    assert(promptAtInput(host));

    free(Clipboard);
    Clipboard = NULL;
    hostFree(host);

    puts("utf8 input ok");
}

// A pasted command with a newline or a tab must not run or break the line.
static void testPasteControls(void)
{
    Host* host = hostNew(NULL);
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    tic_sys_clipboard_set("run\n");
    pressKey(host, tic_key_v, tic_key_ctrl);
    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_NONE);
    assert(host->console->input.pos == 3);
    assert(memcmp(host->console->input.text, "run", 3) == 0);
    assert(host->console->input.text[3] == 0);

    tic_sys_clipboard_set("a\tb");
    pressKey(host, tic_key_v, tic_key_ctrl);
    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_NONE);
    assert(host->console->input.pos == 5);
    assert(memcmp(host->console->input.text, "runab", 5) == 0);

    free(Clipboard);
    Clipboard = NULL;
    hostFree(host);

    puts("paste controls ok");
}

// The line is a glyph of its own, while a cell of zero is the empty one: the
// console keeps ─ under a cell no font slot uses and copies it back as UTF-8.
static void testCellLine(void)
{
    Host* host = hostNew(NULL);
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    console_trace(host->console, "a\xE2\x94\x80"
                                 "b",
                  tic_color_white);
    assert(said(host, "a\xFF"
                      "b"));

    const s32 at = found(host, "a\xFF"
                               "b");
    assert(at >= 0);

    host->console->select.start = host->console->text + at;
    host->console->select.end = host->console->text + at + 3;

    pressKey(host, tic_key_c, tic_key_ctrl);
    hostTick(host);

    assert(Clipboard && strcmp(Clipboard, "a\xE2\x94\x80"
                                          "b") == 0);

    // A paste maps the code point back to the same cell.
    tic_sys_clipboard_set("a\xE2\x94\x80"
                          "b");

    pressKey(host, tic_key_v, tic_key_ctrl);
    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_NONE);

    assert(host->console->input.pos == 3);
    assert(host->console->input.text[0] == 'a');
    assert((u8)host->console->input.text[1] == 0xFF);
    assert(host->console->input.text[2] == 'b');
    assert(host->console->input.text[3] == '\0');

    free(Clipboard);
    Clipboard = NULL;
    hostFree(host);

    puts("cell line ok");
}

// A collection glyph whose cell byte is a control character stays a glyph:
// ┼ is the newline byte but not a newline.
static void testCellBoxJunction(void)
{
    Host* host = hostNew(NULL);
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    console_trace(host->console, "c\xE2\x94\xBC"
                                 "d",
                  tic_color_white);
    assert(said(host, "c\x0A"
                      "d"));

    const s32 at = found(host, "c\x0A"
                               "d");
    assert(at >= 0);

    host->console->select.start = host->console->text + at;
    host->console->select.end = host->console->text + at + 3;

    pressKey(host, tic_key_c, tic_key_ctrl);
    hostTick(host);

    assert(Clipboard && strcmp(Clipboard, "c\xE2\x94\xBC"
                                          "d") == 0);

    free(Clipboard);
    Clipboard = NULL;
    hostFree(host);

    puts("cell box junction ok");
}

// The middle-click pastes the selection's text, not its UTF-8 bytes: the
// console maps the code points back to cells.
static void testMiddlePaste(void)
{
    Host* host = hostNew(NULL);
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    console_trace(host->console, "\xE2\x94\x82"
                                 "x",
                  tic_color_white);

    const s32 at = found(host, "\x01"
                               "x");
    assert(at >= 0);

    host->console->select.start = host->console->text + at;
    host->console->select.end = host->console->text + at + 2;

    host->mouse[tic_mouse_middle].click = true;
    hostTick(host);
    memset(host->mouse, 0, sizeof host->mouse);

    assert(host->console->input.pos == 2);
    assert(host->console->input.text[0] == 0x01);
    assert(host->console->input.text[1] == 'x');
    assert(host->console->input.text[2] == '\0');
    assert(Clipboard && strcmp(Clipboard, "\xE2\x94\x82"
                                          "x") == 0);

    free(Clipboard);
    Clipboard = NULL;
    hostFree(host);

    puts("middle paste ok");
}

// Prints `text` until a message no longer moves the cursor: the tail is
// pinned to the buffer's last row. The row it returns holds the prompt.
static s32 fillToBufferEnd(Host* host, const char* text)
{
    s32 row = -1;

    for(s32 i = 0; i < 2000; i++)
    {
        row = host->console->cursor.pos.y;
        console_trace(host->console, text, tic_color_white);

        if(host->console->cursor.pos.y == row)
            break;
    }

    assert(host->console->cursor.pos.y == row);
    return row;
}

// A full buffer wraps on its last row, and the line's first letter stays: it
// used to be written past the buffer and lost by the next scroll.
static void testWrapAtBufferEnd(void)
{
    Host* host = hostNew(NULL);
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    static const char Message[] = "This message confirms that the trace command does the proper line wrapping.";
    static const char Wrapped[] = "command does the proper line wrapping.";

    const s32 row = fillToBufferEnd(host, Message);

    // The wrapped line is the row above the prompt, its first letter intact.
    const char* line = host->console->text + (row - 1) * ConsoleRow;
    assert(memcmp(line, Wrapped, sizeof Wrapped - 1) == 0);

    hostFree(host);
    puts("wrap at buffer end ok");
}

// On the buffer's last row the prompt has room for one line: a recalled
// command longer than that must be cut, not copied past the buffer.
static void testHistoryAtBufferEnd(void)
{
    Host* host = hostNew(NULL);
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    static char command[200];
    memset(command, 'a', sizeof command - 1);

    // Type and run it: the console keeps it in its history.
    tic_sys_clipboard_set(command);
    pressKey(host, tic_key_v, tic_key_ctrl);
    hostTick(host);
    pressKey(host, tic_key_return, 0);
    hostTick(host);

    fillToBufferEnd(host, "fill the console buffer to its last row");

    // Recall it: the prompt has ConsoleRow - 1 cells left, less the terminator.
    pressKey(host, tic_key_up, 0);
    hostTick(host);

    assert(host->console->input.pos <= ConsoleRow - 2);
    assert(memcmp(host->console->input.text, command, host->console->input.pos) == 0);

    free(Clipboard);
    Clipboard = NULL;
    hostFree(host);

    puts("history at buffer end ok");
}

// The prompt at the buffer's last row holds one line: a paste that would push
// the input's end past the buffer is refused, not written out of bounds.
static void testPasteAtBufferEnd(void)
{
    Host* host = hostNew(NULL);
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    fillToBufferEnd(host, "fill the console buffer to its last row");

    static char line[ConsoleRow - 1];
    memset(line, 'b', sizeof line - 1);

    tic_sys_clipboard_set(line);
    pressKey(host, tic_key_v, tic_key_ctrl);
    hostTick(host);

    assert(host->console->input.pos == ConsoleRow - 2);
    assert(host->console->input.text[ConsoleRow - 2] == '\0');

    // One cell into the line, a paste would move the terminator past the buffer.
    pressKey(host, tic_key_left, 0);
    hostTick(host);

    tic_sys_clipboard_set("x");
    pressKey(host, tic_key_v, tic_key_ctrl);
    hostTick(host);

    assert(host->console->input.pos == ConsoleRow - 3);
    assert(host->console->input.text[ConsoleRow - 2] == '\0');

    free(Clipboard);
    Clipboard = NULL;
    hostFree(host);

    puts("paste at buffer end ok");
}

static void testExportHelp(void)
{
    Host* host = hostNew("export help smoke.md");
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    hostTick(host);

    s32 size = 0;
    char* raw = fs_read(tic_fs_path(host->fs, "smoke.md"), &size);
    assert(raw);

    char* text = malloc(size + 1);
    memcpy(text, raw, size);
    text[size] = '\0';
    free(raw);

    s32 sections = 0, paragraphs = 0, refs = 0, tables = 0;

    for(const char* at = text; (at = strstr(at, "## Fill patterns")); at++)
        sections++;
    for(const char* at = text; (at = strstr(at, "The color may pack a fill pattern")); at++)
        paragraphs++;
    for(const char* at = text; (at = strstr(at, "see [Fill patterns](#fill-patterns)")); at++)
        refs++;
    for(const char* at = text; (at = strstr(at, "Ordered-dither masks by coverage:")); at++)
        tables++;

    assert(sections == 1);
    assert(paragraphs == 1);
    assert(refs == 12);
    assert(tables == 1);
    assert(strstr(text, "masks by coverage:\n\n| Coverage | Mask |"));
    assert(strstr(text, "| 1/16 | `0x0001` |"));
    assert(strstr(text, "| 15/16 | `0xEFFF` |"));
    assert(!strstr(text, "$FILL_PATTERNS$"));

    // The platform-only commands are in the document, after the table.
    const char* commands = strstr(text, "## Console commands");
    const char* note = strstr(text, "also have `add <file>`");
    const char* api = strstr(text, "## API functions");
    assert(commands && note && api && commands < note && note < api);

    free(text);
    tic_fs_delfile(host->fs, "smoke.md");

    hostFree(host);
}

// The console asks the current script where an error sits: this one places
// "line 8" and nothing else. A NULL hook is a language that cannot place them.
static s32 placedErrorLine(tic_mem* memory, const char* text)
{
    (void)memory;
    return strstr(text, "line 8") ? 8 : 0;
}

static const tic_script PlacedScript =
    {
        .id = 200,
        .name = "placed",
        .fileExtension = ".placed",
        .singleComment = "--",
        .errorLine = placedErrorLine,
};

static const tic_script UnplacedScript =
    {
        .id = 201,
        .name = "unplaced",
        .fileExtension = ".unplaced",
        .singleComment = "--",
};

// A pointer point in the console's own coordinates, as the studio ticks them.
static void mouseAt(Host* host, tic_point point, bool click)
{
    host->tic->ram->input.mouse.x = point.x + TIC80_OFFSET_LEFT;
    host->tic->ram->input.mouse.y = point.y + TIC80_OFFSET_TOP;
    host->mouse[tic_mouse_left].click = click;
    host->mouse[tic_mouse_left].start = point;
    host->mouse[tic_mouse_left].end = point;
}

// A placed error is a target: a click inside its block asks for the code
// editor at the line; a click outside, a drag and an unplaced error do not.
static void testErrorLink(void)
{
    Host* host = hostNew(NULL);

    tic_add_script(&PlacedScript);
    tic_add_script(&UnplacedScript);
    host->tic->cart.lang = PlacedScript.id;

    ConsoleAsk ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    // The first frame's demo load zeroes the cart, its language included: the
    // test's script is the one that answers the error.
    host->tic->cart.lang = PlacedScript.id;

    console_error(host->console, "line 8: boom");
    assert(host->console->errors.count == 1);
    assert(host->console->errors.line == 8);
    assert(console_error_line(host->console) == 8);

    ConsoleErrorLink link = host->console->errors.items[0];

    assert(link.line == 8);
    assert(link.size > 0);

    {
        s32 row = link.block / ConsoleRow;
        host->console->scroll.pos = row > 2 ? row - 2 : 0;

        tic_point inside =
            {
                (link.block % ConsoleRow) * TIC_FONT_WIDTH,
                (row - host->console->scroll.pos) * (TIC_FONT_HEIGHT + 1),
            };

        mouseAt(host, inside, true);
        ask = hostTick(host);
        assert(ask.kind == CONSOLE_ASK_CODE);
        assert(ask.line == 8);
        hostAnswer(host, (ConsoleAnswer){0});

        // The whole block is the target, its last cell included.
        {
            s32 last = link.block + link.size - 1;
            s32 endRow = last / ConsoleRow;
            tic_point end =
                {
                    (last % ConsoleRow) * TIC_FONT_WIDTH,
                    (endRow - host->console->scroll.pos) * (TIC_FONT_HEIGHT + 1),
                };

            mouseAt(host, end, true);
            ask = hostTick(host);
            assert(ask.kind == CONSOLE_ASK_CODE);
            assert(ask.line == 8);
            hostAnswer(host, (ConsoleAnswer){0});
        }

        // A click outside the block asks nothing.
        mouseAt(host, (tic_point){0, 0}, true);
        ask = hostTick(host);
        assert(ask.kind == CONSOLE_ASK_NONE);

        // A drag inside the block is a selection, not a click.
        host->mouse[tic_mouse_left].start = inside;
        host->mouse[tic_mouse_left].end = (tic_point){inside.x + 4, inside.y};
        host->mouse[tic_mouse_left].click = true;
        host->tic->ram->input.mouse.x = inside.x + 4 + TIC80_OFFSET_LEFT;
        host->tic->ram->input.mouse.y = inside.y + TIC80_OFFSET_TOP;
        ask = hostTick(host);
        assert(ask.kind == CONSOLE_ASK_NONE);

        // A drag from inside to outside is a selection, not a click.
        host->mouse[tic_mouse_left].start = inside;
        host->mouse[tic_mouse_left].end = (tic_point){0, 0};
        host->mouse[tic_mouse_left].click = true;
        host->tic->ram->input.mouse.x = TIC80_OFFSET_LEFT;
        host->tic->ram->input.mouse.y = TIC80_OFFSET_TOP;
        ask = hostTick(host);
        assert(ask.kind == CONSOLE_ASK_NONE);

        // A pending ask keeps the click away from the code editor.
        host->console->ask = (ConsoleAsk){.kind = CONSOLE_ASK_MENU};
        mouseAt(host, inside, true);
        ask = hostTick(host);
        assert(ask.kind == CONSOLE_ASK_MENU);
        hostAnswer(host, (ConsoleAnswer){0});

        // An ask being served does too.
        host->console->waiting = true;
        mouseAt(host, inside, true);
        ask = hostTick(host);
        assert(ask.kind == CONSOLE_ASK_NONE);
        host->console->waiting = false;

        // The menubar's pointer never jumps.
        host->view.pointerOwned = true;
        mouseAt(host, inside, true);
        ask = hostTick(host);
        assert(ask.kind == CONSOLE_ASK_NONE);
        host->view.pointerOwned = false;
    }

    // An error the binding cannot place clears the line and adds no link.
    console_error(host->console, "nothing here");
    assert(host->console->errors.count == 1);
    assert(host->console->errors.line == 0);
    assert(console_error_line(host->console) == 0);

    console_clear_errors(host->console);
    assert(host->console->errors.count == 0);

    hostFree(host);

    // A language without the hook offers no target at all.
    host = hostNew(NULL);
    host->tic->cart.lang = UnplacedScript.id;

    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});

    host->tic->cart.lang = UnplacedScript.id;

    console_error(host->console, "line 8: boom");
    assert(host->console->errors.count == 0);
    assert(console_error_line(host->console) == 0);

    mouseAt(host, (tic_point){10, 10}, true);
    ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_NONE);

    hostFree(host);
}

// The console's file commands over a fake filesystem: each operation is a
// scripted answer, held until the test pumps it (or answered inline).
typedef enum
{
    FakeList,
    FakeLoad,
    FakeStat,
    FakeDelete,
    FakeMkdir,
    FakeOpen,
    FakeSave,
} FakeKind;

typedef struct FakeOp
{
    struct FakeOp* next;
    FakeKind kind;
    char path[TICNAME_MAX];

    fs_list_item_cb onItem;
    fs_list_done_cb onListDone;
    fs_load_done_cb onLoadDone;
    fs_stat_done_cb onStatDone;
    fs_done_cb onDone;
    fs_save_done_cb onSaveDone;
    void* data;
} FakeOp;

static struct
{
    FakeOp* head;
    FakeOp* tail;
    s32 pending;
    bool inlineAnswers;

    fs_result result;
    fs_item item;
    char itemName[TICNAME_MAX];
    char loadName[TICNAME_MAX];
    const u8* bytes;
    s32 size;
    char stored[TICNAME_MAX];
    fs_item items[8];
    char names[8][TICNAME_MAX];
    s32 count;
    fs_usage usage;
    bool hasUsage;
} Fake;

static void fakeReset(void)
{
    assert(Fake.head == NULL);
    memset(&Fake, 0, sizeof Fake);
}

static void fakeList(fs_result result, const char* const* names, const bool* dirs, s32 count)
{
    Fake.result = result;
    Fake.count = count;

    for(s32 i = 0; i < count && i < (s32)COUNT_OF(Fake.items); i++)
    {
        snprintf(Fake.names[i], sizeof Fake.names[i], "%s", names[i]);
        Fake.items[i] = (fs_item){Fake.names[i], NULL, dirs[i], -1, 0, 0};
    }
}

static void fakeUsage(s32 count, s32 maxCount, s64 bytes, s64 maxBytes)
{
    Fake.hasUsage = true;
    Fake.usage = (fs_usage){true, count, maxCount, bytes, maxBytes};
}

static void fakeStatResult(fs_result result, const char* name, bool dir)
{
    Fake.result = result;
    snprintf(Fake.itemName, sizeof Fake.itemName, "%s", name);
    Fake.item = (fs_item){Fake.itemName, NULL, dir, -1, 0, 0};
}

static void fakeLoadResult(fs_result result, const char* name, const u8* bytes, s32 size)
{
    Fake.result = result;
    snprintf(Fake.loadName, sizeof Fake.loadName, "%s", name);
    Fake.bytes = bytes;
    Fake.size = size;
}

static void fakeDone(fs_result result)
{
    Fake.result = result;
}

static FakeOp* fakePush(FakeKind kind, const char* path, void* data)
{
    FakeOp* op = calloc(1, sizeof(FakeOp));
    assert(op);

    op->kind = kind;
    snprintf(op->path, sizeof op->path, "%s", path);
    op->data = data;

    if(Fake.tail)
        Fake.tail->next = op;
    else
        Fake.head = op;

    Fake.tail = op;
    Fake.pending++;

    return op;
}

static void fakeServe(FakeOp* op)
{
    fs_result result = Fake.result;

    switch(op->kind)
    {
        case FakeList:
            if(result.code == FS_OK)
                for(s32 i = 0; i < Fake.count; i++)
                    if(!op->onItem(&Fake.items[i], op->data))
                        break;

            op->onListDone(Fake.hasUsage ? &Fake.usage : NULL, result, op->data);
            break;

        case FakeLoad:
            op->onLoadDone(Fake.loadName, Fake.bytes, Fake.size, result, op->data);
            break;

        case FakeStat:
            op->onStatDone(result.code == FS_OK ? &Fake.item : NULL, result, op->data);
            break;

        case FakeDelete:
        case FakeMkdir:
        case FakeOpen:
            op->onDone(result, op->data);
            break;

        case FakeSave:
            op->onSaveDone(Fake.stored, result, op->data);
            break;
    }
}

static bool fakePump(void)
{
    FakeOp* op = Fake.head;

    if(!op)
        return false;

    Fake.head = op->next;

    if(!Fake.head)
        Fake.tail = NULL;

    Fake.pending--;
    fakeServe(op);

    free(op);
    return true;
}

static void fakeOpDone(FakeKind kind, void* data, fs_done_cb done)
{
    fakePush(kind, "", data)->onDone = done;

    if(Fake.inlineAnswers)
        fakePump();
}

static void fakeListOp(tic_fs* fs, const char* path, fs_list_item_cb onItem, fs_list_done_cb onDone, void* data)
{
    (void)fs;
    FakeOp* op = fakePush(FakeList, path, data);
    op->onItem = onItem;
    op->onListDone = onDone;

    if(Fake.inlineAnswers)
        fakePump();
}

static void fakeLoadOp(tic_fs* fs, const char* path, s32 token, fs_load_done_cb onDone, void* data)
{
    (void)fs;
    (void)token;
    fakePush(FakeLoad, path, data)->onLoadDone = onDone;

    if(Fake.inlineAnswers)
        fakePump();
}

static void fakeSaveOp(tic_fs* fs, const char* path, const void* bytes, s32 size, fs_save_done_cb onDone, void* data)
{
    (void)fs;
    (void)bytes;
    (void)size;
    fakePush(FakeSave, path, data)->onSaveDone = onDone;

    if(Fake.inlineAnswers)
        fakePump();
}

static void fakeDeleteOp(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    (void)fs;
    fakeOpDone(FakeDelete, data, onDone);
    (void)path;
}

static void fakeStatOp(tic_fs* fs, const char* path, fs_stat_done_cb onDone, void* data)
{
    (void)fs;
    fakePush(FakeStat, path, data)->onStatDone = onDone;

    if(Fake.inlineAnswers)
        fakePump();
}

static void fakeMkdirOp(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    (void)fs;
    fakeOpDone(FakeMkdir, data, onDone);
    (void)path;
}

static void fakeOpenOp(tic_fs* fs, const char* path, fs_done_cb onDone, void* data)
{
    (void)fs;
    fakeOpDone(FakeOpen, data, onDone);
    (void)path;
}

static void fakeCoverOp(tic_fs* fs, const char* path, s32 token, fs_cover_done_cb onDone, void* data)
{
    (void)fs;
    (void)path;
    (void)token;
    onDone(NULL, 0, (fs_result){FS_NOT_FOUND, "no cover"}, data);
}

static const fs_mount_ops FakeMount = {
    .list = fakeListOp,
    .load = fakeLoadOp,
    .save = fakeSaveOp,
    .delete = fakeDeleteOp,
    .stat = fakeStatOp,
    .mkdir = fakeMkdirOp,
    .openfolder = fakeOpenOp,
    .cover = fakeCoverOp,
};

static Host* fakeHost(const char* cmd, bool inlineAnswers)
{
    Host* host = hostNew(cmd);

    fakeReset();
    Fake.inlineAnswers = inlineAnswers;
    tic_fs_set_mount(host->fs, &FakeMount);

    return host;
}

// The first frame loads the language's demo cart and asks for its name.
static void firstFrame(Host* host)
{
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});
}

// `dir` prints the items, the mount's optional usage line and the prompt, the
// same code path for a local or a remote listing.
static void testFakeDir(void)
{
    static const char* names[] = {"sub", "cart.tic"};
    static const bool dirs[] = {true, false};

    {
        Host* host = fakeHost("dir", false);
        firstFrame(host);

        hostTick(host);
        assert(Fake.pending == 1);

        fakeList((fs_result){FS_OK, NULL}, names, dirs, 2);
        fakeUsage(2, 10, 100, 1000);
        assert(fakePump());

        assert(said(host, "[sub]"));
        assert(said(host, "cart.tic"));
        assert(said(host, "2/10 carts, 100 bytes/1000 bytes"));
        assert(promptAtInput(host));

        hostFree(host);
    }

    {
        // A mount with no usage numbers leaves the line out.
        Host* host = fakeHost("dir", false);
        firstFrame(host);

        hostTick(host);
        fakeList((fs_result){FS_OK, NULL}, names, dirs, 2);
        assert(fakePump());

        assert(said(host, "[sub]"));
        assert(said(host, "cart.tic"));
        assert(!said(host, "carts,"));
        assert(promptAtInput(host));

        hostFree(host);
    }
}

static void testFakeCd(void)
{
    Host* host = fakeHost("cd sub & cd nope & cd cart.tic", false);
    firstFrame(host);

    hostTick(host);
    fakeStatResult((fs_result){FS_OK, NULL}, "sub", true);
    assert(fakePump());
    assert(said(host, "sub>"));

    hostTick(host);
    fakeStatResult((fs_result){FS_NOT_FOUND, "not found"}, "nope", false);
    assert(fakePump());
    assert(said(host, "not found"));

    hostTick(host);
    fakeStatResult((fs_result){FS_OK, NULL}, "cart.tic", false);
    assert(fakePump());
    assert(said(host, "not a folder"));

    hostFree(host);
}

// A refused delete shows the mount's message and changes nothing.
static void testFakeDelRefused(void)
{
    Host* host = fakeHost("del cart.tic", false);
    firstFrame(host);

    ConsoleAsk ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CONFIRM);
    hostAnswer(host, (ConsoleAnswer){.yes = true});

    fakeStatResult((fs_result){FS_OK, NULL}, "cart.tic", false);
    assert(fakePump());
    assert(Fake.pending == 1);

    fakeDone((fs_result){FS_DENIED, "access denied"});
    assert(fakePump());

    assert(said(host, "access denied"));
    assert(promptAtInput(host));

    hostFree(host);
}

static void testFakeMkdir(void)
{
    Host* host = fakeHost("mkdir sub & mkdir sub", false);
    firstFrame(host);

    hostTick(host);
    fakeDone((fs_result){FS_OK, NULL});
    assert(fakePump());
    assert(said(host, "created [sub] folder :)"));

    hostTick(host);
    fakeDone((fs_result){FS_IO, "the folder exists"});
    assert(fakePump());
    assert(said(host, "the folder exists"));

    hostFree(host);
}

static void testFakeFolder(void)
{
    Host* host = fakeHost("folder", false);
    firstFrame(host);

    hostTick(host);
    fakeDone((fs_result){FS_UNSUPPORTED, "not supported on the site"});
    assert(fakePump());

    assert(said(host, "Storage path:"));
    assert(said(host, "not supported on the site"));

    hostFree(host);
}

// One outstanding filesystem operation per command: the next command waits for
// the answer, and a pending save keeps a file command from starting.
static void testFakePending(void)
{
    static const char* names[] = {"cart.tic"};
    static const bool dirs[] = {false};

    {
        Host* host = fakeHost("dir & dir", false);
        firstFrame(host);

        hostTick(host);
        assert(Fake.pending == 1);

        hostTick(host); // the second dir must wait for the first answer
        assert(Fake.pending == 1);

        fakeList((fs_result){FS_OK, NULL}, names, dirs, 1);
        assert(fakePump());
        assert(Fake.pending == 0);

        hostTick(host); // the first command is done; the second starts
        assert(Fake.pending == 1);

        fakeList((fs_result){FS_OK, NULL}, names, dirs, 1);
        assert(fakePump());
        assert(Fake.pending == 0);

        hostFree(host);
    }

    {
        Host* host = fakeHost("save smoke & dir", false);
        firstFrame(host);

        // The save checks its target through the filesystem first.
        hostTick(host);
        assert(Fake.pending == 1);
        fakeStatResult((fs_result){FS_NOT_FOUND, "not found"}, "smoke", false);
        assert(fakePump());
        assert(Fake.pending == 1);
        fakeStatResult((fs_result){FS_NOT_FOUND, "not found"}, "smoke.tic", false);
        assert(fakePump());

        ConsoleAsk save = hostTick(host);
        assert(save.kind == CONSOLE_ASK_CART_SAVE);
        assert(strcmp(save.name, "smoke") == 0);

        hostTick(host); // the pending save refuses the dir
        assert(Fake.pending == 0);

        hostAnswer(host, (ConsoleAnswer){.result = {FS_OK, NULL}, .name = "smoke.tic"});

        hostTick(host); // the save answered; now the dir starts
        assert(Fake.pending == 1);
        fakeList((fs_result){FS_OK, NULL}, names, dirs, 1);
        assert(fakePump());

        hostFree(host);
    }
}

// A local mount answers inline: the command completes inside its own tick.
static void testFakeInline(void)
{
    static const char* names[] = {"cart.tic"};
    static const bool dirs[] = {false};

    Host* host = fakeHost("dir", true);
    firstFrame(host);

    fakeList((fs_result){FS_OK, NULL}, names, dirs, 1);
    hostTick(host);

    assert(Fake.pending == 0);
    assert(said(host, "cart.tic"));
    assert(promptAtInput(host));

    hostFree(host);
}

// A load answers through the one call and asks for the resolved name; a local
// mount answers inside the command's tick.
static void testFakeLoad(void)
{
    Host* host = fakeHost("load cart.tic", true);
    firstFrame(host);

    static tic_cartridge cart;
    memset(&cart, 0, sizeof cart);
    tic_tool_poke4(cart.bank0.tiles.data[0].data, 0, 0x7);

    u8 buffer[TIC_CART_SAVE_SIZE];
    s32 size = tic_cart_save(&cart, buffer);
    assert(size > 0);

    fakeLoadResult((fs_result){FS_OK, NULL}, "cart.tic", buffer, size);
    ConsoleAsk ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    assert(strcmp(ask.name, "cart.tic") == 0);
    hostAnswer(host, (ConsoleAnswer){.name = "cart.tic"});

    assert(said(host, "cart cart.tic loaded!"));
    assert(promptAtInput(host));

    hostFree(host);
}

// A session that ended points at signing in, whatever the command.
static void testFakeSession(void)
{
    Host* host = fakeHost("dir", false);
    firstFrame(host);

    hostTick(host);
    fakeList((fs_result){FS_SESSION, "the session ended"}, NULL, NULL, 0);
    assert(fakePump());

    assert(said(host, "the session ended, please sign in"));

    hostFree(host);
}

// ---- the shelf in the console ----

#define SHELF_START_JSON       "{\"device_code\":\"dev-code\",\"user_code\":\"ABCD-EFGH\",\"verification_uri\":\"https://dev.tic80.com/link\",\"expires_in\":600,\"interval\":1}"
#define SHELF_START_PROD_JSON  "{\"device_code\":\"dev-code\",\"user_code\":\"ABCD-EFGH\",\"verification_uri\":\"https://tic80.com/link\",\"expires_in\":600,\"interval\":1}"
#define SHELF_START_QUERY_JSON "{\"device_code\":\"dev-code\",\"user_code\":\"ABCD-EFGH\",\"verification_uri\":\"https://tic80.com/link?x=1\",\"expires_in\":600,\"interval\":1}"
#define SHELF_START_FIT_JSON   "{\"device_code\":\"dev-code\",\"user_code\":\"ABCDEF\",\"verification_uri\":\"https://tic80.com/link\",\"expires_in\":600,\"interval\":1}"
#define SHELF_START_EDGE_JSON  "{\"device_code\":\"dev-code\",\"user_code\":\"ABCDEFG\",\"verification_uri\":\"https://tic80.com/link\",\"expires_in\":600,\"interval\":1}"
#define SHELF_APPROVED_JSON    "{\"status\":\"approved\",\"token\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\",\"user\":\"member\"}"
#define SHELF_CARTS_JSON       "{\"carts\":[{\"key\":\"my-game\",\"title\":\"My Game\",\"author\":\"Me\",\"lang\":\"lua\",\"size\":123,\"created\":1,\"updated\":1794940745061}],\"count\":1,\"bytes\":123,\"max_count\":100,\"max_bytes\":33554432}"

static const char* consoleRoot(void)
{
    static char root[TICNAME_MAX];
    snprintf(root, sizeof root, "/tmp/tic80-console-XXXXXX");
    assert(mkdtemp(root));
    return root;
}

static void hostBoot(Host* host)
{
    ConsoleAsk ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    hostAnswer(host, (ConsoleAnswer){.name = ""});
}

// The site's root listing a cd into the shelf asks for; the parser adds the
// shelf row to an empty answer.
static void answerSiteRoot(Host* host)
{
    for(s32 i = 0; i < 8 && !netCallback; i++)
        hostTick(host);

    assert(netCallback);
    assert(strcmp(netUrl, "/json?fn=dir&path=") == 0);

    answerNetDone("{\"folders\":[],\"files\":[]}", (s32)strlen("{\"folders\":[],\"files\":[]}"));
}

// The command that enters the site and then its shelf folder.
static void shelfCommand(char* command, s32 size, const char* rest)
{
    snprintf(command, size, "cd /%s & cd shelf & %s", TIC_HOST, rest);
}

// The first frame of a session: the launch asks for the cart's name.
static void hostFreeEx(Host* host)
{
    tic_fs_deldir(host->fs, "");
    hostFree(host);
}

// A prompt printed before the browser moved the working directory is refreshed
// when the console comes back.
static void testPromptRefresh(void)
{
    Host* host = hostNewAt(consoleRoot(), "cd /" TIC_HOST);
    hostBoot(host);

    for(s32 i = 0; i < 8 && !said(host, TIC_HOST ">"); i++)
        hostTick(host);

    assert(said(host, TIC_HOST ">"));

    tic_fs_changedir(host->fs, TIC_SHELF_DIR);
    console_refresh(host->console);
    assert(said(host, TIC_HOST "/" TIC_SHELF_DIR ">"));

    hostFree(host);
    puts("prompt refresh ok");
}

static void onPairingNoop(account_pairing_state state, const char* text, void* data)
{
    (void)state;
    (void)text;
    (void)data;
}

// signIn pairs through the fake transport before any command runs.
static void signIn(Host* host)
{
    assert(tic_account_login(host->account, onPairingNoop, NULL));
    assert(requestHeld());
    answerRequest(201, SHELF_START_JSON);

    tic_account_update(host->account, 1000);
    assert(requestHeld());
    answerRequest(200, SHELF_APPROVED_JSON);

    assert(tic_account_signedin(host->account));
}

// The link the console recorded is the one drawn, and it is under the cursor.
static void assertLoginLink(Host* host, const char* url)
{
    s32 length = (s32)strlen(url);

    assert(host->console->login.urlSize == length);
    assert(host->console->login.urlBlock >= 0);
    assert(memcmp(host->console->text + host->console->login.urlBlock, url, length) == 0);
    assert(said(host, url));
    assert(!said(host, "enter the code"));
}

// The login command prints the link with the code in it, polls, and reports
// the member.
static void testShelfLogin(void)
{
    Host* host = hostNewAt(consoleRoot(), "login");
    hostBoot(host);

    hostTick(host);
    assert(requestHeld());
    assert(requestMethod == net_method_post);
    assert(strcmp(requestUrl, "/api/v1/client/device") == 0);

    answerRequest(201, SHELF_START_JSON);
    assertLoginLink(host, "https://dev.tic80.com/link?code=ABCD-EFGH");
    assert(said(host, "ESC to cancel"));

    for(s32 i = 0; i < 120 && !requestHeld(); i++)
        hostTick(host);

    assert(requestHeld());
    assert(strcmp(requestUrl, "/api/v1/client/device/dev-code") == 0);

    answerRequest(200, SHELF_APPROVED_JSON);
    assert(said(host, "signed in as"));
    assert(said(host, "member"));

    hostFreeEx(host);
    puts("console shelf login ok");
}

// A link that does not fit after "open" moves to its own line, and a link that
// already has a query takes the code with `&`; the recorded block starts where
// the link is drawn.
static void testShelfLoginLinks(void)
{
    static const struct
    {
        const char* start;
        const char* url;
    } Cases[] = {
        {SHELF_START_FIT_JSON, "https://tic80.com/link?code=ABCDEF"},          // 34: after the space
        {SHELF_START_EDGE_JSON, "https://tic80.com/link?code=ABCDEFG"},        // 35: its own line
        {SHELF_START_PROD_JSON, "https://tic80.com/link?code=ABCD-EFGH"},      // 37: its own line
        {SHELF_START_QUERY_JSON, "https://tic80.com/link?x=1&code=ABCD-EFGH"}, // an existing query
    };

    for(s32 i = 0; i < COUNT_OF(Cases); i++)
    {
        Host* host = hostNewAt(consoleRoot(), "login");
        hostBoot(host);

        hostTick(host);
        assert(requestHeld());
        answerRequest(201, Cases[i].start);
        assertLoginLink(host, Cases[i].url);

        tic_account_cancel_login(host->account);
        hostFreeEx(host);
    }

    puts("console shelf links ok");
}

static void testShelfLoginDenied(void)
{
    Host* host = hostNewAt(consoleRoot(), "login");
    hostBoot(host);

    hostTick(host);
    answerRequest(201, SHELF_START_JSON);

    for(s32 i = 0; i < 120 && !requestHeld(); i++)
        hostTick(host);

    answerRequest(200, "{\"status\":\"denied\"}");
    assert(said(host, "the pairing was denied"));
    assert(!tic_account_signedin(host->account));

    hostFreeEx(host);
    puts("console shelf denied ok");
}

static void testShelfLogout(void)
{
    Host* host = hostNewAt(consoleRoot(), "logout");
    signIn(host);

    hostBoot(host);
    hostTick(host);

    assert(requestHeld());
    assert(requestMethod == net_method_delete);
    assert(strcmp(requestUrl, "/api/v1/client/token") == 0);
    assert(strncmp(requestAuthorization, "Bearer ", 7) == 0);
    assert(said(host, "signed out"));
    assert(!tic_account_signedin(host->account));

    answerRequest(200, "{\"ok\":true}");
    hostFreeEx(host);
    puts("console shelf logout ok");
}

// The listing shows the keys with the cart extension and the server's usage.
// The demo hint belongs to a local folder; the shelf does not take the command.
static void testDemoHint(void)
{
    {
        Host* host = hostNewAt(consoleRoot(), "mkdir empty & cd empty & dir");
        hostBoot(host);

        for(s32 i = 0; i < 8 && !said(host, "use DEMO"); i++)
            hostTick(host);

        assert(said(host, "use DEMO"));
        hostFreeEx(host);
    }

    {
        char command[TICNAME_MAX];
        shelfCommand(command, sizeof command, "dir");

        Host* host = hostNewAt(consoleRoot(), command);
        signIn(host);
        hostBoot(host);
        answerSiteRoot(host);

        for(s32 i = 0; i < 8 && !requestHeld(); i++)
            hostTick(host);

        assert(requestHeld());
        answerRequest(200, "{\"carts\":[],\"count\":0,\"bytes\":0,\"max_count\":100,\"max_bytes\":33554432}");

        assert(said(host, "0/100 carts"));
        assert(!said(host, "use DEMO"));

        hostFreeEx(host);
    }

    puts("demo hint ok");
}

static void testShelfDir(void)
{
    char command[TICNAME_MAX];
    shelfCommand(command, sizeof command, "dir");

    Host* host = hostNewAt(consoleRoot(), command);
    signIn(host);

    hostBoot(host);
    answerSiteRoot(host);

    for(s32 i = 0; i < 8 && !requestHeld(); i++)
        hostTick(host);

    assert(requestHeld());
    assert(requestMethod == net_method_get);
    assert(strcmp(requestUrl, "/api/v1/client/shelf") == 0);
    assert(strcmp(requestAuthorization, "Bearer 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef") == 0);

    answerRequest(200, SHELF_CARTS_JSON);

    assert(said(host, "my-game.tic"));
    assert(!said(host, "My Game"));
    assert(said(host, "1/100 carts"));
    assert(said(host, "123 bytes/32 MB"));

    hostFreeEx(host);
    puts("console shelf dir ok");
}

// The filesystem root lists the site only; the site's root names the mount
// [shelf] signed in and signed out alike.
static void testShelfRootListing(void)
{
    char site[TICNAME_MAX + 3];
    snprintf(site, sizeof site, "[%s]", TIC_HOST);

    for(s32 account = 0; account < 2; account++)
    {
        Host* host = hostNewAt(consoleRoot(), "dir");

        if(account)
            signIn(host);

        hostBoot(host);
        hostTick(host);

        assert(said(host, site));
        assert(!said(host, "[shelf]"));

        hostFreeEx(host);
    }

    for(s32 account = 0; account < 2; account++)
    {
        char command[TICNAME_MAX + 16];
        snprintf(command, sizeof command, "cd /%s & dir", TIC_HOST);

        Host* host = hostNewAt(consoleRoot(), command);

        if(account)
            signIn(host);

        hostBoot(host);
        answerSiteRoot(host);

        assert(said(host, "[shelf]"));

        hostFreeEx(host);
    }

    puts("console shelf root ok");
}

// Signed out, the site's root lists the shelf and the mount can be entered;
// its listing answers the sign-in hint.
static void testShelfRootSignedOut(void)
{
    char command[TICNAME_MAX];
    shelfCommand(command, sizeof command, "dir");

    Host* host = hostNewAt(consoleRoot(), command);
    hostBoot(host);
    answerSiteRoot(host);

    for(s32 i = 0; i < 8 && !said(host, "the shelf is not signed in"); i++)
        hostTick(host);

    assert(said(host, "the shelf is not signed in"));
    assert(said(host, "login"));
    assert(!requestHeld());

    char dir[TICNAME_MAX];
    tic_fs_dir(host->fs, dir);
    assert(strcmp(dir, TIC_HOST "/" TIC_SHELF_DIR) == 0);

    hostFreeEx(host);
    puts("console shelf signed out ok");
}

static void testShelfDelete(void)
{
    char command[TICNAME_MAX];
    shelfCommand(command, sizeof command, "del my-game");

    Host* host = hostNewAt(consoleRoot(), command);
    signIn(host);

    hostBoot(host);
    answerSiteRoot(host);

    ConsoleAsk ask = {0};

    for(s32 i = 0; i < 8 && ask.kind == CONSOLE_ASK_NONE; i++)
        ask = hostTick(host); // del asks for confirmation

    assert(ask.kind == CONSOLE_ASK_CONFIRM);
    hostAnswer(host, (ConsoleAnswer){.yes = true});

    for(s32 i = 0; i < 8 && !requestHeld(); i++)
        hostTick(host);

    assert(requestHeld());
    assert(requestMethod == net_method_delete);
    assert(strcmp(requestUrl, "/api/v1/client/shelf/my-game") == 0);

    answerRequest(200, "{\"count\":0,\"bytes\":0,\"max_count\":100,\"max_bytes\":33554432}");

    assert(said(host, "deleted"));
    assert(said(host, "0/100 carts"));

    hostFreeEx(host);
    puts("console shelf delete ok");
}

static void testShelfLoad(void)
{
    char command[TICNAME_MAX];
    shelfCommand(command, sizeof command, "load my-game.tic");

    Host* host = hostNewAt(consoleRoot(), command);
    signIn(host);

    hostBoot(host);
    answerSiteRoot(host);

    for(s32 i = 0; i < 8 && !requestHeld(); i++)
        hostTick(host);

    assert(requestHeld());
    assert(requestMethod == net_method_get);
    assert(strcmp(requestUrl, "/api/v1/client/shelf/my-game/cart.tic") == 0);

    u8 buffer[TIC_CART_SAVE_SIZE];
    s32 size = tic_cart_save(&host->tic->cart, buffer);
    assert(size > 0);
    answerRequestBytes(200, buffer, size);

    ConsoleAsk ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_CART_LOADED);
    assert(strcmp(ask.name, "my-game.tic") == 0);

    hostFreeEx(host);
    puts("console shelf load ok");
}

static void testShelfLoadMissing(void)
{
    char command[TICNAME_MAX];
    shelfCommand(command, sizeof command, "load gone");

    Host* host = hostNewAt(consoleRoot(), command);
    signIn(host);

    hostBoot(host);
    answerSiteRoot(host);

    for(s32 i = 0; i < 8 && !requestHeld(); i++)
        hostTick(host);

    answerRequest(404, "{\"error\":\"No such cart.\"}");
    assert(said(host, "No such cart."));

    hostFreeEx(host);
    puts("console shelf load missing ok");
}

// The save ask is the host's, and it stays pending until the answer comes.
static void testShelfSave(void)
{
    char command[TICNAME_MAX];
    shelfCommand(command, sizeof command, "save my-cart & dir");

    Host* host = hostNewAt(consoleRoot(), command);
    signIn(host);

    hostBoot(host);
    answerSiteRoot(host);

    ConsoleAsk ask = {0};

    for(s32 i = 0; i < 8 && ask.kind == CONSOLE_ASK_NONE; i++)
        ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CART_SAVE);
    assert(ask.name && strcmp(ask.name, "my-cart") == 0);

    // The queued dir waits for the save's answer.
    hostTick(host);
    assert(!requestHeld());

    hostAnswer(host, (ConsoleAnswer){
                         .result = {FS_OK, "created on the shelf, 1/100 carts, 123 bytes/32 MB"},
                         .name = "my-cart",
                     });

    assert(said(host, "cart my-cart saved!"));
    assert(said(host, "created on the shelf"));
    assert(said(host, "1/100 carts"));

    hostFreeEx(host);
    puts("console shelf save ok");
}

// A 401 ends the session and the next listing points at login.
static void testShelfDirErrors(void)
{
    char command[TICNAME_MAX];
    shelfCommand(command, sizeof command, "dir");

    Host* host = hostNewAt(consoleRoot(), command);
    signIn(host);

    hostBoot(host);
    answerSiteRoot(host);

    for(s32 i = 0; i < 8 && !requestHeld(); i++)
        hostTick(host);

    answerRequest(401, "{\"error\":\"invalid or expired token\"}");

    assert(said(host, "the session ended, please sign in"));
    assert(!tic_account_signedin(host->account));

    hostFreeEx(host);
    puts("console shelf 401 ok");
}

// A missing file on the site keeps the stat's answer, as before: the delete
// never runs and its refusal does not replace the message.
static void testDelMissingSite(void)
{
    Host* host = hostNewAt(consoleRoot(), "del missing");
    tic_fs_changedir(host->fs, TIC_HOST);

    hostBoot(host);

    ConsoleAsk ask = {0};

    for(s32 i = 0; i < 4 && ask.kind == CONSOLE_ASK_NONE; i++)
        ask = hostTick(host);

    assert(ask.kind == CONSOLE_ASK_CONFIRM);
    hostAnswer(host, (ConsoleAnswer){.yes = true});

    for(s32 i = 0; i < 4 && !netCallback; i++)
        hostTick(host);

    assert(netCallback);
    answerNetDone("{\"folders\":[],\"files\":[]}", (s32)strlen("{\"folders\":[],\"files\":[]}"));

    assert(said(host, "not found"));
    assert(!said(host, "access denied"));

    hostFreeEx(host);
    puts("console del missing ok");
}

// The site enters by its absolute name too, from the root and with the
// account's state playing no part.
static void testSiteAbsoluteCd(void)
{
    char command[TICNAME_MAX + 8];
    snprintf(command, sizeof command, "cd /%s & dir", TIC_HOST);

    for(s32 account = 0; account < 2; account++)
    {
        Host* host = hostNewAt(consoleRoot(), command);

        if(account)
            signIn(host);

        hostBoot(host);

        for(s32 i = 0; i < 8 && !netCallback; i++)
            hostTick(host);

        char dir[TICNAME_MAX];
        tic_fs_dir(host->fs, dir);
        assert(strcmp(dir, TIC_HOST) == 0);
        assert(netCallback);
        assert(strcmp(netUrl, "/json?fn=dir&path=") == 0);

        answerNetDone("{\"folders\":[],\"files\":[]}", (s32)strlen("{\"folders\":[],\"files\":[]}"));

        hostFreeEx(host);
    }

    puts("console site absolute cd ok");
}

// A file listing longer than one screen is not cut off by the tab-complete
// buffer: every name reaches the hint.
static void testTabCompleteLongList(void)
{
    enum
    {
        Files = 80
    };

    Host* host = hostNewAt(consoleRoot(), NULL);
    hostBoot(host);

    char names[Files][TICNAME_MAX];
    static const u8 Data = 0;

    for(s32 i = 0; i < Files; i++)
    {
        snprintf(names[i], sizeof names[i], "tabtest%02d.tic", i);

        bool saved = false;
        tic_fs_save(host->fs, names[i], &Data, 1, onSaved, &saved);
        assert(saved);
    }

    tic_sys_clipboard_set("load ");
    pressKey(host, tic_key_v, tic_key_ctrl);
    ConsoleAsk ask = hostTick(host);
    assert(ask.kind == CONSOLE_ASK_NONE);

    pressKey(host, tic_key_tab, 0);
    hostTick(host);

    // The first Tab inserts the shared prefix; the second lists the options.
    pressKey(host, tic_key_tab, 0);
    hostTick(host);

    for(s32 i = 0; i < Files; i++)
        assert(said(host, names[i]));

    free(Clipboard);
    Clipboard = NULL;

    hostFreeEx(host);
}

#if defined(TIC_MODULE_EXT)
// Shared builds register their languages at run time; the menu sorts by name
// and the default is the lowest id (Lua).
static void testScriptOrder(void)
{
    static const tic_script Early = {.id = 250, .name = "aaa"};
    tic_add_script(&Early);

    const tic_script** scripts = tic_scripts();
    const tic_script* fallback = scripts[0];

    assert(strcmp(fallback->name, "aaa") == 0);

    for(s32 i = 1; scripts[i]; i++)
    {
        assert(strcmp(scripts[i - 1]->name, scripts[i]->name) < 0);

        if(scripts[i]->id < fallback->id)
            fallback = scripts[i];
    }

#if defined(TIC_BUILD_WITH_LUA)
    assert(strcmp(fallback->name, "lua") == 0);
#endif
}
#endif

// One byte per sprite on this sheet, a pattern the other sheet does not share.
static void fillSheetFlags(u8* flags, u8 seed)
{
    for(s32 i = 0; i < TIC_BANK_SPRITES; i++)
        flags[i] = (u8)(seed + i * 17);
}

static bool sheetFlagsEqual(const u8* flags, u8 seed)
{
    for(s32 i = 0; i < TIC_BANK_SPRITES; i++)
        if(flags[i] != (u8)(seed + i * 17))
            return false;

    return true;
}

static bool filledWith(const u8* flags, s32 count, u8 value)
{
    for(s32 i = 0; i < count; i++)
        if(flags[i] != value)
            return false;

    return true;
}

static void readFlagChunk(const char* path, png_buffer* chunk)
{
    s32 size = 0;
    void* data = fs_read(path, &size);
    assert(data && size > 0);

    *chunk = (png_buffer){0};
    png_img img = png_read_extra((png_buffer){data, size}, NULL, "flAg", chunk);
    assert(img.data);
    free(img.data);
    free(data);
}

static void writeBytes(const char* path, const void* data, s32 size)
{
    FILE* file = fopen(path, "wb");
    assert(file);
    assert(fwrite(data, 1, (size_t)size, file) == (size_t)size);
    fclose(file);
}

// export sprites/tiles keeps the sheet's flags in the PNG, and a full import
// puts that half back. A crop, another depth, a short chunk and a plain PNG
// leave the flags that are already in the bank.
static void testSpriteFlagRoundTrip(void)
{
    // The cartridge chunk and a private chunk share one file.
    {
        u8 pixel[4] = {1, 2, 3, 255};
        png_img img = {.width = 1, .height = 1, .data = pixel};
        u8 cartBytes[8] = {9, 8, 7, 6, 5, 4, 3, 2};
        u8 flagBytes[4] = {1, 2, 3, 4};

        png_buffer png = png_write_extra(img, (png_buffer){cartBytes, sizeof cartBytes}, "flAg", (png_buffer){flagBytes, sizeof flagBytes});
        assert(png.data);

        png_buffer cart = {0};
        png_buffer extra = {0};
        png_img back = png_read_extra(png, &cart, "flAg", &extra);

        assert(back.data);
        assert(cart.data && cart.size == (s32)sizeof cartBytes);
        assert(memcmp(cart.data, cartBytes, sizeof cartBytes) == 0);
        assert(extra.data && extra.size == (s32)sizeof flagBytes);
        assert(memcmp(extra.data, flagBytes, sizeof flagBytes) == 0);

        free(back.data);
        free(cart.data);
        free(extra.data);
        free(png.data);
    }

    char root[] = "/tmp/tic80-flags-XXXXXX";
    assert(mkdtemp(root));

    char sprPath[TICNAME_MAX];
    char tilPath[TICNAME_MAX];
    snprintf(sprPath, sizeof sprPath, "%s/spr.png", root);
    snprintf(tilPath, sizeof tilPath, "%s/til.png", root);

    {
        Host* host = hostNewAt(root, "export sprites spr.png bank=1 & export tiles til.png bank=1");
        firstFrame(host);

        u8* flags = host->tic->cart.banks[1].flags.data;
        fillSheetFlags(flags, 1);
        fillSheetFlags(flags + TIC_BANK_SPRITES, 3);

        hostTick(host);
        assert(said(host, "spr.png exported"));

        hostTick(host);
        assert(said(host, "til.png exported"));

        hostFree(host);
    }

    png_buffer spr = {0};
    png_buffer til = {0};
    readFlagChunk(sprPath, &spr);
    readFlagChunk(tilPath, &til);
    assert(spr.size == TIC_BANK_SPRITES && sheetFlagsEqual(spr.data, 3));
    assert(til.size == TIC_BANK_SPRITES && sheetFlagsEqual(til.data, 1));
    free(spr.data);
    free(til.data);

    {
        Host* host = hostNewAt(root, "import sprites spr.png bank=1");
        firstFrame(host);

        u8* flags = host->tic->cart.banks[1].flags.data;
        memset(flags, 0x5A, TIC_FLAGS);
        memset(host->tic->cart.banks[0].flags.data, 0x77, TIC_FLAGS);

        hostTick(host);
        assert(said(host, "spr.png imported"));
        assert(sheetFlagsEqual(flags + TIC_BANK_SPRITES, 3));
        assert(filledWith(flags, TIC_BANK_SPRITES, 0x5A));
        assert(filledWith(host->tic->cart.banks[0].flags.data, TIC_FLAGS, 0x77));

        hostFree(host);
    }

    {
        Host* host = hostNewAt(root, "import tiles til.png bank=1");
        firstFrame(host);

        u8* flags = host->tic->cart.banks[1].flags.data;
        memset(flags, 0x5A, TIC_FLAGS);

        hostTick(host);
        assert(said(host, "til.png imported"));
        assert(sheetFlagsEqual(flags, 1));
        assert(filledWith(flags + TIC_BANK_SPRITES, TIC_BANK_SPRITES, 0x5A));

        hostFree(host);
    }

    // All-zero flags are in the file too: importing them clears that half.
    {
        Host* host = hostNewAt(root, "export sprites zero.png");
        firstFrame(host);
        memset(host->tic->cart.bank0.flags.data, 0, TIC_FLAGS);
        hostTick(host);
        assert(said(host, "zero.png exported"));
        hostFree(host);

        char path[TICNAME_MAX];
        snprintf(path, sizeof path, "%s/zero.png", root);

        png_buffer chunk = {0};
        readFlagChunk(path, &chunk);
        assert(chunk.size == TIC_BANK_SPRITES);
        assert(filledWith(chunk.data, TIC_BANK_SPRITES, 0));
        free(chunk.data);

        host = hostNewAt(root, "import sprites zero.png");
        firstFrame(host);
        memset(host->tic->cart.bank0.flags.data, 0x44, TIC_FLAGS);
        hostTick(host);
        assert(said(host, "zero.png imported"));
        assert(filledWith(host->tic->cart.bank0.flags.data + TIC_BANK_SPRITES, TIC_BANK_SPRITES, 0));
        assert(filledWith(host->tic->cart.bank0.flags.data, TIC_BANK_SPRITES, 0x44));
        hostFree(host);
    }

    // A crop, another depth, a short chunk and a plain picture do not touch flags.
    {
        Host* host = hostNewAt(root, "import sprites spr.png bank=1 x=1");
        firstFrame(host);
        memset(host->tic->cart.banks[1].flags.data, 0x11, TIC_FLAGS);
        hostTick(host);
        assert(said(host, "spr.png imported"));
        assert(filledWith(host->tic->cart.banks[1].flags.data, TIC_FLAGS, 0x11));
        hostFree(host);
    }

    {
        Host* host = hostNewAt(root, "import sprites spr.png bank=1 bpp=2");
        firstFrame(host);
        memset(host->tic->cart.banks[1].flags.data, 0x12, TIC_FLAGS);
        hostTick(host);
        assert(said(host, "spr.png imported"));
        assert(filledWith(host->tic->cart.banks[1].flags.data, TIC_FLAGS, 0x12));
        hostFree(host);
    }

    {
        u8 pixel[4] = {9, 9, 9, 255};
        png_img img = {.width = TIC_SPRITESHEET_SIZE, .height = TIC_SPRITESHEET_SIZE};
        img.pixels = calloc((size_t)TIC_SPRITESHEET_SIZE * TIC_SPRITESHEET_SIZE, sizeof(png_rgba));
        assert(img.pixels);
        img.pixels[0].r = pixel[0];

        u8 shortFlags[4] = {1, 2, 3, 4};
        png_buffer png = png_write_extra(img, (png_buffer){0}, "flAg", (png_buffer){shortFlags, sizeof shortFlags});
        free(img.data);

        char path[TICNAME_MAX];
        snprintf(path, sizeof path, "%s/short.png", root);
        writeBytes(path, png.data, png.size);
        free(png.data);

        Host* host = hostNewAt(root, "import tiles short.png");
        firstFrame(host);
        memset(host->tic->cart.bank0.flags.data, 0x21, TIC_FLAGS);
        hostTick(host);
        assert(said(host, "short.png imported"));
        assert(filledWith(host->tic->cart.bank0.flags.data, TIC_FLAGS, 0x21));
        hostFree(host);
    }

    {
        png_img img = {.width = TIC_SPRITESHEET_SIZE, .height = TIC_SPRITESHEET_SIZE};
        img.pixels = calloc((size_t)TIC_SPRITESHEET_SIZE * TIC_SPRITESHEET_SIZE, sizeof(png_rgba));
        assert(img.pixels);
        png_buffer png = png_write(img, (png_buffer){0});
        free(img.data);

        char path[TICNAME_MAX];
        snprintf(path, sizeof path, "%s/plain.png", root);
        writeBytes(path, png.data, png.size);
        free(png.data);

        Host* host = hostNewAt(root, "import sprites plain.png");
        firstFrame(host);
        memset(host->tic->cart.bank0.flags.data, 0x22, TIC_FLAGS);
        hostTick(host);
        assert(said(host, "plain.png imported"));
        assert(filledWith(host->tic->cart.bank0.flags.data, TIC_FLAGS, 0x22));
        hostFree(host);
    }

    const char* names[] = {"spr.png", "til.png", "zero.png", "short.png", "plain.png"};
    for(s32 i = 0; i < (s32)COUNT_OF(names); i++)
    {
        char path[TICNAME_MAX];
        snprintf(path, sizeof path, "%s/%s", root, names[i]);
        remove(path);
    }

    rmdir(root);
    puts("sprite flags ok");
}

int main(void)
{
    testMoves();
    testConfirmNo();
    testLoad();
    testCommandFailure();
    testLoadSection();
    testImportScreenErrors();
    testImportScreenData();
    testSave();
    testConfigDefault();
    testExportNative();
    testExportOverCart();
    testExportOverLoadedCart();
    testExportBareNameOverLoadedCart();
    testSpriteFlagRoundTrip();
    testExportProgress();
    testExportError();
    testExportRetry();
    testExportHtmlPageRetry();
    testExportHtmlStubRetry();
    testReplay();
    testRunCountsOnAnswer();
    testExport(true);
    testExport(false);
    testHelpAlias();
    testHelpFill();
    testHelpRam();
    testHelpRamCopy();
    testSelectionRowBreak();
    testUtf8Input();
    testPasteControls();
    testCellLine();
    testCellBoxJunction();
    testMiddlePaste();
    testWrapAtBufferEnd();
    testHistoryAtBufferEnd();
    testPasteAtBufferEnd();
    testExportHelp();
    testErrorLink();
    testShelfLogin();
    testShelfLoginLinks();
    testShelfLoginDenied();
    testShelfLogout();
    testShelfDir();
    testShelfRootListing();
    testShelfRootSignedOut();
    testShelfDelete();
    testShelfLoad();
    testShelfLoadMissing();
    testShelfSave();
    testShelfDirErrors();
    testDelMissingSite();
    testSiteAbsoluteCd();
    testPromptRefresh();
    testDemoHint();
    testFakeDir();
    testFakeCd();
    testFakeDelRefused();
    testFakeMkdir();
    testFakeFolder();
    testFakePending();
    testFakeInline();
    testFakeLoad();
    testFakeSession();
    testTabCompleteLongList();
#if defined(TIC_MODULE_EXT)
    testScriptOrder();
#endif

    puts("moves ok / confirm ok / load ok / save ok / config ok / export ok / replay ok / run / help fill / help ram / error link / fs ok");

    return 0;
}
