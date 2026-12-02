#include "launch_diagnosis.hpp"
#include "../i18n/i18n.hpp"
#include "../platform/ascii_text.hpp"

#include <initializer_list>

namespace launch_diagnosis {
namespace {
bool hasAny(std::string_view low, std::initializer_list<std::string_view> needles) {
    for (const auto needle : needles) {
        if (low.find(needle) != std::string_view::npos) return true;
    }
    return false;
}
} // namespace

Result diagnose(const Context& ctx) {
    const std::string low = ascii_text::lower(ctx.log_tail);

    if (ctx.executable_missing || hasAny(low, {"error_file_not_found", "0x80070002", "no such file or directory", "cannot find the file specified"})) {
        return {true,
                std::wstring(tr(L"Nie znaleziono pliku gry")),
                std::wstring(tr(L"Plik wykonywalny został przeniesiony, usunięty albo zablokowany przez antywirus.")),
                std::wstring(tr(L"Sprawdź pliki")),
                FixKind::verify_files};
    }

    if (!ctx.missing_bios.empty()) {
        return {true,
                std::wstring(tr(L"Brak wymaganego pliku BIOS")),
                std::wstring(tr(L"Ten system wymaga pliku BIOS: ")) + ctx.missing_bios,
                std::wstring(tr(L"Ustawienia emulacji")),
                FixKind::open_bios};
    }

    if (ctx.anticheat_blocked) {
        const std::wstring ac = ctx.anticheat_name.empty() ? std::wstring(L"Anti-Cheat") : ctx.anticheat_name;
        return {true,
                std::wstring(tr(L"Gra zablokowana przez Anti-Cheat")),
                ac + L" " + std::wstring(tr(L"nie zezwala na uruchomienie tej gry pod Protonem/Wine.")),
                std::wstring(tr(L"Pokaż log")),
                FixKind::open_log};
    }

    if (hasAny(low, {"vcruntime140", "msvcp140", "mfc140", "d3dx9_", "xinput1_3", "0xc0000135", "status_dll_not_found", "module not found"})) {
        return {true,
                std::wstring(tr(L"Brak bibliotek Visual C++ lub DirectX")),
                ctx.linux_proton
                    ? std::wstring(tr(L"Prefiks Wine nie ma wymaganych bibliotek runtime (np. vcrun2022)."))
                    : std::wstring(tr(L"W systemie brakuje pakietu Visual C++ Redistributable lub DirectX.")),
                ctx.linux_proton ? std::wstring(tr(L"Zainstaluj vcrun2022")) : std::wstring(tr(L"Sprawdź pliki")),
                FixKind::install_vcredist};
    }

    if (hasAny(low, {"failed to create vulkan instance", "vk_error_incompatible_driver", "vk_error_initialization_failed",
                     "dxvk: no adapters found", "err:vulkan", "d3d12: failed to create"})) {
        return {true,
                std::wstring(tr(L"Błąd sterownika Vulkan / DXVK")),
                std::wstring(tr(L"Karta graficzna lub sterownik odrzucił inicjalizację Vulkan/DXVK.")),
                std::wstring(tr(L"Opcje zgodności")),
                FixKind::open_compat};
    }

    if (hasAny(low, {"bwrap:", "unprivileged user namespaces", "setting up uid map: permission denied"})) {
        return {true,
                std::wstring(tr(L"Sandbox bubblewrap jest zablokowany")),
                std::wstring(tr(L"System blokuje nieuprzywilejowane przestrzenie nazw dla bwrap. Wyłącz sandbox dla tej gry albo zezwól na user namespaces.")),
                std::wstring(tr(L"Opcje zgodności")),
                FixKind::open_compat};
    }

    if (hasAny(low, {"device_limit", "xbox_license", "no valid offline lease"})) {
        return {true,
                std::wstring(tr(L"Brak ważnej licencji Xbox")),
                std::wstring(tr(L"Sprawdź połączenie z kontem Xbox, limit urządzeń lub status Game Pass.")),
                std::wstring(tr(L"Pokaż log")),
                FixKind::open_log};
    }

    // Fast non-zero exit (< 8 s): generic helpful pointer to the game log.
    if (ctx.exit_code != 0 && ctx.runtime_seconds >= 0.0 && ctx.runtime_seconds < 8.0) {
        return {true,
                std::wstring(tr(L"Gra zamknęła się zaraz po starcie")),
                std::wstring(tr(L"Proces zakończył się kodem ")) + std::to_wstring(ctx.exit_code) + L".",
                std::wstring(tr(L"Pokaż log")),
                FixKind::open_log};
    }

    return {};
}

} // namespace launch_diagnosis
