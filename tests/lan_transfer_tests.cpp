#include "../src/net/lan_transfer.hpp"
#include "../src/net/lan_transfer_crypto.hpp"
#include "../src/platform/profile_transfer.hpp"
#include "../src/platform/text_encoding.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
namespace fs = std::filesystem;

std::vector<uint8_t> fromHex(std::string_view hex) {
    auto val = [](char c) -> uint8_t {
        if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
        if (c >= 'a' && c <= 'f') return static_cast<uint8_t>(10 + c - 'a');
        if (c >= 'A' && c <= 'F') return static_cast<uint8_t>(10 + c - 'A');
        return 0;
    };
    std::vector<uint8_t> out;
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i + 1 < hex.size(); i += 2)
        out.push_back(static_cast<uint8_t>((val(hex[i]) << 4) | val(hex[i + 1])));
    return out;
}

std::string readText(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

struct TempDir {
    fs::path path;
    explicit TempDir(const wchar_t* tag) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / (std::wstring(L"launchme-lan-test-") + tag + L"-" + std::to_wstring(stamp));
        fs::create_directories(path);
    }
    ~TempDir() { std::error_code ec; fs::remove_all(path, ec); }
};

int check(bool ok, int code, const char* what) {
    if (!ok) {
        std::cerr << "FAIL [" << code << "]: " << what << "\n";
        return code;
    }
    return 0;
}
} // namespace

int main() {
    using namespace lan_transfer;

    // 1. Private LAN IPv4 validation & endpoint parsing.
    if (int r = check(parseLanEndpoint("192.168.1.42").has_value(), 1, "192.168.1.42")) return r;
    if (int r = check(parseLanEndpoint("192.168.0.1:50000")->port == 50000, 2, "explicit port")) return r;
    if (int r = check(parseLanEndpoint("10.0.0.5").has_value(), 3, "10.0.0.5")) return r;
    if (int r = check(parseLanEndpoint("172.16.0.1").has_value(), 4, "172.16.0.1")) return r;
    if (int r = check(parseLanEndpoint("172.31.255.254").has_value(), 5, "172.31.255.254")) return r;
    if (int r = check(!parseLanEndpoint("8.8.8.8").has_value(), 6, "reject public IP")) return r;
    if (int r = check(!parseLanEndpoint("172.15.255.255").has_value(), 7, "reject 172.15")) return r;
    if (int r = check(!parseLanEndpoint("172.32.0.1").has_value(), 8, "reject 172.32")) return r;
    if (int r = check(!parseLanEndpoint("169.254.1.1").has_value(), 9, "reject link-local")) return r;
    if (int r = check(!parseLanEndpoint("100.64.0.1").has_value(), 10, "reject CGNAT/Tailscale")) return r;
    if (int r = check(!parseLanEndpoint("127.0.0.1").has_value(), 11, "reject loopback by default")) return r;
    if (int r = check(parseLanEndpoint("127.0.0.1:1234", default_port, true).has_value(), 12, "allow loopback in tests")) return r;
    if (int r = check(!parseLanEndpoint("192.168.1.1:0").has_value(), 13, "reject port 0")) return r;
    if (int r = check(!parseLanEndpoint("192.168.1.1:70000").has_value(), 14, "reject port > 65535")) return r;
    if (int r = check(!parseLanEndpoint("not-an-ip").has_value(), 15, "reject hostname")) return r;

    // 2. P-256 ECDH cross-platform endianness vector: priv=1, pub=G => shared secret MUST equal Gx (big-endian).
    {
        const auto gx = fromHex("6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296");
        const auto gy = fromHex("4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5");
        std::array<uint8_t, 32> priv_one{};
        priv_one[31] = 1;
        std::array<uint8_t, crypto::pubkey_size> g_pub{};
        std::memcpy(g_pub.data(), gx.data(), 32);
        std::memcpy(g_pub.data() + 32, gy.data(), 32);
        auto kp1 = crypto::keyPairFromRaw(priv_one, g_pub);
        if (int r = check(kp1.has_value(), 20, "keyPairFromRaw(1, G)")) return r;
        auto sec = crypto::sharedSecret(*kp1, g_pub);
        if (int r = check(sec.has_value(), 21, "sharedSecret(1, G)")) return r;
        if (int r = check(std::memcmp(sec->data(), gx.data(), 32) == 0, 22, "P-256 shared secret matches big-endian Gx")) return r;

        auto a = crypto::generateKeyPair();
        auto b = crypto::generateKeyPair();
        if (int r = check(a.has_value() && b.has_value(), 23, "generateKeyPair")) return r;
        auto ab = crypto::sharedSecret(*a, b->pub);
        auto ba = crypto::sharedSecret(*b, a->pub);
        if (int r = check(ab.has_value() && ba.has_value() && *ab == *ba, 24, "ECDH symmetry")) return r;
    }

    // 3. RFC 5869 Appendix A.1 HKDF-SHA256 test vector + PIN derivation sensitivity.
    {
        const std::vector<uint8_t> ikm(22, 0x0b);
        const auto salt = fromHex("000102030405060708090a0b0c");
        const auto info_bytes = fromHex("f0f1f2f3f4f5f6f7f8f9");
        const std::string info(reinterpret_cast<const char*>(info_bytes.data()), info_bytes.size());
        const auto expected = fromHex("3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865");
        auto okm = crypto::hkdfSha256(ikm, salt, info, 42);
        if (int r = check(okm.has_value() && *okm == expected, 30, "RFC 5869 HKDF-SHA256")) return r;

        for (int i = 0; i < 20; ++i) {
            auto pin = crypto::randomPin();
            if (int r = check(pin.has_value() && pin->size() == 6, 31, "randomPin length")) return r;
            for (char c : *pin) if (int r = check(c >= '0' && c <= '9', 32, "randomPin digits")) return r;
        }
        std::array<uint8_t, 32> shared{};
        shared[0] = 0x42;
        std::array<uint8_t, 16> cn{}, sn{};
        cn[0] = 1; sn[0] = 2;
        auto k1 = crypto::deriveSessionKeys(shared, cn, sn, "123456");
        auto k2 = crypto::deriveSessionKeys(shared, cn, sn, "123457");
        if (int r = check(k1 && k2 && k1->enc_key != k2->enc_key && k1->auth_key != k2->auth_key && k1->zip_secret != k2->zip_secret,
                          33, "different PIN derives different keys")) return r;
    }

    // 4. End-to-end loopback transfer with settings + keys + stageImport + applyPending.
    {
        TempDir src(L"src"), dst(L"dst");
        fs::create_directories(src.path / L"themes");
        { std::ofstream(src.path / L"themes" / L"deck.json") << "{\"accent\":\"blue\"}"; }
        { std::ofstream(src.path / L"steam_api_key.txt") << "FAKE-API-KEY-123"; }

        std::mutex mu;
        std::condition_variable cv;
        uint16_t port = 0;
        std::string pin;
        bool ready = false;

        ReceiveRequest r_in;
        r_in.output_zip = dst.path / L"lan-incoming.zip";
        r_in.port = 0;
        r_in.timeout_seconds = 15;
        r_in.loopback_only = true;
        r_in.device_name = "SteamDeck (Linux)";
        r_in.on_progress = [&](const ReceiveProgress& p) {
            if (p.phase == ReceiveProgress::Phase::listening && !p.pin.empty()) {
                std::lock_guard lock(mu);
                if (!ready) {
                    port = p.port;
                    pin = text_encoding::utf8Lenient(p.pin);
                    ready = true;
                    cv.notify_all();
                }
            }
        };

        ReceiveResult r_out;
        std::thread receiver([&] { r_out = receive(r_in); });
        {
            std::unique_lock lock(mu);
            cv.wait_for(lock, std::chrono::seconds(5), [&] { return ready; });
        }
        if (int r = check(ready && port != 0 && pin.size() == 6, 40, "receiver ready with port and PIN")) {
            receiver.join();
            return r;
        }

        // First try one wrong PIN (should fail with 2 attempts left, receiver stays open).
        SendRequest bad_in;
        bad_in.target = "127.0.0.1:" + std::to_string(port);
        bad_in.pin = (pin == "000000") ? "111111" : "000000";
        bad_in.config = src.path;
        bad_in.parts = {profile_transfer::Part::settings};
        bad_in.allow_loopback = true;
        const auto bad_out = send(bad_in);
        if (int r = check(!bad_out.ok && bad_out.error.find(L"2") != std::wstring::npos, 41, "1st wrong PIN leaves 2 attempts")) {
            receiver.join();
            return r;
        }

        // Now send with the right PIN.
        SendRequest s_in;
        s_in.target = "127.0.0.1:" + std::to_string(port);
        s_in.pin = pin;
        s_in.config = src.path;
        s_in.parts = {profile_transfer::Part::settings, profile_transfer::Part::keys};
        s_in.app_version = "1.5.5";
        s_in.device_name = "MainPC (Windows)";
        s_in.allow_loopback = true;
        const auto s_out = send(s_in);
        receiver.join();

        if (int r = check(s_out.ok && s_out.bytes > 0 && s_out.peer_name == L"SteamDeck (Linux)", 42, "sender succeeded")) return r;
        if (int r = check(r_out.ok && r_out.manifest && r_out.peer_name == L"MainPC (Windows)" && !r_out.zip_secret.empty(),
                          43, "receiver succeeded with manifest and derived secret")) return r;

        // Stage & apply on receiver using the handshake-derived zip_secret (no extra user password!).
        profile_transfer::ImportInput imp;
        imp.config = dst.path;
        imp.zip = r_out.zip;
        imp.parts = {profile_transfer::Part::settings, profile_transfer::Part::keys};
        imp.password = r_out.zip_secret;
        imp.mode = profile_transfer::Mode::replace;
        const auto staged = profile_transfer::stageImport(imp);
        if (int r = check(staged.ok, 44, "stageImport with derived secret")) return r;
        if (int r = check(profile_transfer::applyPending(dst.path).ok, 45, "applyPending")) return r;
        if (int r = check(readText(dst.path / L"themes" / L"deck.json") == "{\"accent\":\"blue\"}", 46, "settings file transferred")) return r;
        if (int r = check(readText(dst.path / L"steam_api_key.txt") == "FAKE-API-KEY-123", 47, "sealed key file transferred")) return r;
    }

    // 5. 3 wrong PIN attempts immediately lock and close the receiver.
    {
        TempDir src(L"lock-src"), dst(L"lock-dst");
        std::mutex mu;
        std::condition_variable cv;
        uint16_t port = 0;
        std::string pin;
        bool ready = false;

        ReceiveRequest r_in;
        r_in.output_zip = dst.path / L"lock.zip";
        r_in.port = 0;
        r_in.timeout_seconds = 15;
        r_in.loopback_only = true;
        r_in.on_progress = [&](const ReceiveProgress& p) {
            if (p.phase == ReceiveProgress::Phase::listening && !p.pin.empty()) {
                std::lock_guard lock(mu);
                if (!ready) { port = p.port; pin = text_encoding::utf8Lenient(p.pin); ready = true; cv.notify_all(); }
            }
        };
        ReceiveResult r_out;
        std::thread receiver([&] { r_out = receive(r_in); });
        { std::unique_lock lock(mu); cv.wait_for(lock, std::chrono::seconds(5), [&] { return ready; }); }

        const std::string wrong = (pin == "999999") ? "888888" : "999999";
        for (int attempt = 0; attempt < max_pin_attempts; ++attempt) {
            SendRequest s_in;
            s_in.target = "127.0.0.1:" + std::to_string(port);
            s_in.pin = wrong;
            s_in.config = src.path;
            s_in.parts = {profile_transfer::Part::settings};
            s_in.allow_loopback = true;
            const auto out = send(s_in);
            if (int r = check(!out.ok, 50 + attempt, "wrong PIN rejected")) { receiver.join(); return r; }
        }
        receiver.join();
        if (int r = check(!r_out.ok && r_out.locked, 55, "receiver locked after 3 wrong PINs")) return r;
    }

    // 6. Expiry after short timeout.
    {
        TempDir dst(L"expire");
        ReceiveRequest r_in;
        r_in.output_zip = dst.path / L"exp.zip";
        r_in.port = 0;
        r_in.timeout_seconds = 1;
        r_in.loopback_only = true;
        const auto t0 = std::chrono::steady_clock::now();
        const auto r_out = receive(r_in);
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        if (int r = check(!r_out.ok && r_out.expired && elapsed >= 800 && elapsed < 5000, 60, "receiver expired cleanly")) return r;
    }

    // 7. Cancel stops listening immediately.
    {
        TempDir dst(L"cancel");
        std::atomic_bool stop{false};
        ReceiveRequest r_in;
        r_in.output_zip = dst.path / L"cancel.zip";
        r_in.port = 0;
        r_in.timeout_seconds = 30;
        r_in.loopback_only = true;
        r_in.cancel = [&] { return stop.load(); };
        r_in.on_progress = [&](const ReceiveProgress& p) {
            if (p.phase == ReceiveProgress::Phase::listening) stop.store(true);
        };
        const auto t0 = std::chrono::steady_clock::now();
        const auto r_out = receive(r_in);
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        if (int r = check(!r_out.ok && r_out.cancelled && elapsed < 2000, 70, "receiver cancelled quickly")) return r;
    }

    std::cout << "All lan_transfer_tests passed.\n";
    return 0;
}
