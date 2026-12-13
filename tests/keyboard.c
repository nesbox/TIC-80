/* The keyboard links without the studio: this file builds keyboard.c with the
 * core and nothing else, so a call into studio.c fails to link here rather than
 * appearing quietly in the app build.
 *
 * Target keyboard-test in cmake/tests.cmake; `ctest -R keyboard` runs it.
 */
#include "studio/keyboard.h"
#include "core/core.h"
#include <assert.h>
#include <stdio.h>

// The platform's own text input, which the module asks before its fallback: the
// studio's test is the one place that answers it. A layer that speaks text
// answers even when it has none for this tick.
static bool systemTextOwned = false;
static char systemText = '\0';

bool tic_sys_keyboard_text(char* text)
{
    if(!systemTextOwned)
        return false;

    *text = systemText;
    systemText = '\0';
    return true;
}

// One key held this frame, with the previous frame's keys empty — which is what
// the machine reads as "just pressed".
static void press(tic_mem* tic, tic_key key)
{
    memset(&tic->ram->input.keyboard, 0, sizeof tic->ram->input.keyboard);
    tic->ram->input.keyboard.keys[0] = key;
}

static void alsoDown(tic_mem* tic, tic_key key)
{
    for(s32 i = 0; i < TIC80_KEY_BUFFER; i++)
        if(!tic->ram->input.keyboard.keys[i])
        {
            tic->ram->input.keyboard.keys[i] = key;
            return;
        }
}

static void testPressed(tic_mem* tic)
{
    press(tic, tic_key_a);

    assert(keyboard_pressed(tic, tic_key_a));
    assert(keyboard_pressed_once(tic, tic_key_a));
    assert(!keyboard_pressed(tic, tic_key_b));

    puts("pressed ok");
}

// The machine's own repeat: a held key fires again every few frames, and the
// once-check must not — that is the whole difference between the two, and what
// the four copies the module replaced relied on. The state that makes it a
// repeat lives in the core's tick, so the frames have to be really ticked.
static void testRepeat(tic_mem* tic)
{
    enum
    {
        Frames = 40
    };

    bool repeated = false;

    for(s32 i = 0; i < Frames; i++)
    {
        press(tic, tic_key_a);

        tic_core_tick_start(tic);
        tic_core_tick_io(tic);
        tic_core_tick_end(tic);

        if(i > 0 && keyboard_pressed(tic, tic_key_a))
        {
            // A repeat is not a fresh press.
            assert(!keyboard_pressed_once(tic, tic_key_a));
            repeated = true;
        }
    }

    assert(repeated);

    puts("repeat ok");
}

static void testEnter(tic_mem* tic)
{
    press(tic, tic_key_numpadenter);
    assert(keyboard_enter(tic, KEYBOARD_HOLD, KEYBOARD_PERIOD));
    assert(keyboard_enter(tic, -1, -1));

    press(tic, tic_key_b);
    assert(!keyboard_enter(tic, KEYBOARD_HOLD, KEYBOARD_PERIOD));

    puts("enter ok");
}

static void testText(tic_mem* tic)
{
    press(tic, tic_key_a);
    assert(keyboard_text(tic) == 'a');

    // Shift capitalises the key, caps lock turns that back around.
    alsoDown(tic, tic_key_shift);
    assert(keyboard_text(tic) == 'A');

    alsoDown(tic, tic_key_capslock);
    assert(keyboard_text(tic) == 'a');

    // A ctrl-based shortcut types nothing.
    alsoDown(tic, tic_key_ctrl);
    assert(keyboard_text(tic) == '\0');

    puts("text ok");
}

// A layer that owns text answers on every tick, even with nothing to give: the
// studio must not type what the keys say behind the layer's back.
static void testSystemText(tic_mem* tic)
{
    press(tic, tic_key_b);
    alsoDown(tic, tic_key_shift);

    systemTextOwned = true;
    assert(keyboard_text(tic) == '\0');

    systemText = 'x';
    assert(keyboard_text(tic) == 'x');

    systemTextOwned = false;
    assert(keyboard_text(tic) == 'B');

    puts("system text ok");
}

static void testTextTyped(tic_mem* tic)
{
    press(tic, tic_key_3);
    alsoDown(tic, tic_key_alt);

    systemTextOwned = true;
    systemText = '#';
    assert(keyboard_text_typed(tic));
    assert(keyboard_text(tic) == '#');
    assert(!keyboard_text_typed(tic));

    systemText = '\0';
    assert(!keyboard_text_typed(tic));

    systemTextOwned = false;
    puts("typed text ok");
}

// The sokol layer keeps answering true with an empty character after the
// queue's last one; the drain must end there, not spin on the empty answer.
static void testFlushText(tic_mem* tic)
{
    systemTextOwned = true;
    systemText = 'x';

    keyboard_flush_text();

    assert(systemText == '\0');

    // The character an Alt shortcut read ahead is dropped as well.
    systemText = 'y';
    assert(keyboard_text_typed(tic));
    keyboard_flush_text();
    assert(keyboard_text(tic) == '\0');
    systemTextOwned = false;
    puts("flush text ok");
}

static void testClipboard(tic_mem* tic)
{
    press(tic, tic_key_c);
    assert(keyboard_clipboard(tic) == TIC_CLIPBOARD_NONE);

    alsoDown(tic, tic_key_ctrl);
    assert(keyboard_clipboard(tic) == TIC_CLIPBOARD_COPY);

    press(tic, tic_key_x);
    alsoDown(tic, tic_key_ctrl);
    assert(keyboard_clipboard(tic) == TIC_CLIPBOARD_CUT);

    // Shift+Insert pastes, the other spelling of Ctrl+V.
    press(tic, tic_key_insert);
    alsoDown(tic, tic_key_shift);
    assert(keyboard_clipboard(tic) == TIC_CLIPBOARD_PASTE);

    puts("clipboard ok");
}

// The mapping polls the host's full key state: four held keys fill the RAM
// buffer, and a mapped button behind them must still read (issue #2941).
static void testMappedKeysBeyondBuffer(tic_mem* tic)
{
    static bool full[tic_keys_count];

    memset(&tic->ram->input.keyboard, 0, sizeof tic->ram->input.keyboard);
    tic->ram->input.keyboard.keys[0] = tic_key_1;
    tic->ram->input.keyboard.keys[1] = tic_key_2;
    tic->ram->input.keyboard.keys[2] = tic_key_3;
    tic->ram->input.keyboard.keys[3] = tic_key_4;

    tic->ram->mapping.data[0] = tic_key_up;
    tic->ram->input.gamepads.data = 0;

    // Without the full state the buffer cannot answer for the arrow.
    tic_core_tick_io(tic);
    assert(tic_api_btn(tic, 0) == 0);

    memset(full, 0, sizeof full);
    full[tic_key_1] = full[tic_key_2] = full[tic_key_3] = full[tic_key_4] = true;
    full[tic_key_up] = true;
    tic_core_set_keyboard_state(tic, full);

    tic_core_tick_io(tic);
    assert(tic_api_btn(tic, 0) != 0);

    // key() still reports the four the buffer carries, not the arrow.
    assert(tic_api_key(tic, tic_key_1));
    assert(!tic_api_key(tic, tic_key_up));

    // A mapping a cart poked past the enum must not index the full state.
    tic->ram->mapping.data[0] = (u8)tic_keys_count;
    tic->ram->input.gamepads.data = 0;
    tic_core_tick_io(tic);
    assert(tic_api_btn(tic, 0) == 0);

    // Without the full state the buffer answers again.
    tic_core_set_keyboard_state(tic, NULL);
    tic->ram->mapping.data[0] = tic_key_up;
    tic->ram->input.gamepads.data = 0;
    tic_core_tick_io(tic);
    assert(tic_api_btn(tic, 0) == 0);

    tic->ram->mapping.data[0] = 0;
    tic->ram->input.gamepads.data = 0;

    puts("mapped keys beyond buffer ok");
}

int main(void)
{
    tic_mem* tic = tic_core_create(TIC80_SAMPLERATE, TIC80_PIXEL_COLOR_RGBA8888);
    assert(tic);

    testPressed(tic);
    testRepeat(tic);
    testEnter(tic);
    testText(tic);
    testSystemText(tic);
    testTextTyped(tic);
    testFlushText(tic);
    testClipboard(tic);
    testMappedKeysBeyondBuffer(tic);

    tic_core_close(tic);
    puts("keyboard ok");
    return 0;
}
