#pragma once
// A list as long as the library that holds only what is used: a slot is made when it is first written, and given
// back by prune(). A library of 10 000 games has six such lists of pictures (renderer_fields.inc); most of their
// slots stay empty, and everything that walks them (uploads, a new device, the statistics) meets the used ones only.
// Slots do not move while the list grows or is reordered: a reference holds until prune(), clear(), resize() or remap()
// drops that very slot.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

template <class T>
class SparseSlots {
public:
    size_t size() const { return slots_.size(); }
    bool empty() const { return slots_.empty(); }
    size_t live() const { return live_.size(); } // The slots made.
    bool holds(size_t index) const { return index < slots_.size() && slots_[index]; }

    T& operator[](size_t index) { // To write: made when it is not there yet.
        auto& slot = slots_[index];
        if (!slot) { slot = std::make_unique<T>(); live_.push_back(static_cast<uint32_t>(index)); }
        return *slot;
    }
    const T& operator[](size_t index) const { // To read: an empty one stands for all that were never written.
        static const T none{};
        const auto& slot = slots_[index];
        return slot ? *slot : none;
    }
    T* find(size_t index) { return holds(index) ? slots_[index].get() : nullptr; }
    const T* find(size_t index) const { return holds(index) ? slots_[index].get() : nullptr; }

    void clear() { slots_.clear(); live_.clear(); }
    void resize(size_t count) { slots_.resize(count); collect(); }
    // slots[i] becomes the former slots[from[i]]; the others, and those past the end, go.
    void remap(const std::vector<size_t>& from) {
        std::vector<std::unique_ptr<T>> next(from.size());
        for (size_t i = 0; i < from.size(); ++i) if (from[i] < slots_.size()) next[i] = std::move(slots_[from[i]]);
        slots_ = std::move(next);
        collect();
    }
    void drop(size_t index) { if (auto* slot = find(index)) *slot = T{}; } // As new; prune() gives it back.
    // Gives back the slots for which `unused` holds.
    template <class Unused>
    void prune(Unused unused) {
        std::erase_if(live_, [&](uint32_t index) {
            auto& slot = slots_[index];
            if (!unused(std::as_const(*slot))) return false;
            slot.reset();
            return true;
        });
    }
    const std::vector<uint32_t>& used() const { return live_; } // Their indices, in no particular order.

    template <class Slots, class Value>
    class Walk {
    public:
        Walk(Slots* slots, size_t at) : slots_(slots), at_(at) {}
        Value& operator*() const { return *slots_->slots_[slots_->live_[at_]]; }
        Walk& operator++() { ++at_; return *this; }
        bool operator!=(const Walk& other) const { return at_ != other.at_; }
    private:
        Slots* slots_;
        size_t at_;
    };
    auto begin() { return Walk<SparseSlots, T>{this, 0}; }
    auto end() { return Walk<SparseSlots, T>{this, live_.size()}; }
    auto begin() const { return Walk<const SparseSlots, const T>{this, 0}; }
    auto end() const { return Walk<const SparseSlots, const T>{this, live_.size()}; }

private:
    void collect() {
        live_.clear();
        for (size_t i = 0; i < slots_.size(); ++i) if (slots_[i]) live_.push_back(static_cast<uint32_t>(i));
    }
    std::vector<std::unique_ptr<T>> slots_;
    std::vector<uint32_t> live_; // The slots made, each once.
};
