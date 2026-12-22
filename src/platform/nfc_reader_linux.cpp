#include "nfc_reader.hpp"
#include "text_encoding.hpp"

#include <dlfcn.h>

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace nfc {

namespace {
// Minimal ABI declarations for libpcsclite.so.1 (loaded dynamically so Linux builds need no
// pcsclite-dev header or runtime dependency) and macOS' own PCSC framework, whose types are 32-bit
// and whose reader state is packed (PCSC/pcsclite.h).
#ifdef __APPLE__
constexpr const char* pcsc_library = "/System/Library/Frameworks/PCSC.framework/PCSC";
using SCardContext = int32_t;
using SCardHandle = int32_t;
using SCardDword = uint32_t;
using SCardLong = int32_t;
#else
constexpr const char* pcsc_library = "libpcsclite.so.1";
using SCardContext = unsigned long;
using SCardHandle = unsigned long;
using SCardDword = unsigned long;
using SCardLong = long;
#endif

constexpr SCardDword scard_scope_user = 0;
constexpr SCardDword scard_share_shared = 2;
constexpr SCardDword scard_protocol_t0 = 1;
constexpr SCardDword scard_protocol_t1 = 2;
constexpr SCardDword scard_leave_card = 0;
constexpr SCardDword scard_state_unaware = 0x0000;
constexpr SCardDword scard_state_changed = 0x0002;
constexpr SCardDword scard_state_unknown = 0x0004;
constexpr SCardDword scard_state_unavailable = 0x0008;
constexpr SCardDword scard_state_empty = 0x0010;
constexpr SCardDword scard_state_present = 0x0020;

constexpr SCardLong scard_s_success = 0;
constexpr SCardLong scard_e_cancelled = static_cast<SCardLong>(0x80100002L);
constexpr SCardLong scard_e_invalid_handle = static_cast<SCardLong>(0x80100003L);
constexpr SCardLong scard_e_timeout = static_cast<SCardLong>(0x8010000AL);
constexpr SCardLong scard_e_no_service = static_cast<SCardLong>(0x8010001DL);
constexpr SCardLong scard_e_service_stopped = static_cast<SCardLong>(0x8010001EL);

struct SCardIoRequest {
    SCardDword protocol;
    SCardDword pci_length;
};
#ifdef __APPLE__
#pragma pack(push, 1)
#endif
struct SCardReaderState {
    const char* reader;
    void* user_data;
    SCardDword current_state;
    SCardDword event_state;
    SCardDword atr_length;
#ifdef __APPLE__
    unsigned char atr[33];
};
#pragma pack(pop)
static_assert(sizeof(SCardReaderState) == 61);
#else
    unsigned char atr[36];
};
#endif

struct PcscLiteApi {
    void* so = nullptr;
    SCardLong (*establish)(SCardDword, const void*, const void*, SCardContext*) = nullptr;
    SCardLong (*release)(SCardContext) = nullptr;
    SCardLong (*list_readers)(SCardContext, const char*, char*, SCardDword*) = nullptr;
    SCardLong (*status_change)(SCardContext, SCardDword, SCardReaderState*, SCardDword) = nullptr;
    SCardLong (*connect)(SCardContext, const char*, SCardDword, SCardDword, SCardHandle*, SCardDword*) = nullptr;
    SCardLong (*disconnect)(SCardHandle, SCardDword) = nullptr;
    SCardLong (*transmit)(SCardHandle, const SCardIoRequest*, const uint8_t*, SCardDword, SCardIoRequest*, uint8_t*, SCardDword*) = nullptr;
    SCardLong (*cancel)(SCardContext) = nullptr;

    bool load() {
        so = dlopen(pcsc_library, RTLD_LAZY);
        if (!so) return false;
        const auto get = [&](auto& fn, const char* name) {
            fn = reinterpret_cast<std::decay_t<decltype(fn)>>(dlsym(so, name));
            return fn != nullptr;
        };
        if (!get(establish, "SCardEstablishContext") || !get(release, "SCardReleaseContext") ||
            !get(list_readers, "SCardListReaders") || !get(status_change, "SCardGetStatusChange") ||
            !get(connect, "SCardConnect") || !get(disconnect, "SCardDisconnect") ||
            !get(transmit, "SCardTransmit") || !get(cancel, "SCardCancel")) {
            unload();
            return false;
        }
        return true;
    }
    void unload() {
        if (so) { dlclose(so); so = nullptr; }
    }
    ~PcscLiteApi() { unload(); }
};

std::vector<std::string> listReaders(const PcscLiteApi& api, SCardContext ctx) {
    SCardDword length = 0;
    if (api.list_readers(ctx, nullptr, nullptr, &length) != scard_s_success || length <= 1) return {};
    std::vector<char> buffer(length, '\0');
    if (api.list_readers(ctx, nullptr, buffer.data(), &length) != scard_s_success) return {};
    std::vector<std::string> names;
    for (const char* p = buffer.data(); p < buffer.data() + buffer.size() && *p;) {
        names.emplace_back(p);
        p += names.back().size() + 1;
        if (names.size() >= 8) break;
    }
    return names;
}

std::string readCardUid(const PcscLiteApi& api, SCardContext ctx, const std::string& reader) {
    SCardHandle card = 0;
    SCardDword protocol = 0;
    if (api.connect(ctx, reader.c_str(), scard_share_shared, scard_protocol_t0 | scard_protocol_t1, &card, &protocol) != scard_s_success)
        return {};
    static constexpr uint8_t get_uid_apdu[5]{0xFF, 0xCA, 0x00, 0x00, 0x00};
    SCardIoRequest pci{protocol, sizeof(SCardIoRequest)};
    uint8_t response[64]{};
    SCardDword response_len = sizeof(response);
    const SCardLong tx = api.transmit(card, &pci, get_uid_apdu, sizeof(get_uid_apdu), nullptr, response, &response_len);
    api.disconnect(card, scard_leave_card);
    if (tx != scard_s_success) return {};
    return parseGetUidResponse({response, response_len});
}
} // namespace

struct Reader::Impl {
    PcscLiteApi api;
    Callback on_event;
    std::atomic_bool stop_flag{false};
    std::atomic_bool active{false};
    std::mutex mutex;
    std::condition_variable wake;
    SCardContext ctx = 0;
    std::thread worker;

    void sleepMs(int ms) {
        std::unique_lock lock(mutex);
        wake.wait_for(lock, std::chrono::milliseconds(ms), [&] { return stop_flag.load(); });
    }

    void run() {
        std::vector<std::string> readers;
        std::vector<SCardReaderState> states;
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
            SCardContext handle = 0;
            if (api.establish(scard_scope_user, nullptr, nullptr, &handle) != scard_s_success) return false;
            std::lock_guard lock(mutex);
            ctx = handle;
            return true;
        };

        auto releaseContext = [&]() {
            SCardContext handle = 0;
            {
                std::lock_guard lock(mutex);
                handle = ctx;
                ctx = 0;
            }
            if (handle) api.release(handle);
        };

        int refresh_counter = 0;
        while (!stop_flag.load()) {
            SCardContext current = 0;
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
                    for (size_t i = 0; i < present_uid.size(); ++i) {
                        if (!present_uid[i].empty() && std::find(fresh.begin(), fresh.end(), readers[i]) == fresh.end()) {
                            if (on_event && !stop_flag.load())
                                on_event(Event{Event::Kind::card_removed, present_uid[i], text_encoding::wideLenient(readers[i])});
                        }
                    }
                    readers = std::move(fresh);
                    states.assign(readers.size(), SCardReaderState{});
                    present_uid.assign(readers.size(), {});
                    for (size_t i = 0; i < readers.size(); ++i) {
                        states[i].reader = readers[i].c_str();
                        states[i].current_state = scard_state_unaware;
                    }
                    reportReader(readers.empty() ? std::wstring{} : text_encoding::wideLenient(readers.front()));
                } else if (!reported_once) {
                    reportReader(readers.empty() ? std::wstring{} : text_encoding::wideLenient(readers.front()));
                }
            }

            if (readers.empty()) {
                sleepMs(1000);
                continue;
            }

            const SCardLong status = api.status_change(current, 400, states.data(), static_cast<SCardDword>(states.size()));
            if (stop_flag.load()) break;
            if (status == scard_e_timeout) continue;
            if (status == scard_e_cancelled) break;
            if (status == scard_e_no_service || status == scard_e_service_stopped || status == scard_e_invalid_handle) {
                readers.clear();
                states.clear();
                present_uid.clear();
                releaseContext();
                reportReader({});
                sleepMs(1500);
                continue;
            }
            if (status != scard_s_success) {
                readers.clear();
                states.clear();
                present_uid.clear();
                sleepMs(500);
                continue;
            }

            for (size_t i = 0; i < states.size(); ++i) {
                const SCardDword ev = states[i].event_state;
                const bool was_present = (states[i].current_state & scard_state_present) != 0;
                const bool is_present = (ev & scard_state_present) != 0;
                const bool is_empty = (ev & (scard_state_empty | scard_state_unavailable | scard_state_unknown)) != 0;
                states[i].current_state = ev & ~scard_state_changed;

                if (is_present && (!was_present || present_uid[i].empty())) {
                    const auto uid = readCardUid(api, current, readers[i]);
                    if (!uid.empty() && uid != present_uid[i]) {
                        present_uid[i] = uid;
                        if (on_event && !stop_flag.load())
                            on_event(Event{Event::Kind::card_present, uid, text_encoding::wideLenient(readers[i])});
                    }
                } else if (is_empty && !present_uid[i].empty()) {
                    const auto uid = std::move(present_uid[i]);
                    present_uid[i].clear();
                    if (on_event && !stop_flag.load())
                        on_event(Event{Event::Kind::card_removed, uid, text_encoding::wideLenient(readers[i])});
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
