#pragma once
// internal to the Steam Audio backend
// every include of miniaudio.h has to see the same defines, or struct layouts differ
#define MA_NO_ENCODING
#define MA_NO_GENERATION

#include <miniaudio.h>
