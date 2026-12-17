// Streaming audio decoder on Windows: Media Foundation IMFSourceReader for local files
// and a WinHTTP-backed Range IMFByteStream for HTTP(S) audio URLs (audio_stream.hpp).
// Using WinHTTP directly preserves yt-dlp's exact User-Agent / HTTP headers, supplies the
// MIME type & virtual filename to Media Foundation, caches 256 KB blocks for instant MP4
// moov probing & seeking, and retries transient CDN disconnects automatically.
#include "audio_stream.hpp"

#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <winhttp.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <mutex>
#include <thread>
#include <unordered_map>

using Microsoft::WRL::ComPtr;

namespace audio_stream {
namespace {

bool isHttpUrl(const std::wstring& source) {
    if (source.size() < 8) return false;
    std::wstring prefix = source.substr(0, 8);
    for (auto& ch : prefix) ch = static_cast<wchar_t>(std::towlower(ch));
    return prefix.starts_with(L"http://") || prefix.starts_with(L"https://");
}

std::wstring lowerCopy(std::wstring s) {
    for (auto& ch : s) ch = static_cast<wchar_t>(std::towlower(ch));
    return s;
}

std::wstring trimSpaces(std::wstring s) {
    while (!s.empty() && std::iswspace(s.front())) s.erase(s.begin());
    while (!s.empty() && std::iswspace(s.back())) s.pop_back();
    return s;
}

void splitHeaders(const std::wstring& raw, std::wstring& user_agent, std::wstring& extra_headers) {
    user_agent = L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/134.0.0.0 Safari/537.36";
    extra_headers.clear();
    size_t start = 0;
    while (start < raw.size()) {
        size_t end = raw.find(L'\n', start);
        if (end == std::wstring::npos) end = raw.size();
        std::wstring line = raw.substr(start, end - start);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        start = end + 1;
        const size_t colon = line.find(L':');
        if (colon == std::wstring::npos) continue;
        const std::wstring key = lowerCopy(trimSpaces(line.substr(0, colon)));
        const std::wstring val = trimSpaces(line.substr(colon + 1));
        if (key.empty() || val.empty()) continue;
        if (key == L"user-agent") {
            user_agent = val;
        } else if (key == L"range" || key == L"host" || key == L"connection" ||
                   key == L"content-length" || key == L"accept-encoding") {
            continue;
        } else {
            extra_headers += line.substr(0, colon) + L": " + val + L"\r\n";
        }
    }
}

std::wstring virtualNameForContentType(const std::wstring& content_type) {
    const auto ct = lowerCopy(content_type);
    if (ct.find(L"mp4") != std::wstring::npos || ct.find(L"m4a") != std::wstring::npos || ct.find(L"aac") != std::wstring::npos)
        return L"stream.m4a";
    if (ct.find(L"mpeg") != std::wstring::npos || ct.find(L"mp3") != std::wstring::npos)
        return L"stream.mp3";
    if (ct.find(L"flac") != std::wstring::npos)
        return L"stream.flac";
    if (ct.find(L"ogg") != std::wstring::npos)
        return L"stream.ogg";
    if (ct.find(L"webm") != std::wstring::npos)
        return L"stream.webm";
    if (ct.find(L"wav") != std::wstring::npos)
        return L"stream.wav";
    return L"stream.m4a";
}

// Seekable, range-cached WinHTTP IMFByteStream + IMFAttributes for Media Foundation.
class WinHttpByteStream final : public IMFByteStream, public IMFAttributes {
public:
    static constexpr uint64_t block_size = 128 * 1024;
    static constexpr size_t max_cached_blocks = 32; // Up to 4 MB LRU cache (faster first probe + smooth lookahead).

    WinHttpByteStream() {
        MFCreateAttributes(attrs_.GetAddressOf(), 4);
    }

    ~WinHttpByteStream() {
        closeHandles();
    }

    bool init(const std::wstring& url, const std::wstring& raw_headers, const std::function<bool()>& cancelled) {
        cancelled_ = cancelled;
        URL_COMPONENTS comps{};
        comps.dwStructSize = sizeof(comps);
        comps.dwHostNameLength = static_cast<DWORD>(-1);
        comps.dwUrlPathLength = static_cast<DWORD>(-1);
        comps.dwExtraInfoLength = static_cast<DWORD>(-1);
        if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &comps)) return false;
        if (!comps.lpszHostName || !comps.dwHostNameLength) return false;

        https_ = (comps.nScheme == INTERNET_SCHEME_HTTPS);
        port_ = comps.nPort ? comps.nPort : static_cast<INTERNET_PORT>(https_ ? 443 : 80);
        host_.assign(comps.lpszHostName, comps.dwHostNameLength);
        path_.clear();
        if (comps.lpszUrlPath && comps.dwUrlPathLength)
            path_.append(comps.lpszUrlPath, comps.dwUrlPathLength);
        else
            path_ = L"/";
        if (comps.lpszExtraInfo && comps.dwExtraInfoLength)
            path_.append(comps.lpszExtraInfo, comps.dwExtraInfoLength);

        splitHeaders(raw_headers, user_agent_, extra_headers_);

        session_ = WinHttpOpen(user_agent_.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!session_) return false;
        WinHttpSetTimeouts(session_, 8000, 8000, 10000, 15000);
        connect_ = WinHttpConnect(session_, host_.c_str(), port_, 0);
        if (!connect_) { closeHandles(); return false; }

        // Probe first 256 KB block: validates headers, discovers total length & MIME type, and primes block 0.
        std::vector<uint8_t> first_block;
        uint64_t total_len = 0;
        std::wstring content_type;
        if (!fetchRange(0, block_size - 1, first_block, &total_len, &content_type) || first_block.empty()) {
            closeHandles();
            return false;
        }
        length_ = total_len > 0 ? total_len : static_cast<uint64_t>(first_block.size());
        if (content_type.empty()) content_type = L"audio/mp4";
        if (attrs_) {
            attrs_->SetString(MF_BYTESTREAM_CONTENT_TYPE, content_type.c_str());
            const auto origin = virtualNameForContentType(content_type);
            attrs_->SetString(MF_BYTESTREAM_ORIGIN_NAME, origin.c_str());
        }
        storeBlockLocked(0, std::move(first_block));
        return true;
    }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IMFByteStream) {
            *ppv = static_cast<IMFByteStream*>(this);
            AddRef();
            return S_OK;
        }
        if (riid == IID_IMFAttributes) {
            *ppv = static_cast<IMFAttributes*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(ref_.fetch_add(1) + 1); }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG n = static_cast<ULONG>(ref_.fetch_sub(1) - 1);
        if (n == 0) delete this;
        return n;
    }

    // IMFByteStream
    HRESULT STDMETHODCALLTYPE GetCapabilities(DWORD* pdwCapabilities) override {
        if (!pdwCapabilities) return E_POINTER;
        *pdwCapabilities = MFBYTESTREAM_IS_READABLE | MFBYTESTREAM_IS_SEEKABLE | MFBYTESTREAM_IS_REMOTE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetLength(QWORD* pqwLength) override {
        if (!pqwLength) return E_POINTER;
        *pqwLength = length_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetLength(QWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetCurrentPosition(QWORD* pqwPosition) override {
        if (!pqwPosition) return E_POINTER;
        std::lock_guard lock(mutex_);
        *pqwPosition = pos_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetCurrentPosition(QWORD qwPosition) override {
        std::lock_guard lock(mutex_);
        pos_ = length_ > 0 ? std::min<uint64_t>(qwPosition, length_) : qwPosition;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE IsEndOfStream(BOOL* pfEndOfStream) override {
        if (!pfEndOfStream) return E_POINTER;
        std::lock_guard lock(mutex_);
        *pfEndOfStream = (length_ > 0 && pos_ >= length_) ? TRUE : FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Read(BYTE* pb, ULONG cb, ULONG* pcbRead) override {
        if (!pb || !pcbRead) return E_POINTER;
        *pcbRead = 0;
        if (cb == 0) return S_OK;
        if (closed_.load() || isCancelled()) return E_ABORT;

        std::lock_guard lock(mutex_);
        if (length_ > 0 && pos_ >= length_) return S_OK;

        ULONG total_copied = 0;
        while (total_copied < cb && (length_ == 0 || pos_ < length_)) {
            if (closed_.load() || isCancelled()) return E_ABORT;
            const uint64_t block_idx = pos_ / block_size;
            const size_t block_off = static_cast<size_t>(pos_ % block_size);
            const std::vector<uint8_t>* block = findBlockLocked(block_idx);
            if (!block) {
                const uint64_t start = block_idx * block_size;
                uint64_t end = start + block_size - 1;
                if (length_ > 0 && end >= length_) end = length_ - 1;
                std::vector<uint8_t> fetched;
                if (!fetchRange(start, end, fetched, nullptr, nullptr)) {
                    return total_copied > 0 ? S_OK : E_FAIL;
                }
                if (fetched.empty()) break;
                block = storeBlockLocked(block_idx, std::move(fetched));
            }
            if (block_off >= block->size()) break;
            const size_t avail = block->size() - block_off;
            const ULONG take = static_cast<ULONG>(std::min<size_t>(avail, cb - total_copied));
            std::memcpy(pb + total_copied, block->data() + block_off, take);
            total_copied += take;
            pos_ += take;
            if (block->size() < block_size && block_off + take >= block->size()) break;
        }
        *pcbRead = total_copied;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE BeginRead(BYTE* pb, ULONG cb, IMFAsyncCallback* pCallback, IUnknown* punkState) override {
        if (!pb || !pCallback) return E_POINTER;
        ULONG read = 0;
        const HRESULT hr = Read(pb, cb, &read);
        ComPtr<IMFAsyncResult> result;
        const HRESULT rhr = MFCreateAsyncResult(nullptr, pCallback, punkState, result.GetAddressOf());
        if (FAILED(rhr)) return rhr;
        {
            std::lock_guard lock(async_mutex_);
            pending_reads_[result.Get()] = read;
        }
        result->SetStatus(hr);
        return MFInvokeCallback(result.Get());
    }
    HRESULT STDMETHODCALLTYPE EndRead(IMFAsyncResult* pResult, ULONG* pcbRead) override {
        if (!pResult || !pcbRead) return E_POINTER;
        ULONG read = 0;
        {
            std::lock_guard lock(async_mutex_);
            if (const auto it = pending_reads_.find(pResult); it != pending_reads_.end()) {
                read = it->second;
                pending_reads_.erase(it);
            }
        }
        *pcbRead = read;
        return pResult->GetStatus();
    }
    HRESULT STDMETHODCALLTYPE Write(const BYTE*, ULONG, ULONG*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE BeginWrite(const BYTE*, ULONG, IMFAsyncCallback*, IUnknown*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EndWrite(IMFAsyncResult*, ULONG*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Seek(MFBYTESTREAM_SEEK_ORIGIN SeekOrigin, LONGLONG llSeekOffset, DWORD, QWORD* pqwCurrentPosition) override {
        std::lock_guard lock(mutex_);
        int64_t next = 0;
        if (SeekOrigin == msoBegin) next = llSeekOffset;
        else if (SeekOrigin == msoCurrent) next = static_cast<int64_t>(pos_) + llSeekOffset;
        else return E_INVALIDARG;
        if (next < 0) next = 0;
        if (length_ > 0 && static_cast<uint64_t>(next) > length_) next = static_cast<int64_t>(length_);
        pos_ = static_cast<uint64_t>(next);
        if (pqwCurrentPosition) *pqwCurrentPosition = pos_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Flush() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Close() override {
        closed_.store(true);
        closeHandles();
        return S_OK;
    }

    // IMFAttributes delegation
    HRESULT STDMETHODCALLTYPE GetItem(REFGUID k, PROPVARIANT* v) override { return attrs_ ? attrs_->GetItem(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetItemType(REFGUID k, MF_ATTRIBUTE_TYPE* t) override { return attrs_ ? attrs_->GetItemType(k, t) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE CompareItem(REFGUID k, REFPROPVARIANT v, BOOL* r) override { return attrs_ ? attrs_->CompareItem(k, v, r) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE Compare(IMFAttributes* o, MF_ATTRIBUTES_MATCH_TYPE t, BOOL* r) override { return attrs_ ? attrs_->Compare(o, t, r) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetUINT32(REFGUID k, UINT32* v) override { return attrs_ ? attrs_->GetUINT32(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetUINT64(REFGUID k, UINT64* v) override { return attrs_ ? attrs_->GetUINT64(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetDouble(REFGUID k, double* v) override { return attrs_ ? attrs_->GetDouble(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetGUID(REFGUID k, GUID* v) override { return attrs_ ? attrs_->GetGUID(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetStringLength(REFGUID k, UINT32* v) override { return attrs_ ? attrs_->GetStringLength(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetString(REFGUID k, LPWSTR s, UINT32 c, UINT32* l) override { return attrs_ ? attrs_->GetString(k, s, c, l) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetAllocatedString(REFGUID k, LPWSTR* s, UINT32* l) override { return attrs_ ? attrs_->GetAllocatedString(k, s, l) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetBlobSize(REFGUID k, UINT32* s) override { return attrs_ ? attrs_->GetBlobSize(k, s) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetBlob(REFGUID k, UINT8* b, UINT32 s, UINT32* l) override { return attrs_ ? attrs_->GetBlob(k, b, s, l) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetAllocatedBlob(REFGUID k, UINT8** b, UINT32* l) override { return attrs_ ? attrs_->GetAllocatedBlob(k, b, l) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetUnknown(REFGUID k, REFIID r, LPVOID* p) override { return attrs_ ? attrs_->GetUnknown(k, r, p) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetItem(REFGUID k, REFPROPVARIANT v) override { return attrs_ ? attrs_->SetItem(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE DeleteItem(REFGUID k) override { return attrs_ ? attrs_->DeleteItem(k) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE DeleteAllItems() override { return attrs_ ? attrs_->DeleteAllItems() : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetUINT32(REFGUID k, UINT32 v) override { return attrs_ ? attrs_->SetUINT32(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetUINT64(REFGUID k, UINT64 v) override { return attrs_ ? attrs_->SetUINT64(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetDouble(REFGUID k, double v) override { return attrs_ ? attrs_->SetDouble(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetGUID(REFGUID k, REFGUID v) override { return attrs_ ? attrs_->SetGUID(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetString(REFGUID k, LPCWSTR v) override { return attrs_ ? attrs_->SetString(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetBlob(REFGUID k, const UINT8* b, UINT32 s) override { return attrs_ ? attrs_->SetBlob(k, b, s) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetUnknown(REFGUID k, IUnknown* p) override { return attrs_ ? attrs_->SetUnknown(k, p) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE LockStore() override { return attrs_ ? attrs_->LockStore() : E_FAIL; }
    HRESULT STDMETHODCALLTYPE UnlockStore() override { return attrs_ ? attrs_->UnlockStore() : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetCount(UINT32* c) override { return attrs_ ? attrs_->GetCount(c) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetItemByIndex(UINT32 i, GUID* k, PROPVARIANT* v) override { return attrs_ ? attrs_->GetItemByIndex(i, k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE CopyAllItems(IMFAttributes* d) override { return attrs_ ? attrs_->CopyAllItems(d) : E_FAIL; }

private:
    struct CachedBlock {
        uint64_t index = 0;
        uint64_t used = 0;
        std::vector<uint8_t> data;
    };

    bool isCancelled() const { return closed_.load() || (cancelled_ && cancelled_()); }

    void closeHandles() {
        std::lock_guard lock(handle_mutex_);
        if (connect_) { WinHttpCloseHandle(connect_); connect_ = nullptr; }
        if (session_) { WinHttpCloseHandle(session_); session_ = nullptr; }
    }

    const std::vector<uint8_t>* findBlockLocked(uint64_t idx) {
        for (auto& b : cache_) {
            if (b.index == idx) {
                b.used = ++cache_clock_;
                return &b.data;
            }
        }
        return nullptr;
    }

    const std::vector<uint8_t>* storeBlockLocked(uint64_t idx, std::vector<uint8_t> data) {
        for (auto& b : cache_) {
            if (b.index == idx) {
                b.data = std::move(data);
                b.used = ++cache_clock_;
                return &b.data;
            }
        }
        if (cache_.size() >= max_cached_blocks) {
            auto victim = std::min_element(cache_.begin(), cache_.end(), [](const CachedBlock& a, const CachedBlock& b) {
                return a.used < b.used;
            });
            victim->index = idx;
            victim->used = ++cache_clock_;
            victim->data = std::move(data);
            return &victim->data;
        }
        cache_.push_back({idx, ++cache_clock_, std::move(data)});
        return &cache_.back().data;
    }

    bool fetchRange(uint64_t start, uint64_t end, std::vector<uint8_t>& out,
                    uint64_t* out_total_len, std::wstring* out_content_type) {
        for (int attempt = 0; attempt < 3; ++attempt) {
            if (isCancelled()) return false;
            HINTERNET conn = nullptr;
            {
                std::lock_guard lock(handle_mutex_);
                conn = connect_;
            }
            if (!conn) return false;

            const DWORD flags = https_ ? WINHTTP_FLAG_SECURE : 0;
            HINTERNET req = WinHttpOpenRequest(conn, L"GET", path_.c_str(), nullptr,
                                               WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
            if (!req) {
                if (attempt < 2) std::this_thread::sleep_for(std::chrono::milliseconds(150 * (attempt + 1)));
                continue;
            }
            struct ReqClose { HINTERNET h; ~ReqClose() { if (h) WinHttpCloseHandle(h); } } rc{req};

            std::wstring hdrs = extra_headers_;
            hdrs += L"Range: bytes=" + std::to_wstring(start) + L"-" + std::to_wstring(end) + L"\r\n";

            if (!WinHttpSendRequest(req, hdrs.c_str(), static_cast<DWORD>(hdrs.size()),
                                    WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
                !WinHttpReceiveResponse(req, nullptr)) {
                if (attempt < 2 && !isCancelled()) std::this_thread::sleep_for(std::chrono::milliseconds(150 * (attempt + 1)));
                continue;
            }

            DWORD status = 0, status_sz = sizeof(status);
            WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz, WINHTTP_NO_HEADER_INDEX);
            if (status != 200 && status != 206) {
                if (status >= 500 && attempt < 2 && !isCancelled()) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(200 * (attempt + 1)));
                    continue;
                }
                return false;
            }

            if (out_total_len) {
                wchar_t cr[128]{};
                DWORD cr_sz = sizeof(cr);
                if (status == 206 && WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_RANGE,
                                                         WINHTTP_HEADER_NAME_BY_INDEX, cr, &cr_sz, WINHTTP_NO_HEADER_INDEX)) {
                    const std::wstring s(cr);
                    const auto slash = s.rfind(L'/');
                    if (slash != std::wstring::npos && slash + 1 < s.size()) {
                        try { *out_total_len = std::stoull(s.substr(slash + 1)); } catch (...) {}
                    }
                }
                if (*out_total_len == 0) {
                    wchar_t cl[64]{};
                    DWORD cl_sz = sizeof(cl);
                    if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH,
                                            WINHTTP_HEADER_NAME_BY_INDEX, cl, &cl_sz, WINHTTP_NO_HEADER_INDEX)) {
                        try { *out_total_len = std::stoull(cl); } catch (...) {}
                    }
                }
            }
            if (out_content_type) {
                wchar_t ct[128]{};
                DWORD ct_sz = sizeof(ct);
                if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_TYPE,
                                        WINHTTP_HEADER_NAME_BY_INDEX, ct, &ct_sz, WINHTTP_NO_HEADER_INDEX)) {
                    std::wstring s(ct);
                    if (const auto semi = s.find(L';'); semi != std::wstring::npos) s.resize(semi);
                    *out_content_type = trimSpaces(s);
                }
            }

            out.clear();
            const size_t expected = static_cast<size_t>(end >= start ? (end - start + 1) : block_size);
            out.reserve(std::min<size_t>(expected, block_size));
            bool ok = true;
            for (;;) {
                if (isCancelled()) return false;
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(req, &avail)) { ok = false; break; }
                if (avail == 0) break;
                const size_t prev = out.size();
                // If server ignored Range (200 OK) on a huge file, only cap at block_size for probe.
                const DWORD to_read = (status == 200 && prev >= block_size) ? 0u : std::min<DWORD>(avail, 65536u);
                if (to_read == 0) break;
                out.resize(prev + to_read);
                DWORD got = 0;
                if (!WinHttpReadData(req, out.data() + prev, to_read, &got)) { ok = false; break; }
                out.resize(prev + got);
                if (got == 0) break;
            }
            if (ok && !out.empty()) return true;
            if (attempt < 2 && !isCancelled()) std::this_thread::sleep_for(std::chrono::milliseconds(150 * (attempt + 1)));
        }
        return false;
    }

    std::atomic<long> ref_{1};
    std::atomic<bool> closed_{false};
    ComPtr<IMFAttributes> attrs_;
    std::function<bool()> cancelled_;
    std::wstring host_, path_, user_agent_, extra_headers_;
    INTERNET_PORT port_ = 443;
    bool https_ = true;

    std::mutex handle_mutex_;
    HINTERNET session_ = nullptr;
    HINTERNET connect_ = nullptr;

    std::mutex mutex_;
    uint64_t length_ = 0;
    uint64_t pos_ = 0;
    uint64_t cache_clock_ = 0;
    std::vector<CachedBlock> cache_;

    std::mutex async_mutex_;
    std::unordered_map<IMFAsyncResult*, ULONG> pending_reads_;
};

} // namespace

struct Decoder::Impl {
    bool com_init = false;
    bool mf_init = false;
    ComPtr<IMFSourceReader> reader;
    ComPtr<WinHttpByteStream> http_stream;
    std::vector<uint8_t> format;
    uint32_t block_align = 0;
    uint32_t avg_bytes_per_sec = 0;
    double duration_sec = 0.0;
    double cursor_sec = 0.0;
    std::vector<uint8_t> leftover;
    bool eof = false;

    void resetState() {
        reader.Reset();
        if (http_stream) {
            http_stream->Close();
            http_stream.Reset();
        }
        format.clear();
        block_align = 0;
        avg_bytes_per_sec = 0;
        duration_sec = 0.0;
        cursor_sec = 0.0;
        leftover.clear();
        eof = false;
    }

    ~Impl() {
        resetState();
        if (mf_init) MFShutdown();
        if (com_init) CoUninitialize();
    }
};

Decoder::Decoder() : impl_(std::make_unique<Impl>()) {}
Decoder::~Decoder() = default;

bool Decoder::open(const std::wstring& source, const std::wstring& headers, const std::function<bool()>& cancelled) {
    close();
    if (source.empty() || (cancelled && cancelled())) return false;
    const bool remote = isHttpUrl(source);
    if (!remote) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(source, ec)) return false;
    }
    if (!impl_->com_init) {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        impl_->com_init = SUCCEEDED(hr);
        if (!impl_->com_init && hr != RPC_E_CHANGED_MODE) return false;
    }
    if (!impl_->mf_init) {
        if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) return false;
        impl_->mf_init = true;
    }
    if (cancelled && cancelled()) return false;

    ComPtr<IMFAttributes> attrs;
    MFCreateAttributes(attrs.GetAddressOf(), 2);
    if (attrs) {
        attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, FALSE);
        attrs->SetUINT32(MF_READWRITE_DISABLE_CONVERTERS, FALSE);
    }

    ComPtr<IMFSourceReader> reader;
    ComPtr<WinHttpByteStream> http_stream;
    if (remote) {
        http_stream.Attach(new WinHttpByteStream());
        if (http_stream->init(source, headers, cancelled)) {
            MFCreateSourceReaderFromByteStream(http_stream.Get(), attrs.Get(), reader.GetAddressOf());
        }
        if (!reader) {
            http_stream->Close();
            http_stream.Reset();
            // Fallback to native Media Foundation URL loader for non-Range / exotic endpoints.
            if (cancelled && cancelled()) return false;
            MFCreateSourceReaderFromURL(source.c_str(), attrs.Get(), reader.GetAddressOf());
        }
    } else {
        MFCreateSourceReaderFromURL(source.c_str(), attrs.Get(), reader.GetAddressOf());
    }
    if (!reader || (cancelled && cancelled())) {
        if (http_stream) http_stream->Close();
        return false;
    }

    reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    if (FAILED(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE))) {
        if (http_stream) http_stream->Close();
        return false;
    }

    ComPtr<IMFMediaType> wanted, current;
    if (FAILED(MFCreateMediaType(wanted.GetAddressOf())) ||
        FAILED(wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) ||
        FAILED(wanted->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM)) ||
        FAILED(wanted->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) ||
        FAILED(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, wanted.Get())) ||
        FAILED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), current.GetAddressOf()))) {
        if (http_stream) http_stream->Close();
        return false;
    }

    WAVEFORMATEX* wave = nullptr;
    UINT32 size = 0;
    if (FAILED(MFCreateWaveFormatExFromMFMediaType(current.Get(), &wave, &size)) || !wave) {
        if (http_stream) http_stream->Close();
        return false;
    }
    if (size >= sizeof(WAVEFORMATEX) && wave->wBitsPerSample == 16 && wave->nBlockAlign && wave->nAvgBytesPerSec) {
        impl_->format.resize(size);
        std::memcpy(impl_->format.data(), wave, size);
        impl_->block_align = wave->nBlockAlign;
        impl_->avg_bytes_per_sec = wave->nAvgBytesPerSec;
    }
    CoTaskMemFree(wave);
    if (impl_->format.empty()) {
        if (http_stream) http_stream->Close();
        return false;
    }

    PROPVARIANT var{};
    PropVariantInit(&var);
    if (SUCCEEDED(reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &var))) {
        if (var.vt == VT_UI8 && var.uhVal.QuadPart > 0)
            impl_->duration_sec = static_cast<double>(var.uhVal.QuadPart) / 10'000'000.0;
        else if (var.vt == VT_I8 && var.hVal.QuadPart > 0)
            impl_->duration_sec = static_cast<double>(var.hVal.QuadPart) / 10'000'000.0;
    }
    PropVariantClear(&var);

    impl_->http_stream = std::move(http_stream);
    impl_->reader = std::move(reader);
    impl_->cursor_sec = 0.0;
    impl_->eof = false;
    return true;
}

void Decoder::close() {
    if (impl_) impl_->resetState();
}

bool Decoder::isOpen() const {
    return impl_ && impl_->reader != nullptr;
}

const std::vector<uint8_t>& Decoder::format() const {
    static const std::vector<uint8_t> empty;
    return impl_ ? impl_->format : empty;
}

double Decoder::duration() const {
    return impl_ ? impl_->duration_sec : 0.0;
}

bool Decoder::seek(double seconds) {
    if (!isOpen()) return false;
    const double clamped = std::max(0.0, impl_->duration_sec > 0.0 ? std::min(seconds, impl_->duration_sec) : seconds);
    PROPVARIANT pos{};
    PropVariantInit(&pos);
    pos.vt = VT_I8;
    pos.hVal.QuadPart = static_cast<LONGLONG>(clamped * 10'000'000.0);
    const HRESULT hr = impl_->reader->SetCurrentPosition(GUID_NULL, pos);
    PropVariantClear(&pos);
    if (FAILED(hr)) return false;
    impl_->leftover.clear();
    impl_->cursor_sec = clamped;
    impl_->eof = false;
    return true;
}

ReadStatus Decoder::readChunk(Chunk& out, size_t target_bytes, const std::function<bool()>& cancelled) {
    out = {};
    if (!isOpen() || !impl_->block_align || !impl_->avg_bytes_per_sec) return ReadStatus::error;
    if (cancelled && cancelled()) return ReadStatus::cancelled;

    const size_t min_chunk = std::max<size_t>(impl_->block_align, target_bytes - (target_bytes % impl_->block_align));
    out.start_seconds = impl_->cursor_sec;

    if (!impl_->leftover.empty()) {
        const size_t take = std::min(impl_->leftover.size(), min_chunk);
        const size_t aligned = take - (take % impl_->block_align);
        if (aligned > 0) {
            out.pcm.insert(out.pcm.end(), impl_->leftover.begin(), impl_->leftover.begin() + static_cast<ptrdiff_t>(aligned));
            impl_->leftover.erase(impl_->leftover.begin(), impl_->leftover.begin() + static_cast<ptrdiff_t>(aligned));
        }
    }

    while (out.pcm.size() < min_chunk && !impl_->eof) {
        if (cancelled && cancelled()) return ReadStatus::cancelled;
        DWORD flags = 0;
        LONGLONG timestamp = 0;
        ComPtr<IMFSample> sample;
        const HRESULT hr = impl_->reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0,
                                                     nullptr, &flags, &timestamp, sample.GetAddressOf());
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR)) return ReadStatus::error;
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
            ComPtr<IMFMediaType> current;
            if (SUCCEEDED(impl_->reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM),
                                                             current.GetAddressOf()))) {
                WAVEFORMATEX* wave = nullptr;
                UINT32 size = 0;
                if (SUCCEEDED(MFCreateWaveFormatExFromMFMediaType(current.Get(), &wave, &size)) && wave) {
                    if (size >= sizeof(WAVEFORMATEX) && wave->wBitsPerSample == 16 && wave->nBlockAlign && wave->nAvgBytesPerSec) {
                        impl_->format.resize(size);
                        std::memcpy(impl_->format.data(), wave, size);
                        impl_->block_align = wave->nBlockAlign;
                        impl_->avg_bytes_per_sec = wave->nAvgBytesPerSec;
                    }
                    CoTaskMemFree(wave);
                }
            }
        }
        if (sample) {
            if (out.pcm.empty() && timestamp >= 0) {
                out.start_seconds = static_cast<double>(timestamp) / 10'000'000.0;
                impl_->cursor_sec = out.start_seconds;
            }
            ComPtr<IMFMediaBuffer> buffer;
            if (FAILED(sample->ConvertToContiguousBuffer(buffer.GetAddressOf()))) return ReadStatus::error;
            BYTE* data = nullptr;
            DWORD length = 0;
            if (FAILED(buffer->Lock(&data, nullptr, &length))) return ReadStatus::error;
            const size_t aligned_len = length - (length % impl_->block_align);
            if (aligned_len > 0) {
                const size_t need = min_chunk - std::min(min_chunk, out.pcm.size());
                const size_t take = std::min(aligned_len, need);
                out.pcm.insert(out.pcm.end(), data, data + take);
                if (aligned_len > take)
                    impl_->leftover.insert(impl_->leftover.end(), data + take, data + aligned_len);
            }
            buffer->Unlock();
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            impl_->eof = true;
            break;
        }
    }

    if (!out.pcm.empty()) {
        out.duration_seconds = static_cast<double>(out.pcm.size()) / static_cast<double>(impl_->avg_bytes_per_sec);
        impl_->cursor_sec = out.start_seconds + out.duration_seconds;
    }
    return impl_->eof && impl_->leftover.empty() ? ReadStatus::eof : ReadStatus::ok;
}

} // namespace audio_stream
