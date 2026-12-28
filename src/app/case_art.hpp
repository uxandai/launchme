#pragma once
// The scans of the boxes looked at last and of their neighbours, ready to draw (game_manual.cpp): a step back or on
// shows its box at once. Encoded pictures only, the oldest let go first.
#include "../ui/image_decoder.hpp"
#include "../ui/media_relief.hpp"

#include <algorithm>
#include <list>
#include <optional>
#include <string>
#include <utility>

struct CaseArt {
    ImageBytes front, back, spine, medium;     // Of the medium its sticker, or the disc alone.
    std::optional<media_relief::Tint> shell;   // The colour of a cartridge's plastic.
    bool open = false;                         // Its back and spine may still come from elsewhere (case_extras.hpp).
    size_t size() const { return imageSize(front) + imageSize(back) + imageSize(spine) + imageSize(medium); }
};

class CaseArtShelf {
public:
    static constexpr size_t max_boxes = 16, max_bytes = 48u * 1024 * 1024;
    const CaseArt* find(const std::string& id) {
        const auto it = at(id);
        if (it == boxes_.end()) return nullptr;
        boxes_.splice(boxes_.begin(), boxes_, it);
        return &boxes_.front().second;
    }
    bool contains(const std::string& id) const { return std::any_of(boxes_.begin(), boxes_.end(), [&](const auto& one) { return one.first == id; }); }
    void put(const std::string& id, CaseArt art) {
        if (const auto it = at(id); it != boxes_.end()) boxes_.erase(it);
        boxes_.emplace_front(id, std::move(art));
        size_t bytes = 0, count = 0;
        for (auto it = boxes_.begin(); it != boxes_.end(); ++it) {
            bytes += it->second.size();
            if (++count > 1 && (count > max_boxes || bytes > max_bytes)) { boxes_.erase(it, boxes_.end()); break; }
        }
    }
    void clear() { boxes_.clear(); }
private:
    std::list<std::pair<std::string, CaseArt>>::iterator at(const std::string& id) { return std::find_if(boxes_.begin(), boxes_.end(), [&](const auto& one) { return one.first == id; }); }
    std::list<std::pair<std::string, CaseArt>> boxes_; // The one used last first.
};
