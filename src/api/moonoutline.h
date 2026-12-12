#pragma once

#include "api.h"

// The MoonScript binding's outline: the function names the code editor lists.
const tic_outline_item* moon_outline(const char* code, s32* size);
