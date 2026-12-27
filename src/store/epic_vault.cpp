#include "epic_account.hpp"
#include "../platform/protected_file.hpp"
#include "../platform/text_encoding.hpp"
#include "../model/library_time.hpp"
#include <algorithm>
#include <iomanip>
#include <set>
#include <sstream>

namespace epic {
namespace {
// Epic's art addresses: none, "-" (none in the catalog) or an https URL.
bool artUrl(const std::string& url) {
    return url.empty() || url == "-" || (url.starts_with("https://") && url.size() <= 2048 &&
        std::all_of(url.begin(), url.end(), [](unsigned char c) { return c > 32 && c < 127 && c != '"'; }));
}
bool valid(const Session& s) {
    if (!identifier(s.tokens.account) || s.tokens.access.empty() || s.tokens.refresh.empty() ||
        s.tokens.access.size() > 8192 || s.tokens.refresh.size() > 8192 || !s.tokens.expires || s.games.size() > 10000 || (!s.synced_at && !s.games.empty())) return false;
    std::set<std::string> ids;
    for (const auto& g : s.games)
        if (g.source != GameSource::epic || g.kind != GameKind::store || g.installed || !identifier(g.source_id) ||
            !identifier(g.epic_namespace) || !identifier(g.epic_catalog) || g.name.empty() || g.name.size() > 2048 || g.epic_partner.size() > 256 ||
            !ids.insert(g.source_id).second || static_cast<unsigned>(g.visibility) > 2 ||
            !artUrl(g.store_tall_art) || !artUrl(g.store_wide_art) || !artUrl(g.store_logo_art)) return false;
    return true;
}
class DpapiVault final : public Vault {
    static constexpr size_t limit = 64 * 1024 * 1024;
    std::filesystem::path file_;
public:
    explicit DpapiVault(std::filesystem::path p) : file_(std::move(p)) {}
    Result loadAll(std::vector<Session>& out) override {
        out.clear(); std::error_code ec;
        if (!std::filesystem::exists(file_, ec)) return ec ? Result{Failure::storage} : Result{};
        auto text = protected_file::read(file_, limit);
        if (!text) return {Failure::storage};
        if (text->empty()) return {};
        std::istringstream data(*text); SecureZeroMemory(text->data(), text->size()); data.imbue(std::locale::classic());
        std::string header;
        size_t count = 1;
        if (!(data >> header)) return {Failure::storage};
        if (header == "launchme-epic-accounts-v1") {
            if (!(data >> count) || !count || count > 256) return {Failure::storage};
        } else data.seekg(0);
        std::vector<Session> sessions;
        std::set<std::string> ids;
        for (size_t i = 0; i < count; ++i) {
            auto& session = sessions.emplace_back();
            if (!readSession(data, session) || !ids.insert(session.tokens.account).second) return {Failure::storage};
        }
        data >> std::ws;
        if (!data.eof()) return {Failure::storage};
        out = std::move(sessions);
        return {};
    }
    static Result readSession(std::istream& data, Session& s) {
        std::string header; size_t count = 0;
        // v2 adds play time, v3 art, v4 acquisition dates; older files still load.
        if (!(data >> header) || (header != "launchme-epic-v1" && header != "launchme-epic-v2" && header != "launchme-epic-v3" && header != "launchme-epic-v4") ||
            !(data >> std::quoted(s.tokens.access) >> std::quoted(s.tokens.refresh) >> std::quoted(s.tokens.account) >> std::quoted(s.tokens.name) >> s.tokens.expires >> s.synced_at >> count) || count > 10000) return {Failure::storage};
        const bool playtime = header != "launchme-epic-v1", art = header == "launchme-epic-v3" || header == "launchme-epic-v4";
        for (size_t i = 0; i < count; ++i) {
            Game g; std::string name; int visibility = 0;
            if (!(data >> std::quoted(g.source_id) >> std::quoted(name) >> std::quoted(g.epic_namespace.edit()) >> std::quoted(g.epic_catalog.edit()) >> std::quoted(g.epic_partner.edit()) >> visibility) || visibility < 0 || visibility > 2) return {Failure::storage};
            if (playtime && !(data >> g.store_playtime_minutes)) return {Failure::storage};
            if (art && !(data >> std::quoted(g.store_tall_art.edit()) >> std::quoted(g.store_wide_art.edit()) >> std::quoted(g.store_logo_art.edit()))) return {Failure::storage};
            if (header == "launchme-epic-v4" && !(data >> g.added_at)) return {Failure::storage};
            g.added_at = library_time::seconds(g.added_at);
            g.source = GameSource::epic; g.kind = GameKind::store; g.installed = false;
            g.name = text_encoding::wide(name); g.visibility = static_cast<GameVisibility>(visibility); s.games.push_back(std::move(g));
        }
        return valid(s) ? Result{} : Result{Failure::storage};
    }
    static void writeSession(std::ostream& data, const Session& s) {
        data << "launchme-epic-v4\n" << std::quoted(s.tokens.access) << ' ' << std::quoted(s.tokens.refresh) << ' ' << std::quoted(s.tokens.account) << ' ' <<
            std::quoted(s.tokens.name) << ' ' << s.tokens.expires << ' ' << s.synced_at << ' ' << s.games.size() << '\n';
        for (const auto& g : s.games) data << std::quoted(g.source_id) << ' ' << std::quoted(text_encoding::utf8(g.name)) << ' ' << std::quoted(g.epic_namespace.get()) << ' ' <<
            std::quoted(g.epic_catalog.get()) << ' ' << std::quoted(g.epic_partner.get()) << ' ' << static_cast<int>(g.visibility) << ' ' << g.store_playtime_minutes << ' ' <<
            std::quoted(g.store_tall_art.get()) << ' ' << std::quoted(g.store_wide_art.get()) << ' ' << std::quoted(g.store_logo_art.get()) << ' ' << g.added_at << '\n';
    }
    bool saveAll(const std::vector<Session>& sessions) override {
        if (sessions.empty()) return clear();
        if (sessions.size() > 256) return false;
        std::ostringstream data; data.imbue(std::locale::classic());
        std::set<std::string> ids;
        if (sessions.size() > 1) data << "launchme-epic-accounts-v1 " << sessions.size() << '\n';
        for (const auto& s : sessions) {
            if (!valid(s) || !ids.insert(s.tokens.account).second) return false;
            writeSession(data, s);
            if (!data || static_cast<std::streamoff>(data.tellp()) > static_cast<std::streamoff>(limit - 4096)) return false;
        }
        auto text = data.str(); const auto saved = protected_file::write(file_, text, L"Launchme Epic account");
        SecureZeroMemory(text.data(), text.size()); return saved;
    }
    bool clear() override {
        if (!atomic_file::write(file_, std::string_view{})) return false;
        std::error_code ec; std::filesystem::remove(file_, ec); return true;
    }
};
}
std::unique_ptr<Vault> makeVault(const std::filesystem::path& file) { return std::make_unique<DpapiVault>(file); }
}
