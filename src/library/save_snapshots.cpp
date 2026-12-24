#include "save_snapshots.hpp"
#include "../model/key_codec.hpp"
#include "../platform/atomic_file.hpp"
#include "../platform/file_io.hpp"
#include "../platform/text_encoding.hpp"
#include "../platform/unix_time.hpp"

#include <algorithm>
#include <ctime>
#include <cwchar>
#include <optional>
#include <set>
#include <sstream>
#include <tuple>

namespace save_snapshots {
namespace {
namespace fs = std::filesystem;
constexpr const wchar_t* undo_folder = L"_undo";
constexpr std::string_view magic = "launchme-saves\t1";

struct Walk {
    uint32_t files = 0;
    uint64_t bytes = 0;
    uint64_t signature = 1469598103934665603ULL; // FNV-1a over every file's path, size and time.
    void mix(std::string_view text) { for (const unsigned char ch : text) { signature ^= ch; signature *= 1099511628211ULL; } }
};

// Every file under the items, as Walk counts them (the order is the items', then the folder's sorted).
void walk(const std::vector<fs::path>& items, Walk& out) {
    std::error_code ec;
    for (const auto& item : items) {
        if (fs::is_regular_file(item, ec)) {
            const auto size = fs::file_size(item, ec);
            const auto time = static_cast<int64_t>(fs::last_write_time(item, ec).time_since_epoch().count());
            out.mix(text_encoding::utf8Lenient(item.wstring())); out.mix(std::to_string(size)); out.mix(std::to_string(time));
            ++out.files; out.bytes += size;
            continue;
        }
        if (!fs::is_directory(item, ec)) continue;
        std::vector<std::pair<std::wstring, std::pair<uint64_t, long long>>> found;
        for (fs::recursive_directory_iterator it(item, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code file_ec;
            if (!it->is_regular_file(file_ec)) continue;
            found.push_back({it->path().lexically_relative(item).wstring(),
                             {it->file_size(file_ec), it->last_write_time(file_ec).time_since_epoch().count()}});
        }
        std::sort(found.begin(), found.end());
        out.mix(text_encoding::utf8Lenient(item.wstring()));
        for (const auto& [relative, facts] : found) {
            out.mix(text_encoding::utf8Lenient(relative)); out.mix(std::to_string(facts.first)); out.mix(std::to_string(facts.second));
            ++out.files; out.bytes += facts.first;
        }
    }
}

std::string hex(uint64_t value) {
    std::string text(16, '0');
    for (int i = 15; i >= 0; --i, value >>= 4) text[static_cast<size_t>(i)] = "0123456789abcdef"[value & 15];
    return text;
}

// "20261218-143205" in local time.
std::wstring stamp(uint64_t seconds) {
    const auto value = static_cast<std::time_t>(seconds);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &value);
#else
    localtime_r(&value, &local);
#endif
    wchar_t text[32]{};
    std::wcsftime(text, 32, L"%Y%m%d-%H%M%S", &local);
    return text;
}

// A link to a folder (a Windows junction too). What it leads to is not this folder's: neither copied nor removed.
bool folderLink(const fs::directory_entry& entry) {
    std::error_code ec, target_ec;
    const auto type = entry.symlink_status(ec).type();
    return type != fs::file_type::directory && type != fs::file_type::regular && entry.is_directory(target_ec);
}

// A folder's contents (not the folder itself, which may be a link EmuDeck made) copied into `to`.
bool copyTree(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::create_directories(to, ec);
    bool ok = true;
    for (fs::recursive_directory_iterator it(from, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code item_ec;
        const auto target = to / it->path().lexically_relative(from);
        if (folderLink(*it)) continue;
        if (it->is_directory(item_ec)) { fs::create_directories(target, item_ec); continue; }
        if (!it->is_regular_file(item_ec)) continue;
        fs::create_directories(target.parent_path(), item_ec);
        if (!fs::copy_file(it->path(), target, fs::copy_options::overwrite_existing, item_ec)) ok = false;
    }
    return ok && !ec;
}

struct Written { bool ok = false; std::wstring error; };

// One backup of the items into `folder` (made beside it as .part, then renamed).
Written write(const fs::path& folder, const std::vector<fs::path>& items, const Walk& facts) {
    std::error_code ec;
    auto part = folder; part += L".part";
    fs::remove_all(part, ec);
    fs::create_directories(part / L"data", ec);
    if (ec) return {false, L"Cannot create " + part.wstring()};
    std::ostringstream index;
    index << magic << '\n' << "when\t" << unix_time::now() << '\n' << "files\t" << facts.files << '\n'
          << "bytes\t" << facts.bytes << '\n' << "sig\t" << hex(facts.signature) << '\n';
    size_t n = 0;
    for (const auto& item : items) {
        const auto data = part / L"data" / std::to_wstring(n);
        if (fs::is_regular_file(item, ec)) {
            fs::create_directories(data, ec);
            if (!fs::copy_file(item, data / item.filename(), fs::copy_options::overwrite_existing, ec)) { fs::remove_all(part, ec); return {false, L"Cannot copy " + item.wstring()}; }
            index << "item\tF\t" << text_encoding::utf8Lenient(item.wstring()) << '\n';
        } else if (fs::is_directory(item, ec)) {
            if (!copyTree(item, data)) { fs::remove_all(part, ec); return {false, L"Cannot copy " + item.wstring()}; }
            index << "item\tD\t" << text_encoding::utf8Lenient(item.wstring()) << '\n';
        } else continue;
        ++n;
    }
    if (!atomic_file::write(part / L"snapshot.tsv", index.str())) { fs::remove_all(part, ec); return {false, L"Cannot write snapshot.tsv"}; }
    fs::rename(part, folder, ec);
    if (ec) { fs::remove_all(part, ec); return {false, L"Cannot rename " + part.wstring()}; }
    return {true, {}};
}

struct Index {
    Snapshot snapshot;
    std::string signature;
    std::vector<bool> folders; // Per item: a folder (D) or a file (F).
};

std::optional<Index> read(const fs::path& folder) {
    const auto text = file_io::readText(folder / L"snapshot.tsv", 4 * 1024 * 1024);
    if (!text.starts_with(magic)) return std::nullopt;
    Index index;
    index.snapshot.name = folder.filename().wstring();
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto tab = line.find('\t');
        if (tab == std::string::npos) continue;
        const auto field = line.substr(0, tab), value = line.substr(tab + 1);
        const auto number = [&] { try { return std::stoull(value); } catch (...) { return 0ULL; } };
        if (field == "when") index.snapshot.when = number();
        else if (field == "files") index.snapshot.files = static_cast<uint32_t>(number());
        else if (field == "bytes") index.snapshot.bytes = number();
        else if (field == "sig") index.signature = value;
        else if (field == "item" && value.size() > 2 && value[1] == '\t') {
            index.folders.push_back(value[0] == 'D');
            index.snapshot.items.emplace_back(text_encoding::wideLenient(value.substr(2)));
        }
    }
    return index;
}

// Newest first by the time written in each: the names are local time, which goes back an hour in autumn. Of one
// second, by the number their names end with.
std::vector<fs::path> snapshotFolders(const fs::path& bucket) {
    std::vector<std::pair<std::tuple<uint64_t, size_t, std::wstring>, fs::path>> found;
    std::error_code ec;
    for (fs::directory_iterator it(bucket, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code item_ec;
        const auto name = it->path().filename().wstring();
        if (!it->is_directory(item_ec) || name.starts_with(undo_folder) || name.ends_with(L".part")) continue;
        if (const auto index = read(it->path())) found.push_back({{index->snapshot.when, name.size(), name}, it->path()});
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<fs::path> folders;
    for (auto& [order, folder] : found) folders.push_back(std::move(folder));
    return folders;
}

void prune(const fs::path& bucket, int keep) {
    const auto folders = snapshotFolders(bucket);
    std::error_code ec;
    for (size_t i = static_cast<size_t>(std::max(keep, 1)); i < folders.size(); ++i) fs::remove_all(folders[i], ec);
}
} // namespace

Result create(const fs::path& bucket, const std::vector<fs::path>& items, int keep, const std::wstring& title, const std::string& key,
              const Cancelled& cancelled) {
    Result result;
    Walk facts;
    walk(items, facts);
    if (facts.files == 0) { result.error = L"no files"; return result; }
    if (cancelled && cancelled()) { result.error = L"cancelled"; return result; }
    const auto folders = snapshotFolders(bucket);
    if (!folders.empty())
        if (const auto newest = read(folders.front()); newest && newest->signature == hex(facts.signature)) {
            result.ok = result.unchanged = true; result.files = facts.files; result.bytes = facts.bytes; result.name = newest->snapshot.name;
            return result;
        }
    std::error_code ec;
    fs::create_directories(bucket, ec);
    atomic_file::write(bucket / L"about.txt", text_encoding::utf8Lenient(title) + "\n" + key + "\n");
    const auto base = stamp(unix_time::now());
    int taken = 0; // The highest number of this second, also when the lower ones were removed since.
    for (const auto& folder : folders)
        if (const auto other = folder.filename().wstring(); other == base) taken = std::max(taken, 1);
        else if (other.starts_with(base + L"-")) taken = std::max(taken, static_cast<int>(std::wcstol(other.c_str() + base.size() + 1, nullptr, 10)));
    auto name = taken ? base + L"-" + std::to_wstring(taken + 1) : base;
    for (int n = taken + 2; fs::exists(bucket / name, ec); ++n) name = base + L"-" + std::to_wstring(n);
    const auto written = write(bucket / name, items, facts);
    if (!written.ok) { result.error = written.error; return result; }
    prune(bucket, keep);
    result.ok = true; result.files = facts.files; result.bytes = facts.bytes; result.name = name;
    return result;
}

std::vector<Snapshot> list(const fs::path& bucket) {
    std::vector<Snapshot> snapshots;
    for (const auto& folder : snapshotFolders(bucket))
        if (auto index = read(folder)) snapshots.push_back(std::move(index->snapshot));
    for (const auto& folder : snapshotFolders(bucket / undo_folder))
        if (auto index = read(folder)) { index->snapshot.undo = true; index->snapshot.name = std::wstring(undo_folder) + L"/" + index->snapshot.name; snapshots.push_back(std::move(index->snapshot)); }
    return snapshots;
}

Result restore(const fs::path& bucket, const std::wstring& name) {
    Result result;
    const auto folder = bucket / fs::path(name).make_preferred();
    const auto index = read(folder);
    if (!index || index->snapshot.items.empty()) { result.error = L"No backup " + name; return result; }
    const auto& items = index->snapshot.items;
    const auto dataOf = [&](size_t n) { return folder / L"data" / std::to_wstring(n); };
    for (size_t n = 0; n < items.size(); ++n) { // Whole, before anything is touched.
        std::error_code ec;
        if (index->folders[n] ? !fs::is_directory(dataOf(n), ec) : !fs::is_regular_file(dataOf(n) / items[n].filename(), ec)) {
            result.error = L"No backup of " + items[n].wstring();
            return result;
        }
    }
    // What is there now goes to _undo first (not for a restore of _undo itself).
    if (!name.starts_with(undo_folder)) {
        Walk now;
        walk(items, now);
        std::error_code ec;
        if (now.files) {
            const auto undo = bucket / undo_folder;
            auto staging = undo; staging += L".new";
            fs::remove_all(staging, ec);
            fs::create_directories(staging, ec);
            const auto written = write(staging / stamp(unix_time::now()), items, now);
            if (!written.ok) { fs::remove_all(staging, ec); result.error = written.error; return result; }
            auto old = undo; old += L".old";
            std::error_code old_ec;
            fs::remove_all(old, old_ec);
            fs::rename(undo, old, old_ec); // None the first time.
            ec.clear();
            fs::rename(staging, undo, ec);
            if (ec) { // Without a way back the saves stay as they are.
                result.error = L"Cannot write " + undo.wstring();
                if (!old_ec) fs::rename(old, undo, old_ec);
                fs::remove_all(staging, old_ec);
                return result;
            }
            fs::remove_all(old, old_ec);
        }
    }
    std::error_code ec;
    for (size_t n = 0; n < items.size(); ++n) {
        const auto data = dataOf(n);
        const auto& target = items[n];
        if (index->folders[n]) {
            // Its contents replaced whole: files the backup does not have would mix two saves.
            std::vector<fs::path> there; // Listed first: removing while listing can pass some over.
            if (fs::is_directory(target, ec))
                for (fs::directory_iterator it(target, ec), end; !ec && it != end; it.increment(ec)) if (!folderLink(*it)) there.push_back(it->path());
            for (const auto& path : there) {
                std::error_code item_ec;
                fs::remove_all(path, item_ec);
                if (item_ec) result.error = L"Cannot replace " + path.wstring();
            }
            if (!copyTree(data, target)) result.error = L"Cannot restore " + target.wstring();
        } else {
            fs::create_directories(target.parent_path(), ec);
            if (!fs::copy_file(data / target.filename(), target, fs::copy_options::overwrite_existing, ec)) result.error = L"Cannot restore " + target.wstring();
        }
    }
    result.ok = result.error.empty();
    result.files = index->snapshot.files; result.bytes = index->snapshot.bytes; result.name = name;
    return result;
}

std::vector<Bucket> buckets(const fs::path& root) {
    std::vector<Bucket> found;
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code item_ec;
        if (!it->is_directory(item_ec)) continue;
        const auto about = file_io::readText(it->path() / L"about.txt", 64 * 1024);
        if (about.empty()) continue;
        const auto newline = about.find('\n');
        Bucket bucket;
        bucket.folder = it->path();
        bucket.title = text_encoding::wideLenient(about.substr(0, newline));
        if (newline != std::string::npos) {
            bucket.key = about.substr(newline + 1);
            while (!bucket.key.empty() && (bucket.key.back() == '\n' || bucket.key.back() == '\r')) bucket.key.pop_back();
        }
        found.push_back(std::move(bucket));
    }
    return found;
}

namespace {
struct Held { fs::path folder; uint64_t when = 0, bytes = 0; bool newest = false; };
std::vector<Held> held(const std::vector<fs::path>& roots) {
    std::vector<Held> all;
    for (const auto& root : roots)
        for (const auto& bucket : buckets(root)) {
            const auto folders = snapshotFolders(bucket.folder);
            for (size_t i = 0; i < folders.size(); ++i)
                if (const auto index = read(folders[i])) all.push_back({folders[i], index->snapshot.when, index->snapshot.bytes, i == 0});
            for (const auto& folder : snapshotFolders(bucket.folder / undo_folder))
                if (const auto index = read(folder)) all.push_back({folder, index->snapshot.when, index->snapshot.bytes, true});
        }
    return all;
}
}

uint64_t total(const std::vector<fs::path>& roots) {
    uint64_t sum = 0;
    for (const auto& item : held(roots)) sum += item.bytes;
    return sum;
}

Pruned limit(const std::vector<fs::path>& roots, uint64_t limit) {
    auto all = held(roots);
    Pruned result;
    for (const auto& item : all) result.total += item.bytes;
    if (!limit || result.total <= limit) return result;
    std::sort(all.begin(), all.end(), [](const Held& a, const Held& b) { return a.when < b.when; });
    std::error_code ec;
    for (const auto& item : all) {
        if (result.total <= limit) break;
        if (item.newest) continue;
        fs::remove_all(item.folder, ec);
        if (ec) { ec.clear(); continue; }
        ++result.removed; result.freed += item.bytes; result.total -= item.bytes;
    }
    return result;
}

fs::path bucketFor(const fs::path& root, const std::string& key) { return root / text_encoding::wideLenient(key_codec::encode(key)); }

std::pair<uint32_t, uint64_t> measure(const std::vector<fs::path>& items) {
    Walk facts;
    walk(items, facts);
    return {facts.files, facts.bytes};
}
} // namespace save_snapshots
