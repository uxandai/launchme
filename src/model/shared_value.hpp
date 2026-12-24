#pragma once
// A value many copies of a game hold together. A library keeps the same game on several lists (the store's or the
// ROM folder's, the shelves, the platforms, the cards of the screen); with these a copy of its paths and commands is a
// pointer, and an empty one costs nothing more. Read it like the value itself; edit() gives a copy of one's own to
// change. Copies may be made and dropped on any thread, one object belongs to one thread at a time, like shared_ptr.
#include <atomic>
#include <compare>
#include <concepts>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <ostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

template <class T>
class Shared {
public:
    Shared() = default;
    Shared(T value) { // Implicit: assigned like the value.
        if constexpr (requires { value.empty(); }) if (value.empty()) return;
        node_ = new Node{{1}, std::move(value)};
    }
    template <class U> requires (std::constructible_from<T, U> && !std::same_as<std::remove_cvref_t<U>, T> && !std::derived_from<std::remove_cvref_t<U>, Shared>)
    Shared(U&& value) : Shared(T(std::forward<U>(value))) {}
    Shared(const Shared& other) noexcept : node_(other.node_) { if (node_) node_->refs.fetch_add(1, std::memory_order_relaxed); }
    Shared(Shared&& other) noexcept : node_(std::exchange(other.node_, nullptr)) {}
    Shared& operator=(Shared other) noexcept { std::swap(node_, other.node_); return *this; }
    template <class U = T> requires std::same_as<U, T>
    Shared& operator=(U value) { return *this = Shared(std::move(value)); } // Also a braced list of its fields.
    ~Shared() { if (node_ && node_->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) delete node_; }

    const T& get() const {
        static const T none{};
        return node_ ? node_->value : none;
    }
    operator const T&() const { return get(); }
    explicit operator bool() const requires requires(const T& value) { static_cast<bool>(value); } { return static_cast<bool>(get()); }
    const T& operator*() const { return get(); }
    const T* operator->() const { return &get(); }
    T& edit() { // The value to change: this object's own from now on.
        if (!node_) node_ = new Node{{1}, T{}};
        else if (node_->refs.load(std::memory_order_acquire) != 1) *this = Shared(new Node{{1}, node_->value}, Adopt{});
        return node_->value;
    }
    bool shares(const Shared& other) const { return node_ == other.node_; }

private:
    struct Node { std::atomic<uint32_t> refs; T value; };
    struct Adopt {};
    Shared(Node* node, Adopt) : node_(node) {}
    Node* node_ = nullptr; // Null: an empty value.
};

template <class C>
class SharedString : public Shared<std::basic_string<C>> {
public:
    using Text = std::basic_string<C>;
    using View = std::basic_string_view<C>;
    using Shared<Text>::Shared;
    SharedString() = default;
    operator View() const { return this->get(); }
    bool empty() const { return this->get().empty(); }
    size_t size() const { return this->get().size(); }
    const C* c_str() const { return this->get().c_str(); }
    const C* data() const { return this->get().data(); }
    auto begin() const { return this->get().begin(); }
    auto end() const { return this->get().end(); }
    bool starts_with(View text) const { return View(this->get()).starts_with(text); }
    bool ends_with(View text) const { return View(this->get()).ends_with(text); }
    static constexpr size_t npos = Text::npos;
    const C& operator[](size_t at) const { return this->get()[at]; }
    const C& front() const { return this->get().front(); }
    const C& back() const { return this->get().back(); }
    size_t find_first_of(View set, size_t from = 0) const { return View(this->get()).find_first_of(set, from); }
    size_t find_first_of(const C* set, size_t from, size_t count) const { return this->get().find_first_of(set, from, count); }
    size_t find(C letter, size_t from = 0) const { return this->get().find(letter, from); }
    size_t find(View text, size_t from = 0) const { return View(this->get()).find(text, from); }
    Text substr(size_t from, size_t count = Text::npos) const { return this->get().substr(from, count); }
    void clear() { *this = {}; }
    friend bool operator==(const SharedString& a, const SharedString& b) { return a.shares(b) || a.get() == b.get(); }
    friend bool operator==(const SharedString& a, const Text& b) { return a.get() == b; }
    friend bool operator==(const SharedString& a, View b) { return View(a.get()) == b; }
    friend bool operator==(const SharedString& a, const C* b) { return a.get() == b; }
    friend std::strong_ordering operator<=>(const SharedString& a, const SharedString& b) { return a.get().compare(b.get()) <=> 0; }
    friend Text operator+(const SharedString& a, const Text& b) { return a.get() + b; }
    friend Text operator+(const Text& a, const SharedString& b) { return a + b.get(); }
    friend Text operator+(Text&& a, const SharedString& b) { return std::move(a) + b.get(); }
    friend Text operator+(const SharedString& a, const C* b) { return a.get() + b; }
    friend Text operator+(const C* a, const SharedString& b) { return a + b.get(); }
    friend Text operator+(const SharedString& a, C b) { return a.get() + b; }
    friend Text operator+(C a, const SharedString& b) { return a + b.get(); }
    friend std::basic_ostream<C>& operator<<(std::basic_ostream<C>& out, const SharedString& a) { return out << a.get(); }
};
using SharedText = SharedString<char>;
using SharedWideText = SharedString<wchar_t>;

class SharedPath : public Shared<std::filesystem::path> {
public:
    using Path = std::filesystem::path;
    using Shared<Path>::Shared;
    SharedPath() = default;
    bool empty() const { return get().empty(); }
    const Path::value_type* c_str() const { return get().c_str(); }
    const Path::string_type& native() const { return get().native(); }
    std::wstring wstring() const { return get().wstring(); }
    std::wstring generic_wstring() const { return get().generic_wstring(); }
    std::string string() const { return get().string(); }
    std::string generic_string() const { return get().generic_string(); }
    std::u8string u8string() const { return get().u8string(); }
    std::u8string generic_u8string() const { return get().generic_u8string(); }
    Path parent_path() const { return get().parent_path(); }
    Path filename() const { return get().filename(); }
    Path stem() const { return get().stem(); }
    Path extension() const { return get().extension(); }
    Path root_name() const { return get().root_name(); }
    Path root_path() const { return get().root_path(); }
    Path lexically_normal() const { return get().lexically_normal(); }
    Path lexically_relative(const Path& base) const { return get().lexically_relative(base); }
    bool has_filename() const { return get().has_filename(); }
    bool has_parent_path() const { return get().has_parent_path(); }
    bool has_extension() const { return get().has_extension(); }
    bool is_absolute() const { return get().is_absolute(); }
    bool is_relative() const { return get().is_relative(); }
    auto begin() const { return get().begin(); }
    auto end() const { return get().end(); }
    void clear() { *this = {}; }
    friend bool operator==(const SharedPath& a, const SharedPath& b) { return a.shares(b) || a.get() == b.get(); }
    friend bool operator==(const SharedPath& a, const Path& b) { return a.get() == b; }
    friend bool operator==(const SharedPath& a, const std::wstring& b) { return a.get() == Path(b); }
    friend std::strong_ordering operator<=>(const SharedPath& a, const SharedPath& b) { return a.get().compare(b.get()) <=> 0; }
    friend Path operator/(const SharedPath& a, const Path& b) { return a.get() / b; }
};
template <class C> struct std::hash<SharedString<C>> { size_t operator()(const SharedString<C>& value) const { return std::hash<std::basic_string<C>>{}(value.get()); } };
