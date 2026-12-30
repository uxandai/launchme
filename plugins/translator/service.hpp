#pragma once
#include "translator.hpp"
#include "../../src/plugins/json.hpp"

#include <deque>
#include <filesystem>
#include <map>
#include <string>

namespace screen_translator {

class Service {
public:
    explicit Service(HttpFn transport = nullptr);
    json::Value dispatch(const json::Value& request);
private:
    json::Value handleTranslateScreen(const json::Value& params, const Config& cfg, bool polish);
    json::Value handleCommand(const json::Value& params, const Config& cfg, bool polish);
    json::Value handleWidget(const json::Value& params, const Config& cfg, bool polish);
    json::Value buildHistoryPage(bool polish) const;
    Config readConfig(const json::Value& settings) const;
    void recordHistory(const std::string& original, const std::string& translated, const std::string& target_lang);
    void persistCache() const;

    HttpFn transport_;
    std::filesystem::path data_dir_;
    std::map<std::string, std::string> cache_;
    std::deque<HistoryItem> history_;
    std::string last_live_signature_;
    bool cache_loaded_ = false;
};

} // namespace screen_translator
