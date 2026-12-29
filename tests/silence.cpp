// Part of every test program: no sound from any of them (src/platform/test_silence.hpp).
#include "../src/platform/test_silence.hpp"

namespace { [[maybe_unused]] const bool silent = test_silence::on = true; }
