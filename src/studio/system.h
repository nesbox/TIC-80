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

#pragma once

#include "api.h"
#include "version.h"

#if defined(TIC80_PRO)
#define TIC_VERSION_POST " Pro"
#else
#define TIC_VERSION_POST ""
#endif

#define TIC_VERSION   DEF2STR(TIC_VERSION_MAJOR) "." DEF2STR(TIC_VERSION_MINOR) "." DEF2STR(TIC_VERSION_REVISION) TIC_VERSION_STATUS TIC_VERSION_BUILD TIC_VERSION_POST " (" TIC_VERSION_HASH ")"
#define TIC_PACKAGE   "com.nesbox.tic"
#define TIC_NAME      "TIC-80"
#define TIC_NAME_FULL TIC_NAME " tiny computer"
#define TIC_TITLE     TIC_NAME_FULL " " TIC_VERSION
// A dev snapshot talks to the dev site — it runs the same code from the
// same branch, its data is disposable, and testing there cannot touch the
// real catalogue. A release talks to production.
#if TIC_VERSION_IS_RELEASE
#define TIC_HOST "tic80.com"
#else
#define TIC_HOST "dev.tic80.com"
#endif
#if defined(__TIC_WIN7__)
#define TIC_WEBSITE_PROTOCOL "http://"
#else
#define TIC_WEBSITE_PROTOCOL "https://"
#endif
#define TIC_WEBSITE   TIC_WEBSITE_PROTOCOL TIC_HOST
#define TIC_COPYRIGHT TIC_WEBSITE " (C) 2017-" TIC_VERSION_YEAR

#ifdef __cplusplus
extern "C"
{
#endif

    void tic_sys_clipboard_set(const char* text);
    bool tic_sys_clipboard_has();
    char* tic_sys_clipboard_get();
    void tic_sys_clipboard_free(const char* text);
    u64 tic_sys_counter_get();
    u64 tic_sys_freq_get();
    bool tic_sys_fullscreen_get();
    void tic_sys_fullscreen_set(bool value);
    void tic_sys_title(const char* title);
    void tic_sys_open_path(const char* path);
    void tic_sys_open_url(const char* path);

#if defined(__ANDROID__) && defined(BUILD_SOKOL)
    // The system picker and the public Downloads folder, for `add` and `get`.
    bool tic_sys_add_file();
    bool tic_sys_get_file(const char* name, const void* data, s32 size);
#endif

    void tic_sys_preseed();
    bool tic_sys_keyboard_text(char* text);
    void tic_sys_update_config();
    void tic_sys_default_mapping(tic_mapping* mapping);

#if defined(__TIC_ANDROID__)
    // The JavaVM naett needs; the layer knows where it comes from.
    void* tic_sys_java_vm(void);
#endif

    enum KeybindMode
    {
        KEYBIND_STANDARD,
        KEYBIND_EMACS,
        KEYBIND_VI
    };

    enum TabMode
    {
        TAB_AUTO,
        TAB_TAB,
        TAB_SPACE
    };

    typedef struct
    {
        struct
        {
            struct
            {
#define CODE_COLOR_DEF(VAR) u8 VAR;
                CODE_COLORS_LIST(CODE_COLOR_DEF)
#undef CODE_COLOR_DEF

                u8 select;
                u8 cursor;
                bool altCaret;
                bool matchDelimiters;
                bool autoDelimiters;

            } code;

            struct
            {
                struct
                {
                    u8 alpha;
                } touch;

            } gamepad;

        } theme;

        bool checkNewVersion;
        bool cli;
        bool soft;
        bool trim;

        struct StudioOptions
        {
#if defined(CRT_SHADER_SUPPORT)
            bool crt;
#endif

            bool fullscreen;
            bool vsync;
            bool integerScale;
#if defined(BUILD_RENDER_CACHE)
            bool drawCache;
#endif
            s32 volume;
#if defined(BUILD_SURF)
            bool autosave;
#endif
            tic_mapping mapping;
#if defined(BUILD_EDITORS)
            enum KeybindMode keybindMode;
            enum TabMode tabMode;
            s32 tabSize;

            // The music editor's tab, saved as the menubar switches it.
            bool musicTracker;

            // The sprite editor's starting bit depth, saved as the editor
            // toggles it.
            tic_bpp spriteBpp;

            // The code editor's view and the bar's autohide, saved as the
            // menubar toggles change.
            bool codeAltFont;
            bool codeShadow;
            bool codeLineNumbers;
            bool codeSidebar;
            bool codeStatusbar;
            bool codeMinimap;
            bool autohide;
            bool compactBar;
#endif
        } options;

        const tic_cartridge* cart;

        s32 uiScale;

        int fft;
        int fftcaptureplaybackdevices;
        const char* fftdevice;

        tic_layout keyboardLayout;
    } StudioConfig;

    typedef struct Studio Studio;

    const tic_mem* studio_mem(Studio* studio);
    void studio_tick(Studio* studio, tic80_input input);
    // The host's full key state for the tick; NULL reverts to the four keys
    // the machine's RAM buffer carries.
    void studio_keyboard_state(Studio* studio, const bool* state);
    void studio_sound(Studio* studio);
    void studio_load(Studio* studio, const char* file);
    void studio_keymapchanged(Studio* studio, tic_layout keyboardLayout);
    // A pad came or went; the studio puts it on its message bar.
    void studio_gamepad(Studio* studio, bool connected);
    bool studio_alive(Studio* studio);
    bool studio_failed(Studio* studio);
    void studio_exit(Studio* studio);
    void studio_delete(Studio* studio);
    const StudioConfig* studio_config(const Studio* studio);

    Studio* studio_create(s32 argc, char** argv, s32 samplerate, tic80_pixel_color_format format, const char* appFolder, s32 maxscale, tic_layout keyboardLayout);
#if defined(BUILD_RENDER_CACHE)
    bool studio_is_dirty(Studio* studio);
#endif

#ifdef __cplusplus
}
#endif
