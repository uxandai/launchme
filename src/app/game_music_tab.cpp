// Właściwości gry → Muzyka: the game's soundtrack picked by the player. The track it has (listen to it, or
// "Bez muzyki"), a search on YouTube or a pasted link (yt-dlp), each result listened to before "Użyj" makes it
// the game's (game_music::pickTrack; a pick the cache loses is downloaded again, never swapped for another).
// While a track is listened to here, tickGameMusic leaves the game music to it (music_preview_); the previews
// go when the panel closes.
#include "launcher.hpp"
#include "../platform/music_themes.hpp"
#include "../store/game_music.hpp"

#ifdef _WIN32
#include <mfapi.h>
#endif

#include "../platform/text_encoding.hpp"

#include <algorithm>
#include <cmath>
#include <cwctype>

using custom_game_ui::Item;

namespace {
std::wstring duration(double seconds) {
    if (seconds <= 0) return {};
    const auto total = static_cast<long long>(std::llround(seconds));
    const auto minutes = total / 60, rest = total % 60;
    return std::to_wstring(minutes) + (rest < 10 ? L":0" : L":") + std::to_wstring(rest);
}
}

AudioClip Launcher::decodeGameMusicFile(const std::filesystem::path& file, const std::function<bool()>& cancelled) {
    AudioClip clip;
#ifdef _WIN32
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    if (com && SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
        clip = decodeFlac(file, music_pcm_limit, cancelled);
        MFShutdown();
    }
    if (com) CoUninitialize();
#else
    clip = decodeFlac(file, music_pcm_limit, cancelled);
#endif
    return clip;
}

game_music::RunProcess Launcher::musicTabRunner() const {
    if (music_tab_run_) return music_tab_run_;
    return [](const std::filesystem::path& exe, const std::filesystem::path& cwd, const std::vector<std::wstring>& args, const std::function<bool()>& cancel) {
        return helper_process::run(exe, cwd, args, {}, cancel);
    };
}

std::filesystem::path Launcher::musicTabYtDlp() const {
    if (music_tab_run_) return L"yt-dlp-test"; // Tests: the fake runner answers for it.
    return gameMusicYtDlpProgram();
}

// What the tab shows of the game's own track: its title and where it is from (read from its .track).
void Launcher::musicTabLoad() {
    auto& ui = custom_editor_;
    const auto& game = launch_choices_.game;
    const auto folder = game_music::musicFolder(userConfigDirectory());
    const auto key = gameCacheKey(game);
    ui.music_title.clear(); ui.music_origin.clear(); ui.music_picked.clear();
    ui.music_has = ui.music_silenced = false;
    ui.music_confirm_forget = false;
    const auto track = game_music::readTrack(folder, key);
    auto file = game_music::findCachedFile(folder, game_music::sanitizeCacheKey(key));
    if (file.empty())
        for (const auto& other : gameMusicSharedKeys(game))
            if (file = game_music::findCachedFile(folder, game_music::sanitizeCacheKey(other)); !file.empty()) break;
    if (track && track->picked && track->id.empty()) {
        ui.music_silenced = true;
        ui.music_title = tr(L"Bez muzyki");
        ui.music_origin = tr(L"Wybrane ręcznie: bez ścieżki tej gry");
        return;
    }
    if (file.empty()) {
        ui.music_title = tr(L"Brak ścieżki");
        ui.music_origin = settings_.game_music ? tr(L"Wyszukaj poniżej albo wklej link z YouTube.")
                                               : tr(L"Muzyka z gier w tle jest wyłączona (Ustawienia → Media i dane).");
        return;
    }
    ui.music_has = true;
    if (track && file.stem() == game_music::sanitizeCacheKey(key)) {
        ui.music_title = track->title.empty() ? file.filename().wstring() : track->title;
        ui.music_picked = track->picked ? track->id : std::string{};
        ui.music_origin = track->source == "itunes" ? std::wstring(tr(L"iTunes · 30-sekundowy fragment")) :
                          track->picked ? std::wstring(tr(L"YouTube · wybrana ręcznie")) : std::wstring(tr(L"YouTube · dobrana automatycznie"));
    } else {
        ui.music_title = file.filename().wstring();
        ui.music_origin = file.stem() == game_music::sanitizeCacheKey(key) ? std::wstring(tr(L"Plik w folderze muzyki")) : std::wstring(tr(L"Z innej wersji tej gry"));
    }
}

void Launcher::musicTabOpen() {
    auto& ui = custom_editor_;
    const auto& game = launch_choices_.game;
    ui.music_offered = ui.flags && gameMusicEligible(game);
    if (!ui.music_offered) return;
    ui.music_rows.clear(); ui.music_row = 0;
    ui.music_playing.clear(); ui.music_loading.clear(); ui.music_searching = false;
    ui.fields[custom_game_ui::music_query_field] = gameMusicTitle(game) + L" soundtrack";
    musicTabLoad();
}

// The preview stops: the game's own music (or Launchme's) comes back by itself.
void Launcher::musicTabStop() {
    auto& ui = custom_editor_;
    music_tab_play_->fetch_add(1);
    ui.music_playing.clear(); ui.music_loading.clear();
    if (!music_preview_) return;
    music_preview_ = false;
    audio_.clearGameMusic(false);
    game_music_key_.clear(); game_music_requested_ = false; game_music_missing_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicTabClose() {
    musicTabStop();
    ++music_tab_generation_;
    if (runtime_started_) work_.start([folder = game_music::musicFolder(userConfigDirectory())] { game_music::clearPreviews(folder); });
}

void Launcher::musicTabSearch() {
    auto& ui = custom_editor_;
    if (!ui.music() || ui.music_searching) return;
    std::wstring query = ui.fields[custom_game_ui::music_query_field];
    while (!query.empty() && iswspace(query.back())) query.pop_back();
    while (!query.empty() && iswspace(query.front())) query.erase(query.begin());
    if (query.empty()) { ui.note = tr(L"Wpisz, czego szukać, albo wklej link z YouTube."); ui.note_failed = true; InvalidateRect(hwnd_, nullptr, FALSE); return; }
    const auto ytdlp = musicTabYtDlp();
    if (ytdlp.empty()) {
        ui.note = tr(L"Muzyka z YouTube potrzebuje yt-dlp: pobieranie…"); ui.note_failed = false;
        installGameMusicYtDlp(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    ui.music_searching = true; ui.music_rows.clear(); ui.music_row = 0;
    ui.note = tr(L"Szukanie na YouTube…"); ui.note_failed = false;
    if (custom_game_ui::row(ui.focus) == custom_game_ui::music_rows_row && ui.focus != Item::music_current && ui.focus != Item::music_forget)
        ui.focus = Item::music_search;
    const auto generation = ++music_tab_generation_;
    const auto folder = game_music::musicFolder(userConfigDirectory());
    runOnWorker([ytdlp, folder, query, run = musicTabRunner(), alive = alive_] {
        return game_music::searchYoutube(ytdlp, folder, query, custom_game_ui::music_results, run, [alive] { return !alive->load(); });
    }, [generation](Launcher& app, std::optional<std::vector<game_music::YoutubeCandidate>> found) {
        auto& ui = app.custom_editor_;
        if (app.music_tab_generation_ != generation || !ui.open) return;
        ui.music_searching = false;
        for (const auto& item : found.value_or(std::vector<game_music::YoutubeCandidate>{})) {
            std::wstring detail = text_encoding::wideLenient(item.channel);
            if (const auto length = duration(item.duration); !length.empty()) detail += (detail.empty() ? L"" : L" · ") + length;
            ui.music_rows.push_back({item.id, text_encoding::wideLenient(item.title), std::move(detail)});
        }
        ui.note = ui.music_rows.empty() ? std::wstring(tr(L"YouTube nic nie znalazł. Spróbuj innych słów albo wklej link.")) : std::wstring{};
        ui.note_failed = ui.music_rows.empty();
        if (!ui.music_rows.empty() && ui.focus == Item::music_search && app.pad_input_) { ui.music_row = 0; ui.focus = Item::music_row; }
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Listen: a result (downloaded once into the previews) or the game's own track ("@current"); again: stop.
void Launcher::musicTabPlay(const std::string& id) {
    auto& ui = custom_editor_;
    if (!ui.music() || id.empty()) return;
    if (ui.music_playing == id || ui.music_loading == id) { musicTabStop(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
    musicTabStop();
    const auto folder = game_music::musicFolder(userConfigDirectory());
    std::filesystem::path file;
    if (id == "@current") {
        const auto& game = launch_choices_.game;
        file = game_music::findCachedFile(folder, game_music::sanitizeCacheKey(gameCacheKey(game)));
        if (file.empty())
            for (const auto& other : gameMusicSharedKeys(game))
                if (file = game_music::findCachedFile(folder, game_music::sanitizeCacheKey(other)); !file.empty()) break;
        if (file.empty()) return;
    } else file = game_music::previewFile(folder, id);
    if (file.empty()) return;
    const auto ytdlp = musicTabYtDlp();
    if (id != "@current" && ytdlp.empty()) { musicTabSearch(); return; }
    ui.music_loading = id;
    ui.note.clear();
    const auto generation = music_tab_play_->fetch_add(1) + 1;
    const bool decode = runtime_started_; // UI tests: the state alone, never a sound.
    runOnWorker([ytdlp, folder, file, id, decode, normalize = settings_.game_music_normalize, run = musicTabRunner(), alive = alive_, gen = generation, current = music_tab_play_] {
        const auto cancelled = [&] { return !alive->load() || current->load() != gen; };
        std::error_code ec;
        if (id != "@current" && !std::filesystem::is_regular_file(file, ec) && !game_music::downloadYoutube(ytdlp, folder, id, file, run, cancelled))
            return std::optional<AudioClip>{};
        if (!decode) return std::optional<AudioClip>{AudioClip{}};
        auto clip = decodeGameMusicFile(file, cancelled);
        if (clip.samples.empty()) return std::optional<AudioClip>{};
        if (normalize) game_music::normalizeLoudness(clip);
        game_music::shapeLoopEnvelope(clip);
        return std::optional<AudioClip>{std::move(clip)};
    }, [generation, id](Launcher& app, std::optional<std::optional<AudioClip>> result) {
        auto& ui = app.custom_editor_;
        if (app.music_tab_play_->load() != generation || !ui.open || ui.music_loading != id) return;
        ui.music_loading.clear();
        if (!result || !*result) {
            ui.note = tr(L"Nie udało się pobrać tej ścieżki."); ui.note_failed = true;
            InvalidateRect(app.hwnd_, nullptr, FALSE);
            return;
        }
        ui.music_playing = id;
        if (!(*result)->samples.empty()) {
            app.music_preview_ = true;
            app.audio_.suppressMusic(true);
            app.audio_.pauseGameMusic(false);
            app.audio_.setGameMusicLevel(std::max(0.25f, app.settings_.game_music_volume));
            app.audio_.setGameMusic(std::move(**result));
        }
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// Użyj: the result becomes the game's track (downloaded first if it was not listened to).
void Launcher::musicTabUse(int row) {
    auto& ui = custom_editor_;
    if (!ui.music() || row < 0 || row >= static_cast<int>(ui.music_rows.size()) || !ui.music_loading.empty()) return;
    const auto pick = ui.music_rows[static_cast<size_t>(row)];
    const auto ytdlp = musicTabYtDlp();
    if (ytdlp.empty()) { musicTabSearch(); return; }
    const auto folder = game_music::musicFolder(userConfigDirectory());
    const auto key = gameCacheKey(launch_choices_.game);
    ui.music_loading = "@use:" + pick.id;
    ui.note = tr(L"Pobieranie ścieżki…"); ui.note_failed = false;
    const auto generation = ++music_tab_generation_;
    runOnWorker([ytdlp, folder, key, pick, run = musicTabRunner(), alive = alive_] {
        const auto cancelled = [alive] { return !alive->load(); };
        const auto preview = game_music::previewFile(folder, pick.id);
        std::error_code ec;
        if (!std::filesystem::is_regular_file(preview, ec) && !game_music::downloadYoutube(ytdlp, folder, pick.id, preview, run, cancelled)) return false;
        return game_music::pickTrack(folder, key, preview, {"youtube", pick.id, pick.title, true});
    }, [generation, title = pick.title](Launcher& app, std::optional<bool> done) {
        auto& ui = app.custom_editor_;
        if (app.music_tab_generation_ != generation || !ui.open) return;
        ui.music_loading.clear();
        if (!done || !*done) { ui.note = tr(L"Nie udało się pobrać tej ścieżki."); ui.note_failed = true; InvalidateRect(app.hwnd_, nullptr, FALSE); return; }
        app.musicTabStop();
        app.musicTabLoad();
        ui.note = tr(L"Ta gra gra teraz: ") + title; ui.note_failed = false;
        app.stopGameMusic(false); // The new track plays from the next focus (now, if it is the game's screen).
        InvalidateRect(app.hwnd_, nullptr, FALSE);
    });
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// "Bez muzyki" (pressed twice): the game stays silent, its track goes. On a silent game: "Automatycznie" again.
void Launcher::musicTabForget() {
    auto& ui = custom_editor_;
    if (!ui.music() || (!ui.music_has && !ui.music_silenced)) return;
    if (ui.music_has && !ui.music_confirm_forget) { ui.music_confirm_forget = true; audio_.context(); InvalidateRect(hwnd_, nullptr, FALSE); return; }
    musicTabStop();
    const auto folder = game_music::musicFolder(userConfigDirectory());
    const auto key = gameCacheKey(launch_choices_.game);
    game_music::forgetTrack(folder, key);
    std::error_code ec;
    std::filesystem::remove(folder / (game_music::sanitizeCacheKey(key) + L".none"), ec);
    if (!ui.music_silenced) game_music::writeTrack(folder, key, {"none", {}, {}, true});
    const bool silenced = !ui.music_silenced;
    musicTabLoad();
    ui.note = silenced ? std::wstring(tr(L"Ta gra nie będzie mieć własnej muzyki.")) : std::wstring(tr(L"Muzyka zostanie dobrana automatycznie przy następnym wyborze gry."));
    ui.note_failed = false;
    if (ui.focus == Item::music_current || !ui.music_has) ui.focus = ui.music_has || ui.music_silenced ? Item::music_forget : Item::music_query;
    stopGameMusic(false);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Launcher::musicTabAccept() {
    auto& ui = custom_editor_;
    switch (ui.focus) {
    case Item::music_current: musicTabPlay("@current"); break;
    case Item::music_forget: musicTabForget(); break;
    case Item::music_search: musicTabSearch(); break;
    case Item::music_row: if (ui.music_row < static_cast<int>(ui.music_rows.size())) musicTabPlay(ui.music_rows[static_cast<size_t>(ui.music_row)].id); break;
    case Item::music_use: musicTabUse(ui.music_row); break;
    default: break;
    }
}

// The pad and the arrows on the tab: the track's buttons, the search with "Szukaj", the results with "Użyj".
bool Launcher::musicTabMove(int horizontal, int vertical) {
    auto& ui = custom_editor_;
    const auto focus = ui.focus;
    const int count = ui.musicCount();
    const bool play = ui.music_has, forget = ui.music_has || ui.music_silenced;
    const auto top = [&] { return play ? Item::music_current : forget ? Item::music_forget : Item::music_query; };
    const auto toRow = [&](int row, Item item) { ui.music_row = row; if (ui.focus == item) { audio_.navigate(); InvalidateRect(hwnd_, nullptr, FALSE); } else customEditorFocus(item); };
    if (focus == Item::music_current || focus == Item::music_forget) {
        if (vertical > 0) customEditorFocus(Item::music_query);
        else if (vertical < 0) customEditorFocus(Item::tab_music);
        else if (horizontal > 0 && focus == Item::music_current && forget) customEditorFocus(Item::music_forget);
        else if (horizontal < 0 && focus == Item::music_forget && play) customEditorFocus(Item::music_current);
        else if (horizontal < 0) customEditorFocus(Item::tab_music);
        else navigationBoundary();
        return true;
    }
    if (focus == Item::music_query || focus == Item::music_search) {
        if (vertical < 0) { if (top() == Item::music_query) customEditorFocus(Item::tab_music); else customEditorFocus(top()); }
        else if (vertical > 0) { if (count) toRow(0, focus == Item::music_search ? Item::music_use : Item::music_row); else customEditorFocus(Item::save); }
        else if (horizontal > 0 && focus == Item::music_query) customEditorFocus(Item::music_search);
        else if (horizontal < 0 && focus == Item::music_search) customEditorFocus(Item::music_query);
        else if (horizontal < 0) customEditorFocus(Item::tab_music);
        else navigationBoundary();
        return true;
    }
    if (focus == Item::music_row || focus == Item::music_use) {
        if (vertical < 0) { if (ui.music_row > 0) toRow(ui.music_row - 1, focus); else customEditorFocus(focus == Item::music_use ? Item::music_search : Item::music_query); }
        else if (vertical > 0) { if (ui.music_row + 1 < count) toRow(ui.music_row + 1, focus); else customEditorFocus(Item::save); }
        else if (horizontal > 0 && focus == Item::music_row) customEditorFocus(Item::music_use);
        else if (horizontal < 0 && focus == Item::music_use) customEditorFocus(Item::music_row);
        else if (horizontal < 0) customEditorFocus(Item::tab_music);
        else navigationBoundary();
        return true;
    }
    if (custom_game_ui::row(focus) == custom_game_ui::buttons_row && vertical < 0) {
        if (count) toRow(count - 1, Item::music_row); else customEditorFocus(Item::music_query);
        return true;
    }
    return false;
}
