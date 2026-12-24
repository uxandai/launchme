#pragma once
// A folder's entries in a range-for that never throws. directory_iterator's own error_code covers only its opening:
// ++ in a range-for throws, as when a network drive or a stick goes away meanwhile. Here the walk ends there instead.
#include <filesystem>
#include <system_error>

namespace dir_walk {
template <class Iterator> class Walk {
public:
    class Step {
    public:
        explicit Step(Iterator at) : at_(std::move(at)) {}
        const std::filesystem::directory_entry& operator*() const { return *at_; }
        Step& operator++() {
            std::error_code gone;
            at_.increment(gone);
            if (gone) at_ = Iterator{};
            return *this;
        }
        bool operator!=(const Step& other) const { return at_ != other.at_; }
    private:
        Iterator at_;
    };
    explicit Walk(const std::filesystem::path& folder, std::filesystem::directory_options options = std::filesystem::directory_options::skip_permission_denied) {
        std::error_code missing;
        at_ = Iterator(folder, options, missing);
        if (missing) at_ = Iterator{};
    }
    Step begin() const { return Step(at_); }
    Step end() const { return Step(Iterator{}); }
private:
    Iterator at_;
};
using Entries = Walk<std::filesystem::directory_iterator>;       // What lies in the folder.
using Tree = Walk<std::filesystem::recursive_directory_iterator>; // And in every folder in it.
}
