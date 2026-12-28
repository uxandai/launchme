// Windows System Media Transport Controls (SMTC) reader and transport commands.
#include "media_session.hpp"

#include <Windows.h>
#include <objbase.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include <chrono>
#include <filesystem>
#include <map>
#include <mutex>

namespace media_session {
namespace {

using namespace winrt::Windows::Media::Control;
using winrt::Windows::Foundation::AsyncStatus;

struct ComScope {
    bool init = false;
    ComScope() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        init = SUCCEEDED(hr);
    }
    ~ComScope() { if (init) CoUninitialize(); }
};

template <typename AsyncOp>
bool waitBrief(const AsyncOp& op, int timeout_ms = 600) {
    return op.wait_for(std::chrono::milliseconds(timeout_ms)) == AsyncStatus::Completed;
}

// A Store app's id is "<Publisher.Package>_<hash>!<App>" (SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify), a
// desktop app's its executable or a hash: the name Windows shows for it, else the readable part of the id.
std::wstring fallbackName(std::wstring_view id) {
    if (id.empty()) return {};
    std::wstring_view core = id;
    if (const auto bang = core.find(L'!'); bang != std::wstring_view::npos) {
        const auto app = core.substr(bang + 1);
        core = core.substr(0, bang);
        // The app's own entry point when it is a name ("Spotify"), not the generic "App".
        if (!app.empty() && app != L"App" && app != L"app" && app.find(L'.') == std::wstring_view::npos && app.size() <= 40) return std::wstring(app);
        if (const auto underscore = core.find(L'_'); underscore != std::wstring_view::npos) core = core.substr(0, underscore);
        if (const auto dot = core.find_last_of(L'.'); dot != std::wstring_view::npos) core = core.substr(dot + 1);
    }
    if (const auto slash = core.find_last_of(L"\\/"); slash != std::wstring_view::npos) core = core.substr(slash + 1);
    if (core.size() > 4 && (core.ends_with(L".exe") || core.ends_with(L".EXE"))) core.remove_suffix(4);
    std::wstring name(core.substr(0, 40));
    static const std::pair<const wchar_t*, const wchar_t*> known[] = {
        {L"chrome", L"Chrome"}, {L"msedge", L"Microsoft Edge"}, {L"MSEdge", L"Microsoft Edge"}, {L"firefox", L"Firefox"},
        {L"308046B0AF4A39CB", L"Firefox"}, {L"Spotify", L"Spotify"}, {L"spotify", L"Spotify"}, {L"vlc", L"VLC"},
        {L"opera", L"Opera"}, {L"brave", L"Brave"}, {L"foobar2000", L"foobar2000"}, {L"Music.UI", L"Media Player"},
        {L"ZuneMusic", L"Media Player"}, {L"ZuneVideo", L"Filmy i TV"}};
    for (const auto& [raw, nice] : known) if (name == raw) return nice;
    if (!name.empty() && name[0] >= L'a' && name[0] <= L'z') name[0] = static_cast<wchar_t>(name[0] - L'a' + L'A');
    return name;
}

std::wstring cleanAppName(std::wstring_view id) {
    if (id.empty()) return {};
    static std::mutex mutex;
    static std::map<std::wstring, std::wstring, std::less<>> names; // Asked once per app: AppInfo reads the package.
    {
        std::lock_guard lock(mutex);
        if (const auto found = names.find(id); found != names.end()) return found->second;
    }
    std::wstring name;
    try {
        if (const auto info = winrt::Windows::ApplicationModel::AppInfo::GetFromAppUserModelId(winrt::hstring(id)))
            name = info.DisplayInfo().DisplayName().c_str();
    } catch (...) {} // Desktop apps have no package: the id itself below.
    if (name.empty() || name.size() > 60) name = fallbackName(id);
    std::lock_guard lock(mutex);
    names.emplace(std::wstring(id), name);
    return name;
}

GlobalSystemMediaTransportControlsSession currentSession() {
    auto req = GlobalSystemMediaTransportControlsSessionManager::RequestAsync();
    if (!waitBrief(req, 700)) return nullptr;
    auto manager = req.GetResults();
    if (!manager) return nullptr;
    return manager.GetCurrentSession();
}

// The picture of what plays. Asked for a few times after each change: some players name the next title first and hand
// its picture over a moment later. Then the last one stays.
std::shared_ptr<const std::vector<uint8_t>> coverOf(const GlobalSystemMediaTransportControlsSessionMediaProperties& props, const std::wstring& what) {
    static std::mutex mutex;
    static std::wstring last;
    static int looks = 0;
    static std::shared_ptr<const std::vector<uint8_t>> kept;
    std::lock_guard lock(mutex);
    if (what != last) { last = what; looks = 0; kept.reset(); }
    constexpr int enough = 4;
    if (looks >= enough) return kept;
    ++looks;
    try {
        constexpr uint32_t most = 8 * 1024 * 1024;
        const auto reference = props.Thumbnail();
        if (!reference) return kept;
        auto opening = reference.OpenReadAsync();
        if (!waitBrief(opening, 500)) return kept;
        const auto stream = opening.GetResults();
        if (!stream || !stream.Size() || stream.Size() > most) return kept;
        const auto size = static_cast<uint32_t>(stream.Size());
        winrt::Windows::Storage::Streams::Buffer buffer(size);
        auto reading = stream.ReadAsync(buffer, size, winrt::Windows::Storage::Streams::InputStreamOptions::None);
        if (!waitBrief(reading, 700)) return kept;
        const auto got = reading.GetResults();
        if (!got || !got.Length()) return kept;
        std::vector<uint8_t> bytes(got.data(), got.data() + got.Length());
        if (!kept || *kept != bytes) kept = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
    } catch (...) {} // A player without one.
    return kept;
}

} // namespace

State poll() {
    State out;
    ComScope com;
    try {
        auto session = currentSession();
        if (!session) return out;
        out.active = true;
        out.app_name = cleanAppName(session.SourceAppUserModelId().c_str());
        if (auto info = session.GetPlaybackInfo()) {
            out.playing = info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
            if (auto controls = info.Controls()) {
                out.can_play_pause = controls.IsPlayPauseToggleEnabled() || controls.IsPlayEnabled() || controls.IsPauseEnabled();
                out.can_next = controls.IsNextEnabled();
                out.can_previous = controls.IsPreviousEnabled();
            }
        }
        auto props_op = session.TryGetMediaPropertiesAsync();
        if (waitBrief(props_op, 500)) {
            if (auto props = props_op.GetResults()) {
                out.title = props.Title().c_str();
                out.artist = props.Artist().c_str();
                out.cover = coverOf(props, out.app_name + L'\n' + out.artist + L'\n' + out.title);
            }
        }
    } catch (...) {
        return {};
    }
    return out;
}

bool send(Command command) {
    ComScope com;
    try {
        auto session = currentSession();
        if (!session) return false;
        if (command == Command::play_pause) {
            auto op = session.TryTogglePlayPauseAsync();
            return waitBrief(op, 600) && op.GetResults();
        }
        if (command == Command::next) {
            auto op = session.TrySkipNextAsync();
            return waitBrief(op, 600) && op.GetResults();
        }
        if (command == Command::previous) {
            auto op = session.TrySkipPreviousAsync();
            return waitBrief(op, 600) && op.GetResults();
        }
    } catch (...) {
    }
    return false;
}

} // namespace media_session
