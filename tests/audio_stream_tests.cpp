// Streaming audio decoder (audio_stream.hpp) and Audio's streaming soundtrack channel tests.
#include "../src/platform/audio.hpp"
#include "../src/platform/audio_stream.hpp"
#include "../src/platform/wav.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <vector>

#ifdef _WIN32
#include <Windows.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#endif

namespace {

#ifdef _WIN32
// The loudest this program has been on the default output within `ms`; -1 when it has no sound there at all.
float loudest(DWORD ms) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IMMDeviceEnumerator> devices; ComPtr<IMMDevice> device; ComPtr<IAudioSessionManager2> manager; ComPtr<IAudioSessionEnumerator> sessions;
    int count = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices))) || FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &device)) ||
        FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(manager.GetAddressOf()))) ||
        FAILED(manager->GetSessionEnumerator(&sessions)) || FAILED(sessions->GetCount(&count))) return -1;
    float most = -1;
    for (int i = 0; i < count; ++i) {
        ComPtr<IAudioSessionControl> session; ComPtr<IAudioSessionControl2> owner; ComPtr<IAudioMeterInformation> meter; DWORD process = 0;
        if (FAILED(sessions->GetSession(i, &session)) || FAILED(session.As(&owner)) || FAILED(owner->GetProcessId(&process)) || process != GetCurrentProcessId() || FAILED(session.As(&meter))) continue;
        for (const auto end = GetTickCount64() + ms; GetTickCount64() < end; Sleep(5)) { float peak = 0; if (SUCCEEDED(meter->GetPeakValue(&peak))) most = std::max(most, peak); }
    }
    return most;
}
#endif

std::vector<uint8_t> buildWavBytes(uint32_t rate, uint16_t channels, double seconds, double freq = 440.0) {
    const uint32_t frames = static_cast<uint32_t>(rate * seconds);
    const uint16_t block = static_cast<uint16_t>(channels * 2);
    const uint32_t data = frames * block;
    std::vector<uint8_t> bytes;
    bytes.reserve(44 + data);
    const auto text = [&](const char* tag) { bytes.insert(bytes.end(), tag, tag + 4); };
    const auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) bytes.push_back(static_cast<uint8_t>(v >> (8 * i))); };
    const auto u16 = [&](uint16_t v) { bytes.push_back(static_cast<uint8_t>(v)); bytes.push_back(static_cast<uint8_t>(v >> 8)); };
    text("RIFF"); u32(36 + data); text("WAVE");
    text("fmt "); u32(16); u16(1); u16(channels); u32(rate); u32(rate * block); u16(block); u16(16);
    text("data"); u32(data);
    for (uint32_t i = 0; i < frames; ++i) {
        const auto s = static_cast<int16_t>(0.5 * 32767.0 * std::sin(2.0 * std::numbers::pi * freq * i / rate));
        for (uint16_t c = 0; c < channels; ++c) u16(static_cast<uint16_t>(s));
    }
    return bytes;
}

} // namespace

int main() {
#ifndef _WIN32
    setenv("SDL_AUDIO_DRIVER", "dummy", 1);
#else
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
    const auto tmp = std::filesystem::temp_directory_path() / "launchme_audio_stream_test.wav";
    const auto wav = buildWavBytes(48000, 2, 2.0, 440.0);
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(wav.data()), static_cast<std::streamsize>(wav.size()));
    }
    struct Cleanup { std::filesystem::path p; ~Cleanup() { std::error_code ec; std::filesystem::remove(p, ec); } } cleanup{tmp};

    // 1. Open local file, verify format and duration.
    audio_stream::Decoder dec;
    if (!dec.open(tmp.wstring())) { std::cerr << "open failed\n"; return 1; }
    if (!dec.isOpen() || dec.format().size() < sizeof(WAVEFORMATEX)) { std::cerr << "format missing\n"; return 2; }
    const auto* fmt = reinterpret_cast<const WAVEFORMATEX*>(dec.format().data());
    if (fmt->nSamplesPerSec != 48000 || fmt->nChannels != 2 || fmt->wBitsPerSample != 16) { std::cerr << "bad format\n"; return 3; }
    if (dec.duration() < 1.8 || dec.duration() > 2.2) { std::cerr << "bad duration: " << dec.duration() << "\n"; return 4; }

    // 2. Chunked streaming read.
    size_t total_bytes = 0;
    int chunks = 0;
    for (;;) {
        audio_stream::Chunk chunk;
        const auto st = dec.readChunk(chunk, 48000 * 4 / 4); // 0.25 s chunks
        if (st == audio_stream::ReadStatus::error || st == audio_stream::ReadStatus::cancelled) {
            std::cerr << "read error\n";
            return 5;
        }
        total_bytes += chunk.pcm.size();
        if (!chunk.pcm.empty()) ++chunks;
        if (st == audio_stream::ReadStatus::eof) break;
    }
    if (chunks < 4 || total_bytes < 48000 * 4) { std::cerr << "too few bytes: " << total_bytes << " chunks=" << chunks << "\n"; return 6; }

    // 3. Seek back to ~1.0s and read again.
    if (!dec.seek(1.0)) { std::cerr << "seek failed\n"; return 7; }
    audio_stream::Chunk after_seek;
    const auto st2 = dec.readChunk(after_seek, 48000 * 4 / 4);
    if ((st2 != audio_stream::ReadStatus::ok && st2 != audio_stream::ReadStatus::eof) || after_seek.pcm.empty()) {
        std::cerr << "read after seek failed\n";
        return 8;
    }
    if (after_seek.start_seconds < 0.7 || after_seek.start_seconds > 1.3) {
        std::cerr << "unexpected seek timestamp: " << after_seek.start_seconds << "\n";
        return 9;
    }

    // 4. Cancellation check.
    audio_stream::Chunk cancelled_chunk;
    if (dec.readChunk(cancelled_chunk, 48000, [] { return true; }) != audio_stream::ReadStatus::cancelled) {
        std::cerr << "cancel not respected\n";
        return 10;
    }

    // 5. Audio streaming soundtrack channel: floor ownership & pause/stop transitions.
    Audio audio;
    audio.setDesktop(true); // Soundtrack must still play in Desktop mode!
    audio.setSoundtrackLevel(0.6f);
    if (audio.beginSoundtrack(dec.format(), 0.0)) {
        if (!audio.soundtrackActive() || !audio.soundtrackHoldsFloor()) { std::cerr << "soundtrack not active\n"; return 11; }
        if (!audio.pushSoundtrackChunk(after_seek.pcm, 0.0, false)) { std::cerr << "push failed\n"; return 12; }
        for (int i = 0; i < 6; ++i) audio.update(0.05f);
#ifdef _WIN32
        const float heard = loudest(300); // Tests make no sound (tests/silence.cpp).
        std::cout << "loudest while playing: " << heard << '\n';
        if (heard > 0) { std::cerr << "a test can be heard\n"; return 16; }
#endif
        audio.setSoundtrackUserPaused(true);
        if (!audio.soundtrackHoldsFloor() || audio.soundtrackPlaying()) { std::cerr << "pause state wrong\n"; return 13; }
        audio.setSoundtrackUserPaused(false);
        if (!audio.soundtrackPlaying()) { std::cerr << "resume state wrong\n"; return 14; }
        audio.stopSoundtrack(true);
        if (audio.soundtrackActive() || audio.soundtrackHoldsFloor()) { std::cerr << "stop failed\n"; return 15; }
    }

    std::cout << "audio_stream and soundtrack channel tests passed\n";
    return 0;
}
