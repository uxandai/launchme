#include "renderer.hpp"
#include "../store/epic_account.hpp"
#include "../store/amazon.hpp"
#include "../store/xbox_account.hpp"
#include <cmath>

void Renderer::drawInstallDisc(float cx, float cy, float radius, float opacity, bool moving) {
    brush(D2D1::ColorF(0.015f, 0.02f, 0.03f, opacity * 0.84f));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius + 5, radius + 5), solid_.Get());
    brush(D2D1::ColorF(0.82f, 0.87f, 0.91f, opacity));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), solid_.Get());
    const float angle = moving ? elapsed_ * 3.4f : 0.5f;
    for (int spoke = 0; spoke < 2; ++spoke) {
        const float a = angle + spoke * 3.14159265f;
        line(cx + std::cos(a) * radius * 0.36f, cy + std::sin(a) * radius * 0.36f,
             cx + std::cos(a) * radius * 0.86f, cy + std::sin(a) * radius * 0.86f,
             D2D1::ColorF(0.35f, 0.66f, 0.76f, opacity), radius * 0.22f);
    }
    brush(D2D1::ColorF(0.05f, 0.07f, 0.09f, opacity));
    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius * 0.25f, radius * 0.25f), solid_.Get());
}
void Renderer::drawGogInstall() {
    if (!context_->gog_install || !context_->gog_install->open) return;
    if (desktopDialogs()) { drawDesktopGogInstall(); return; } // Desktop mode: desktop_dialogs_renderer.cpp.
    const auto& ui = *context_->gog_install;
    const auto& state = ui.snapshot;
    const bool epic = gog_install_ui::helperInstall(ui.game.source), steam = ui.steam;
    const bool xbox = ui.game.source == GameSource::xbox;
    const bool bnet = ui.game.source == GameSource::battlenet;
    const bool amazon = ui.game.source == GameSource::amazon || xbox || bnet; // Nile and the Xbox helper report bytes, Legendary percent.
    const gog_install_ui::Layout layout{viewport_.width, viewport_.height, epic || steam};
    const auto panel = layout.panel();
    const auto rect = [](settings_ui::Rect r) { return D2D1::RectF(r.left, r.top, r.right, r.bottom); };
    const float ease = modalEntrance(9, 0.17f);
    brush(D2D1::ColorF(0, 0.72f * ease)); target_->FillRectangle(D2D1::RectF(0, 0, viewport_.width, viewport_.height), solid_.Get());
    D2D1_MATRIX_3X2_F base{}; target_->GetTransform(&base);
    const float sc = 0.96f + 0.04f * ease;
    target_->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc, D2D1::Point2F((panel.left + panel.right) * 0.5f, (panel.top + panel.bottom) * 0.5f)) *
                          D2D1::Matrix3x2F::Translation(0, 18.0f * (1.0f - ease)) * base);
    tvModalShadow(rect(panel), 22, ease);
    const auto glass = glassPanel(D2D1::RoundedRect(rect(panel), 22, 22));
    const bool fading = ease < 0.999f;
    if (fading) target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), ease), nullptr);
    struct Restore { Renderer* self; bool fading; D2D1_MATRIX_3X2_F base; ~Restore() { if (fading) self->target_->PopLayer(); self->target_->SetTransform(base); } } restore{this, fading, base};
    glassFill(glass, D2D1::ColorF(0.045f, 0.05f, 0.06f, 0.94f));
    if (panel_borders_) { brush(D2D1::ColorF(1, 1, 1, 0.16f)); target_->DrawRoundedRectangle(D2D1::RoundedRect(rect(panel), 22, 22), solid_.Get(), 1.0f); }
    // Title with the status directly beneath; the capitals start at the 32 px padding line.
    textGroup(ui.game.name, bnet && !gog_install_ui::updateReady(ui) ? gog_install_ui::openBnetStatus(ui) : steam ? gog_install_ui::steamInstallStatus(ui) : gog_install_ui::updateReady(ui) ? gog_install_ui::updateStatus() : ui.game.source == GameSource::xbox ? xbox_account::installStatusText(state) : epic && !amazon ? epic::installStatusText(state) : gog::installStatusText(state),
              panel.left + 32, panel.top + 32, 770, category_font_.Get(), palette::text(),
              settings_body_font_.Get(), palette::muted(), 2, true);
    if (state.busy() || (steam && ui.steam_busy)) drawInstallDisc(panel.right - 48, panel.top + 48, 18, 1, true);
    if (state.state == gog::InstallState::downloading && state.total) {
        const float ratio = static_cast<float>(static_cast<double>(state.done) / state.total);
        const auto bar = layout.progress();
        brush(uiAccent()); target_->FillRectangle(D2D1::RectF(bar.left, bar.top, bar.left + (bar.right - bar.left) * std::clamp(ratio, 0.0f, 1.0f), bar.bottom), solid_.Get());
    }
    std::wstring variant = tr(L"Brak dostępnych wariantów");
    if (ui.variant >= 0 && ui.variant < static_cast<int>(state.choices.size())) {
        const auto& choice = state.choices[ui.variant];
        variant = choice.language + (choice.version.empty() ? L"" : L" · " + choice.version) + L" · " + std::to_wstring(choice.bytes / (1024 * 1024)) + L" MiB";
    }
    const std::array<std::wstring, 5> labels = steam ?
        std::array<std::wstring, 5>{tr(L"Biblioteka Steam"), tr(L"Okno instalacji Steam"), {}, gog_install_ui::action(ui), tr(L"Powrót")} :
        std::array<std::wstring, 5>{bnet ? std::wstring(L"Battle.net · Windows") : xbox ? std::wstring(L"Xbox · Windows (Xodus)") : amazon ? std::wstring(L"Amazon Games · Windows") : epic ? std::wstring(L"Epic Games · Windows") : std::wstring(tr(L"Język / wersja")), tr(L"Folder gry"),
                                    tr(L"Folder pobierania (tymczasowo)"), gog_install_ui::action(ui), tr(L"Powrót")};
    const std::array<std::wstring, 3> values = steam ?
        std::array<std::wstring, 3>{gog_install_ui::steamLibraryText(ui) + (ui.libraries.size() > 1 ? L"  ◀ ▶" : L""), tr(L"Wybór biblioteki i instalacja w samym Steamie"), {}} :
        std::array<std::wstring, 3>{bnet ? (ui.game.source_id == "WoWF" ?
            std::wstring(tr(L"OpenBNet · Gra wymaga abonamentu WoW lub czasu gry.")) : std::wstring(L"OpenBNet")) : xbox ? L"launchme-xbox " + std::wstring(xbox_account::helper_version) : amazon ? L"Nile " + std::wstring(amazon::helper_version) : epic ? std::wstring(L"Legendary 0.21.1") : variant, ui.request.install_directory.wstring(), ui.request.download_root.wstring()};
    for (int i = 0; i < 5; ++i) {
        if ((epic || steam) && i == 2) continue;
        const auto r = layout.row(i);
        const bool early_play = bnet && i == 0 && state.playable && !state.waiting_for_game;
        const bool action_row = i >= 3 || early_play;
        const bool focused = i == ui.row;
        if (action_row) {
            const auto ink = drawButton(rect(r), focused ? 1.0f : 0.0f, 1, false);
            textLine(early_play ? std::wstring(tr(L"Graj")) : labels[i], r.left + 20, (r.top + r.bottom) * 0.5f, r.right - r.left - 40, menu_font_.Get(), ink, DWRITE_TEXT_ALIGNMENT_CENTER);
        } else {
            brush(palette::gray(1, focused ? 0.12f : 0.035f)); target_->FillRoundedRectangle(D2D1::RoundedRect(rect(r), 16, 16), solid_.Get());
            textGroup(labels[i], values[i], r.left + 16, (r.top + r.bottom) * 0.5f, r.right - r.left - 32,
                      menu_font_.Get(), palette::text(), settings_body_font_.Get(), palette::muted(), 1);
        }
    }
    if (state.state == gog::InstallState::downloading && (!epic || amazon || state.total))
        textLine(epic && !amazon ? std::to_wstring(state.done / 100) + L"%" : std::to_wstring(state.done / (1024 * 1024)) + L" / " + std::to_wstring(state.total / (1024 * 1024)) + L" MiB",
                 panel.left + 32, panel.bottom - 50, 836, settings_body_font_.Get(), D2D1::ColorF(0x98a4ac));
}
