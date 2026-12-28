#pragma once

#include "api.h"

// The Lua binding's outline: the function names the code editor lists.
const tic_outline_item* lua_outline(const char* code, s32* size);
