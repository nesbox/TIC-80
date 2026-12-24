/* The error buffer outlives a collection, so an error after gc is reported rather
 * than a crash. Configure with -DBUILD_WITH_JANET=ON -DBUILD_TESTS=ON
 */
#include "core/core.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32) && !defined(TIC_RUNTIME_STATIC)
__declspec(dllimport)
#endif
extern const tic_script EXPORT_SCRIPT(Janet);

static const tic_script* Script = &EXPORT_SCRIPT(Janet);

static s32 Errors;
static char ErrorText[1024];

static void onError(void* data, const char* message)
{
    (void)data;
    Errors++;
    snprintf(ErrorText, sizeof ErrorText, "%s", message);
}

static tic_tick_data Data = {.error = onError};

static void start(tic_mem* tic, const char* code)
{
    tic_core* core = (tic_core*)tic;

    Errors = 0;
    ErrorText[0] = '\0';
    core->data = &Data;
    core->currentScript = Script;

    assert(Script->init(tic, code));
    Script->boot(tic);
    assert(Errors == 0);
}

// The error buffer is set outside any fiber, in Janet's top-level dynamics.
static void testErrorAfterCollection(tic_mem* tic)
{
    start(tic, "(defn TIC [] (gccollect) (error \"boom after gc\"))");
    Script->tick(tic);

    assert(Errors == 1);
    assert(strstr(ErrorText, "boom after gc"));
}

// The same, with a collection triggered by allocation.
static void testErrorAfterAllocation(tic_mem* tic)
{
    start(tic,
          "(var t 0)\n"
          "(defn TIC [] (++ t)\n"
          "  (for i 0 20000 (string \"garbage\" i))\n"
          "  (if (= t 30) (error \"boom at 30\")))");

    for(s32 i = 0; i < 30; i++)
        Script->tick(tic);

    assert(Errors == 1);
    assert(strstr(ErrorText, "boom at 30"));
}

static const struct
{
    const char* name;
    void (*run)(tic_mem*);
} Tests[] = {
    {"error-after-collection", testErrorAfterCollection},
    {"error-after-allocation", testErrorAfterAllocation},
};

int main(int argc, char** argv)
{
    s32 ran = 0;

    for(s32 i = 0; i < COUNT_OF(Tests); i++)
    {
        if(argc > 1 && strcmp(argv[1], Tests[i].name) != 0)
            continue;

        tic_mem* tic = tic_core_create(TIC80_SAMPLERATE, TIC80_PIXEL_COLOR_RGBA8888);
        assert(tic);
        Tests[i].run(tic);
        tic_core_close(tic);
        printf("%s ok\n", Tests[i].name);
        fflush(stdout);
        ran++;
    }

    assert(ran > 0);
    return 0;
}
