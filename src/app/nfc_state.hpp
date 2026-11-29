#pragma once
#include <cstdint>
#include <string>

// Runtime state of physical NFC game cartridges (src/app/nfc.cpp, src/platform/nfc_reader.hpp).
struct NfcState {
    std::wstring reader;       // Active PC/SC reader's name; empty when none is connected.
    std::string key;           // The game whose NFC tab is open in Opcje uruchamiania.
    bool pairing = false;      // Waiting for a card tap to bind to `key`.
    std::string last_uid;      // Debounce for rapid duplicate taps of the same card.
    uint64_t last_tap_ms = 0;
};
