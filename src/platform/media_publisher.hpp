#pragma once
// Publishes Launchme's built-in Soundtrack Player to the OS media session so system overlays,
// lock screens, hardware media keys, and MPRIS/SMTC widgets show title, album and cover art.
// Platform halves: media_publisher_windows.cpp (WinRT SMTC), media_publisher_linux.cpp (GDBus MPRIS).
#include "media_session.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace media_publisher {

struct Metadata {
    bool active = false;
    bool playing = false;
    bool can_next = false;
    bool can_previous = false;
    std::wstring title;
    std::wstring album;
    std::wstring artist;
    std::filesystem::path cover_file;
};

using CommandCallback = std::function<void(media_session::Command)>;

class Publisher {
public:
    Publisher();
    ~Publisher();
    Publisher(const Publisher&) = delete;
    Publisher& operator=(const Publisher&) = delete;

    // `native_window`: HWND on Windows (ignored on Linux). Callback may fire on a worker thread.
    bool start(void* native_window, CommandCallback on_command);
    void update(const Metadata& meta);
    void stop();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace media_publisher
