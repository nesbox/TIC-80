// Shared-memory runtime of the wasm script (Emscripten build only), see wasm_shared.c.
#pragma once

#include "core/core.h"

// the page opted in (Module.wasmSharedMemory or Module.cartWasmUrl)
bool tic_wasm_shared_requested(void);

bool tic_wasm_shared_init(tic_mem* tic, const char* code);
void tic_wasm_shared_close(tic_mem* tic);
void tic_wasm_shared_tick(tic_mem* tic);
void tic_wasm_shared_boot(tic_mem* tic);
void tic_wasm_shared_scanline(tic_mem* tic, s32 row, void* data);
void tic_wasm_shared_border(tic_mem* tic, s32 row, void* data);
void tic_wasm_shared_menu(tic_mem* tic, s32 index, void* data);
