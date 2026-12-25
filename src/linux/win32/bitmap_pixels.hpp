#pragma once
// Beyond Direct2D's own calls, which read a bitmap back through ID2D1Bitmap1::Map: its pixels, BGRA without gaps
// between the rows. Waits for the card. False when they cannot be read.
#include <d2d1.h>

#include <cstdint>
#include <vector>

namespace lm_d2d { bool readPixels(ID2D1Bitmap* bitmap, std::vector<uint8_t>& pixels); }
