#pragma once
#include "../model/devices.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// The head of a settings page: its one important thing in large words and real numbers, over the rows. It belongs to
// the page's first row (Row::hero), scrolls with the list and never takes the focus: the rows under it do the work.
namespace settings_ui {
struct Hero {
    struct Fact { wchar_t icon = 0; std::wstring name, value; };
    wchar_t icon = 0;
    std::wstring caption;
    std::wstring big, unit;        // "64" "%": the unit smaller and dimmed.
    std::vector<std::wstring> dim; // What else there is, smaller, after the big words.
    std::wstring strong, line;     // The line at the bottom.
    std::vector<Fact> facts;       // At most three, down the right side.
    float level = -1;              // 0..1: a bar along the bottom instead of the line.
    int battery = -1;
    bool charging = false;
    devices::Picture pad = devices::Picture::none;
    // Telefon: two phones on the right; with a code: the QR picture, the steps and the PIN.
    bool phones = false;
    std::shared_ptr<const std::vector<uint8_t>> qr;
    int qr_size = 0;
    std::vector<std::wstring> steps;
    bool hud = false; // Licznik wydajności: the counter as it will stand over a game (ViewContext::hud_*), nothing else.

    float height(bool tv) const { return hud ? (tv ? 300.0f : 210.0f) : qr ? (tv ? 352.0f : 262.0f) : phones ? (tv ? 264.0f : 196.0f) : tv ? 216.0f : 158.0f; }
    static constexpr float gap = 18;
};
}
