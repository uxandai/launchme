#pragma once
// Whose a setting is, once several people use one Launchme. The first profile keeps the
// whole settings.ini, as before profiles. Every other one has its own settings.ini with the personal lines
// only; the computer's lines are always read from, and written to, the first one's file. The rule for a new
// setting: does it follow the person to another chair? profiles_tests fails while one is on no list.
#include <string>
#include <string_view>

namespace settings_owner {
enum class Owner { unknown, computer, person };
Owner of(std::string_view key);

struct Split { std::string computers_file, persons_file; };
// Another person's settings, written whole: their personal lines go to their file, the computer's into the
// first one's, whose own personal lines stay as they are.
Split split(std::string_view whole, std::string_view computers_file);
// What that person's Launchme reads: the computer's lines and their own.
std::string join(std::string_view computers_file, std::string_view persons_file);
}
