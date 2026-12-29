#pragma once
// Tests run on the PC of whoever works on it: they play every sound and video as the app does, silently.
// Set at run time, not with a define: the code that plays is compiled once, for the launcher and the tests alike.
// tests/silence.cpp, part of every test program (launchme_executable in CMakeLists.txt), turns it on.
namespace test_silence { inline bool on = false; }
