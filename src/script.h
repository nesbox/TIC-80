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

#define MAX_SUPPORTED_LANGS 32

struct tic_script
{
    u8 id;
    const char* name;
    const char* fileExtension;
    const char* projectComment;
    struct
    {
        bool (*init)(tic_mem* memory, const char* code);
        void (*close)(tic_mem* memory);

        tic_tick tick;
        tic_boot boot;
        tic_blit_callback callback;
    };

    const tic_outline_item* (*getOutline)(const char* code, s32* size);
    void (*eval)(tic_mem* tic, const char* code);

    const char* blockCommentStart;
    const char* blockCommentEnd;
    const char* blockCommentStart2;
    const char* blockCommentEnd2;
    const char* blockStringStart;
    const char* blockStringEnd;
    const char* stdStringStartEnd;
    const char* singleComment;
    const char* blockEnd;

    const char* const* keywords;
    s32 keywordsCount;

    tic_lang_isalnum lang_isalnum;
    bool useStructuredEdition;
    bool useBinarySection;

    s32 api_keywordsCount;
    const char** api_keywords;

    struct tic_demo
    {
        const u8* data;
        s32 size;
        const char* name;
    } demo, mark, *demos;

    // The 1-based line in the cart's code an error text points at, or 0 when
    // the binding cannot place it. NULL when the language cannot.
    s32 (*errorLine)(tic_mem* memory, const char* text);

    // The picker: whether print maps Unicode code points, and the printf-style
    // byte escape of a language whose strings are bytes; NULL inserts the raw
    // byte, as Forth does.
    bool unicode;
    const char* byteEscape;
};

struct LangRuntimeVersion
{
    const char* script;
    const char* version;
};

typedef struct tic_script tic_script;

const tic_script* tic_get_script(tic_mem* memory);
void tic_add_script(const tic_script* script);
void tic_add_script_version(const tic_script* script, const char* version);
const tic_script** tic_scripts();
struct LangRuntimeVersion* tic_runtime_versions();

#define FOREACH_LANG(script) \
    for(const tic_script **MACROVAR(it) = tic_scripts(), *script = *MACROVAR(it); *MACROVAR(it); script = *++MACROVAR(it))

#define FOREACH_VERSION(version) \
    for(struct LangRuntimeVersion* version = tic_runtime_versions(); version->script; ++version)

#define SCRIPT_CONFIG          ScriptConfig
#define SCRIPT_RUNTIME_VERSION RuntimeVersion

#if defined(TIC_RUNTIME_STATIC)
#define EXPORT_SCRIPT(X) CONCAT(X, SCRIPT_CONFIG)
#else
#define EXPORT_SCRIPT(X) SCRIPT_CONFIG
#endif
