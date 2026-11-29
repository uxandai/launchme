#include "nfc_reader.hpp"

#include <windows.h>
#include <winscard.h>

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace nfc {

namespace {
struct WinSCardApi {
    HMODULE dll = nullptr;
    decltype(&SCardEstablishContext) establish = nullptr;
    decltype(&SCardReleaseContext) release = nullptr;
    decltype(&SCardListReadersW) list_readers = nullptr;
    decltype(&SCardGetStatusChangeW) status_change = nullptr;
    decltype(&SCardConnectW) connect = nullptr;
    decltype(&SCardDisconnect) disconnect = nullptr;
    decltype(&SCardTransmit) transmit = nullptr;
    decltype(&SCardCancel) cancel = nullptr;

    bool load() {
        dll = LoadLibraryW(L"winscard.dll");
        if (!dll) return false;
        const auto get = [&](auto& fn, const char* name) {
            fn = reinterpret_cast<std::decay_t<decltype(fn)>>(GetProcAddress(dll, name));
            return fn != nullptr;
        };
        if (!get(establish, "SCardEstablishContext") || !get(release, "SCardReleaseContext") ||
            !get(list_readers, "SCardListReadersW") || !get(status_change, "SCardGetStatusChangeW") ||
            !get(connect, "SCardConnectW") || !get(disconnect, "SCardDisconnect") ||
            !get(transmit, "SCardTransmit") || !get(cancel, "SCardCancel")) {
            unload();
            return false;
        }
        return true;
    }
    void unload() {
        if (dll) { FreeLibrary(dll); dll = nullptr; }
    }
    ~WinSCardApi() { unload(); }
};

std::vector<std::wstring> listReaders(const WinSCardApi& api, SCARDCONTEXT ctx) {
    DWORD length = 0;
    const LONG first = api.list_readers(ctx, nullptr, nullptr, &length);
    if (first != SCARD_S_SUCCESS || length <= 1) return {};
    std::vector<wchar_t> buffer(length, L'\0');
    if (api.list_readers(ctx, nullptr, buffer.data(), &length) != SCARD_S_SUCCESS) return {};
    std::vector<std::wstring> names;
    for (const wchar_t* p = buffer.data(); p < buffer.data() + buffer.size() && *p;) {
        names.emplace_back(p);
        p += names.back().size() + 1;
        if (names.size() >= 8) break;
    }
    return names;
}

std::string readCardUid(const WinSCardApi& api, SCARDCONTEXT ctx, const std::wstring& reader) {
    SCARDHANDLE card = 0;
    DWORD protocol = 0;
    if (api.connect(ctx, reader.c_str(), SCARD_SHARE_SHARED, SCARD_PROTOCOL_T0 | SCARD_PROTOCOL_T1, &card, &protocol) != SCARD_S_SUCCESS)
        return {};
    static constexpr BYTE get_uid_apdu[5]{0xFF, 0xCA, 0x00, 0x00, 0x00};
    SCARD_IO_REQUEST pci{protocol, sizeof(SCARD_IO_REQUEST)};
    BYTE response[64]{};
    DWORD response_len = sizeof(response);
    const LONG tx = api.transmit(card, &pci, get_uid_apdu, sizeof(get_uid_apdu), nullptr, response, &response_len);
    api.disconnect(card, SCARD_LEAVE_CARD);
    if (tx != SCARD_S_SUCCESS) return {};
    return parseGetUidResponse({response, response_len});
}
} // namespace

struct Reader::Impl {
    WinSCardApi api;
    Callback on_event;
    std::atomic_bool stop_flag{false};
    std::atomic_bool active{false};
    std::mutex mutex;
    std::condition_variable wake;
    SCARDCONTEXT ctx = 0;
    std::thread worker;

    void sleepMs(int ms) {
        std::unique_lock lock(mutex);
        wake.wait_for(lock, std::chrono::milliseconds(ms), [&] { return stop_flag.load(); });
    }

    void run() {
        std::vector<std::wstring> readers;
        std::vector<SCARD_READERSTATEW> states;
        std::vector<std::string> present_uid;
        std::wstring reported_reader;
        bool reported_once = false;

        const auto reportReader = [&](const std::wstring& name) {
            if (reported_once && name == reported_reader) return;
            reported_once = true;
            reported_reader = name;
            if (on_event && !stop_flag.load()) on_event(Event{Event::Kind::reader_changed, {}, name});
        };

        auto establishContext = [&]() -> bool {
            SCARDCONTEXT handle = 0;
            if (api.establish(SCARD_SCOPE_USER, nullptr, nullptr, &handle) != SCARD_S_SUCCESS) return false;
            std::lock_guard lock(mutex);
            ctx = handle;
            return true;
        };

        auto releaseContext = [&]() {
            SCARDCONTEXT handle = 0;
            {
                std::lock_guard lock(mutex);
                handle = ctx;
                ctx = 0;
            }
            if (handle) api.release(handle);
        };

        int refresh_counter = 0;
        while (!stop_flag.load()) {
            SCARDCONTEXT current = 0;
            {
                std::lock_guard lock(mutex);
                current = ctx;
            }
            if (!current) {
                if (!establishContext()) {
                    reportReader({});
                    sleepMs(1500);
                    continue;
                }
                std::lock_guard lock(mutex);
                current = ctx;
            }

            if (readers.empty() || ++refresh_counter >= 5) {
                refresh_counter = 0;
                auto fresh = listReaders(api, current);
                if (fresh != readers) {
                    // Emit removal for cards on readers that disappeared.
                    for (size_t i = 0; i < present_uid.size(); ++i) {
                        if (!present_uid[i].empty() && std::find(fresh.begin(), fresh.end(), readers[i]) == fresh.end()) {
                            if (on_event && !stop_flag.load()) on_event(Event{Event::Kind::card_removed, present_uid[i], readers[i]});
                        }
                    }
                    readers = std::move(fresh);
                    states.assign(readers.size(), SCARD_READERSTATEW{});
                    present_uid.assign(readers.size(), {});
                    for (size_t i = 0; i < readers.size(); ++i) {
                        states[i].szReader = readers[i].c_str();
                        states[i].dwCurrentState = SCARD_STATE_UNAWARE;
                    }
                    reportReader(readers.empty() ? std::wstring{} : readers.front());
                } else if (!reported_once) {
                    reportReader(readers.empty() ? std::wstring{} : readers.front());
                }
            }

            if (readers.empty()) {
                sleepMs(1000);
                continue;
            }

            const LONG status = api.status_change(current, 400, states.data(), static_cast<DWORD>(states.size()));
            if (stop_flag.load()) break;
            if (status == SCARD_E_TIMEOUT) continue;
            if (status == SCARD_E_CANCELLED) break;
            if (status == SCARD_E_NO_SERVICE || status == SCARD_E_SERVICE_STOPPED || status == SCARD_E_INVALID_HANDLE) {
                readers.clear();
                states.clear();
                present_uid.clear();
                releaseContext();
                reportReader({});
                sleepMs(1500);
                continue;
            }
            if (status != SCARD_S_SUCCESS) {
                readers.clear();
                states.clear();
                present_uid.clear();
                sleepMs(500);
                continue;
            }

            for (size_t i = 0; i < states.size(); ++i) {
                const DWORD ev = states[i].dwEventState;
                const bool was_present = (states[i].dwCurrentState & SCARD_STATE_PRESENT) != 0;
                const bool is_present = (ev & SCARD_STATE_PRESENT) != 0;
                const bool is_empty = (ev & (SCARD_STATE_EMPTY | SCARD_STATE_UNAVAILABLE | SCARD_STATE_UNKNOWN)) != 0;
                states[i].dwCurrentState = ev & ~static_cast<DWORD>(SCARD_STATE_CHANGED);

                if (is_present && (!was_present || present_uid[i].empty())) {
                    const auto uid = readCardUid(api, current, readers[i]);
                    if (!uid.empty() && uid != present_uid[i]) {
                        present_uid[i] = uid;
                        if (on_event && !stop_flag.load()) on_event(Event{Event::Kind::card_present, uid, readers[i]});
                    }
                } else if (is_empty && !present_uid[i].empty()) {
                    const auto uid = std::move(present_uid[i]);
                    present_uid[i].clear();
                    if (on_event && !stop_flag.load()) on_event(Event{Event::Kind::card_removed, uid, readers[i]});
                }
            }
        }
        releaseContext();
        active.store(false);
    }
};

Reader::Reader() = default;
Reader::~Reader() { stop(); }

bool Reader::start(Callback on_event) {
    stop();
    auto impl = std::make_unique<Impl>();
    if (!impl->api.load()) return false;
    impl->on_event = std::move(on_event);
    impl->active.store(true);
    impl->worker = std::thread([p = impl.get()] { p->run(); });
    impl_ = std::move(impl);
    return true;
}

void Reader::stop() {
    if (!impl_) return;
    impl_->stop_flag.store(true);
    {
        std::lock_guard lock(impl_->mutex);
        if (impl_->ctx && impl_->api.cancel) impl_->api.cancel(impl_->ctx);
    }
    impl_->wake.notify_all();
    if (impl_->worker.joinable()) impl_->worker.join();
    impl_.reset();
}

bool Reader::running() const { return impl_ && impl_->active.load(); }

} // namespace nfc
