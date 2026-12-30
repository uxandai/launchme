// The power page in either drawer. Browsing a choice never sends a hardware command.
#include "launcher.hpp"
#include "../platform/text_encoding.hpp"
#include <algorithm>
#include <chrono>

namespace {
using drawer_page::Row;
using drawer_page::Kind;
using drawer_page::Id;
int position(const std::vector<std::string>& names, const std::string& value) {
    const auto at = std::find(names.begin(), names.end(), value);
    return at == names.end() ? 0 : 1 + static_cast<int>(at - names.begin());
}
}

bool Launcher::coolingOffered() const {
    return !cooling_.catalog.names.empty() || (gpu_tool_.kind == gpu_profiles::Kind::afterburner && !gpu_choices_.empty());
}

void Launcher::coolingFind() {
    auto& c = cooling_;
    if (!c.find || c.looking || !profileAllows(profiles::Action::settings)) return;
    const auto now = GetTickCount64();
    if (now < c.refresh || (c.refresh && drawer_page_.page != drawer_page::Page::power)) return;
    c.refresh = now + 30000;
#ifdef _WIN32
    gpuProfilesFind();
#endif
    c.looking = runOnWorker(c.find, [](Launcher& app, std::optional<cooling::Catalog> result) {
        auto& state = app.cooling_;
        state.looking = false;
        if (!result || *result == state.catalog) return;
        if (state.initialized && state.catalog.provider != result->provider && !result->provider.empty()) {
            const auto saved = app.library_state_.game_power.find(state.key);
            if (saved != app.library_state_.game_power.end() && saved->second.fan.provider == result->provider &&
                state.draft.fan == state.applied.fan && state.applied.fan.during.empty())
                state.draft.fan = state.applied.fan = saved->second.fan;
        }
        state.catalog = std::move(*result);
        app.drawerPageRepaint();
    });
}

void Launcher::coolingRows(std::vector<Row>& rows) {
    if (!coolingOffered() || !profileAllows(profiles::Action::settings)) return;
    auto& c = cooling_;
    const auto key = gamePowerKey();
    if (!c.initialized || c.key != key) {
        c.initialized = true;
        c.key = key;
        c.remember = library_state_.game_power.contains(key) ||
                     (gpu_tool_.kind == gpu_profiles::Kind::afterburner && library_state_.gpu_profiles.contains(key));
        c.applied = {};
        if (const auto p = library_state_.game_power.find(key); p != library_state_.game_power.end() && p->second.fan.provider == c.catalog.provider)
            c.applied.fan = p->second.fan;
        if (const auto g = library_state_.gpu_profiles.find(key); g != library_state_.gpu_profiles.end() && gpu_tool_.kind == gpu_profiles::Kind::afterburner)
            c.applied.gpu = g->second;
        c.draft = c.applied;
    }
    const auto first = rows.size();
    const auto add = [&](Id id, const wchar_t* title, const std::string& value, bool gpu) {
        const auto& names = gpu ? gpu_choices_ : c.catalog.names;
        const int chosen = position(names, value);
        auto label = value.empty() ? std::wstring(tr(L"Bez zmian")) : text_encoding::wide(value);
        if (!value.empty() && !chosen) label += L" · " + std::wstring(tr(L"Niedostępny"));
        else if (gpu && chosen) label = gpuProfileLabel(chosen);
        Row row{id, Kind::action, title, L"‹  " + label + L"  ›"};
        row.icon = gpu ? 0xE7F4 : 0xE9CA;
        row.chosen = chosen;
        row.apart = rows.size() == first;
        row.enabled = !c.busy;
        rows.push_back(std::move(row));
    };
    if (!c.catalog.names.empty()) {
        add(Id::fan, c.catalog.provider == "hhd" ? tr(L"Chłodzenie · HHD") : tr(L"Chłodzenie · Fan Control"), c.draft.fan.during, false);
        if (!key.empty() && c.catalog.provider == "fancontrol" && !c.draft.fan.during.empty())
            add(Id::fan_back, tr(L"Chłodzenie po grze"), c.draft.fan.after, false);
    }
    if (gpu_tool_.kind == gpu_profiles::Kind::afterburner && !gpu_choices_.empty()) {
        add(Id::gpu, L"MSI Afterburner", c.draft.gpu.during, true);
        if (!key.empty() && !c.draft.gpu.during.empty()) add(Id::gpu_back, tr(L"Afterburner po grze"), c.draft.gpu.after, true);
    }
    Row apply{Id::apply_profiles, Kind::action, c.busy ? tr(L"Stosowanie…") : tr(L"Zastosuj")};
    apply.icon = 0xE73E;
    apply.enabled = !c.busy && c.draft != c.applied;
    rows.push_back(std::move(apply));
}

bool Launcher::coolingStep(const Row& row, int by) {
    if (row.id < Id::fan || row.id > Id::apply_profiles) return false;
    auto& c = cooling_;
    if (!row.enabled || c.busy || !profileAllows(profiles::Action::settings) || c.key != gamePowerKey()) return true;
    if (row.id == Id::apply_profiles) {
        if (by || c.applied == c.draft) return true;
        c.pending.push_back({c.draft, c.key, true, c.remember});
        coolingPump();
        audio_.context();
    } else {
        const bool gpu = row.id == Id::gpu || row.id == Id::gpu_back;
        const auto& names = gpu ? gpu_choices_ : c.catalog.names;
        const int count = static_cast<int>(names.size()) + 1;
        const int next = by ? row.chosen + by : (row.chosen + 1) % count;
        if (next < 0 || next >= count) { navigationBoundary(); return true; }
        const auto value = next ? names[static_cast<size_t>(next - 1)] : std::string{};
        if (row.id == Id::gpu_back) c.draft.gpu.after = value;
        if (row.id == Id::fan_back) c.draft.fan.after = value;
        if (row.id == Id::gpu) c.draft.gpu = {value, next ? c.draft.gpu.after : std::string{}};
        if (row.id == Id::fan) c.draft.fan = next ? cooling::Choice{c.catalog.provider, value, c.draft.fan.after} : cooling::Choice{};
        audio_.navigate();
    }
    drawerPageRepaint();
    return true;
}

void Launcher::coolingStart(const std::string& key) {
    const auto found = library_state_.game_power.find(key);
    if (found == library_state_.game_power.end() || found->second.fan.during.empty() || !cooling_.set) return;
    const auto& fan = found->second.fan;
    auto& c = cooling_;
    c.sessions[key] = fan;
    std::erase(c.order, key);
    c.order.push_back(key);
    c.pending.push_back({{fan, {}}, key});
    coolingPump();
}

void Launcher::coolingEnd(const std::string& key) {
    auto& c = cooling_;
    if (c.key == key) c.initialized = false;
    if (!c.sessions.contains(key)) return;
    const bool current = !c.order.empty() && c.order.back() == key;
    const auto fan = c.sessions.at(key);
    c.sessions.erase(key);
    std::erase(c.order, key);
    if (!current) return;
    if (c.order.empty()) c.pending.push_back({{fan, {}}, {}, false, false, true});
    else c.pending.push_back({{c.sessions.at(c.order.back()), {}}, c.order.back()});
    coolingPump();
}

// Serialize changes and restores. A game can already have exited by the time its command finishes.
void Launcher::coolingPump() {
    auto& c = cooling_;
    if (c.busy || c.pending.empty()) return;
    auto job = std::move(c.pending.front());
    c.pending.erase(c.pending.begin());
    const auto& wanted = job.selection;
    bool fan = !job.manual || wanted.fan != c.applied.fan;
    const bool gpu = job.manual && wanted.gpu != c.applied.gpu;
    const bool temporary = !job.key.empty() && (!job.manual || job.remember || !wanted.fan.after.empty() || wanted.fan.provider == "hhd");
    auto choice = wanted.fan;
    std::string restore;
    if (job.restore) {
        if (choice.provider == "hhd") restore = c.original;
        else choice.during = c.original;
        fan = !c.original.empty();
        c.original.clear();
    }
    const auto command = gpu && !wanted.gpu.during.empty() ? gpu_profiles::applyCommand(gpu_tool_, wanted.gpu.during) : std::wstring{};
    struct Outcome { cooling::Result fan; bool gpu = false; };
    c.busy = true;
    runOnWorker([fan, gpu, choice, restore, command, job, set = c.set, runner = launch_script_run_, alive = alive_] {
        Outcome done;
        if (fan && !choice.during.empty()) {
            if (set) done.fan = set(choice, restore);
        } else done.fan.ok = true;
        if (!gpu || job.selection.gpu.during.empty()) done.gpu = true;
        else if (!command.empty()) {
            const auto result = runner ? runner(command, {}) : launch_scripts::run(command, {}, std::chrono::seconds(10), [alive] { return !alive->load(); });
            done.gpu = result.ok();
        }
        return done;
    }, [job, fan, gpu, temporary](Launcher& app, std::optional<Outcome> outcome) {
        auto& state = app.cooling_;
        state.busy = false;
        const auto done = outcome.value_or(Outcome{});
        const auto& selection = job.selection;
        const auto& key = job.key;
        const bool ended = !key.empty() && (!app.game_sessions_.contains(key) || app.game_sessions_.at(key).frozen());
        const bool same = job.manual && state.initialized && key == state.key;
        if (fan && done.fan.ok && !job.restore) {
            const bool edit_return = job.manual && selection.fan.provider == "fancontrol" &&
                                     state.order.size() == 1 && state.order.front() == key;
            if (temporary && !selection.fan.during.empty() && (state.original.empty() || edit_return))
                state.original = selection.fan.provider == "hhd" ? done.fan.previous : selection.fan.after;
            if (same) state.applied.fan = selection.fan;
            if (job.manual && temporary && !selection.fan.during.empty()) {
                state.sessions[key] = selection.fan;
                std::erase(state.order, key);
                state.order.push_back(key);
                if (ended) app.coolingEnd(key);
            }
            if (job.manual && job.remember) {
                auto& power = app.library_state_.game_power[key];
                power.fan = selection.fan;
                if (power.empty()) app.library_state_.game_power.erase(key);
                app.library_state_dirty_ = true;
            }
        }
        if (gpu && done.gpu) {
            if (same) state.applied.gpu = selection.gpu;
            if (job.remember) {
                if (selection.gpu.during.empty()) app.library_state_.gpu_profiles.erase(key);
                else app.library_state_.gpu_profiles[key] = selection.gpu;
                app.library_state_dirty_ = true;
            }
            if (!key.empty() && !selection.gpu.during.empty() && (job.remember || !selection.gpu.after.empty())) {
                if (ended) app.gpuProfileBack(selection.gpu.after);
                else app.gpu_sessions_[key].back = selection.gpu.after;
            }
        }
        if ((fan && !done.fan.ok) || (gpu && !done.gpu))
            app.showNotification(NotificationKind::error, tr(L"Nie zastosowano profilu"),
                fan && !done.fan.ok ? (selection.fan.provider == "hhd" ? L"Handheld Daemon" : L"Fan Control") : L"MSI Afterburner");
        if (job.manual) app.saveLibraryPreferences();
        app.coolingPump();
        app.drawerPageRepaint();
    });
}
