// Windows, by hand or on a build machine: encodes three pieces from memory, joins them with a tone and reads the clip
// back; then records a window of its own for a few seconds where the card can. clip_live_test <folder for the clips>
#include "../src/platform/clip_encoder_windows.hpp"
#include "../src/platform/clip_recorder.hpp"

#include <mferror.h>

#include <cmath>
#include <iostream>
#include <string>

using Microsoft::WRL::ComPtr;
using clip_encoder::second;

namespace {
ComPtr<IMFSample> frame(const clip_encoder::Format& format, int number) {
    const DWORD size = format.width * format.height * 3 / 2;
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMFSample> sample;
    BYTE* data = nullptr;
    if (FAILED(MFCreateMemoryBuffer(size, buffer.GetAddressOf())) || FAILED(buffer->Lock(&data, nullptr, nullptr))) return {};
    for (uint32_t y = 0; y < format.height; ++y) // A bright bar goes from left to right once in the clip.
        for (uint32_t x = 0; x < format.width; ++x) data[y * format.width + x] = std::abs(static_cast<int>(x) - number * static_cast<int>(format.width) / 360) < 20 ? 220 : 60;
    std::fill(data + format.width * format.height, data + size, BYTE{128});
    buffer->Unlock();
    buffer->SetCurrentLength(size);
    if (FAILED(MFCreateSample(sample.GetAddressOf())) || FAILED(sample->AddBuffer(buffer.Get()))) return {};
    return sample;
}

struct Read { int64_t length = 0; int pictures = 0, keys = 0, sounds = 0; int64_t gap = 0, last_sound = 0; };
Read read(const std::filesystem::path& file) {
    Read out;
    ComPtr<IMFSourceReader> reader;
    if (FAILED(MFCreateSourceReaderFromURL(file.c_str(), nullptr, reader.GetAddressOf()))) return out;
    PROPVARIANT value{};
    if (SUCCEEDED(reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &value))) out.length = static_cast<int64_t>(value.uhVal.QuadPart);
    int64_t before = -1;
    for (;;) {
        DWORD stream = 0, flags = 0;
        LONGLONG time = 0;
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_ANY_STREAM), 0, &stream, &flags, &time, sample.GetAddressOf()))) break;
        if (sample) {
            ComPtr<IMFMediaType> type;
            GUID major{};
            reader->GetNativeMediaType(stream, 0, type.GetAddressOf());
            type->GetGUID(MF_MT_MAJOR_TYPE, &major);
            if (major == MFMediaType_Video) {
                UINT32 key = 0;
                sample->GetUINT32(MFSampleExtension_CleanPoint, &key);
                out.keys += key != 0; ++out.pictures;
                if (before >= 0) out.gap = std::max<int64_t>(out.gap, time - before);
                before = time;
            } else { ++out.sounds; out.last_sound = time; }
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { // Of one stream: the other may go on.
            static int ended; if (++ended % 2 == 0 || !out.sounds) break;
        }
    }
    return out;
}
void print(const char* name, const Read& read) {
    std::cout << name << ": " << read.length / 10000 << " ms, " << read.pictures << " pictures (" << read.keys << " keys, longest step " << read.gap / 10000 << " ms), "
              << read.sounds << " sounds, the last at " << read.last_sound / 10000 << " ms" << std::endl;
}
}

int wmain(int argc, wchar_t** argv) {
    const std::filesystem::path folder = argc > 1 ? argv[1] : L"clips";
    std::filesystem::create_directories(folder);
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) || FAILED(MFStartup(MF_VERSION))) { std::cout << "no Media Foundation" << std::endl; return 1; }
    std::cout << "hardware encoder: " << clip_encoder::hardwareEncoder() << std::endl;
    const clip_encoder::Format format{640, 360, 60, 4'000'000};
    std::vector<clip_encoder::Piece> pieces;
    clip_encoder::Trouble trouble;
    for (int piece = 0; piece < 3; ++piece) {
        auto writer = clip_encoder::Writer::open(format, nullptr, trouble);
        if (!writer) { std::cout << "the writer did not open: " << trouble.text << std::endl; return 2; }
        for (int i = 0; i < 120; ++i)
            if (const auto picture = frame(format, piece * 120 + i); !picture || !writer->write(picture.Get(), i * second / 60, second / 60)) { std::cout << "frame " << i << " refused" << std::endl; return 3; }
        if (!writer->finish()) { std::cout << "the piece did not end" << std::endl; return 4; }
        pieces.push_back({writer->file(), piece * 2 * second, 2 * second});
    }
    std::vector<int16_t> tone(static_cast<size_t>(6) * clip_encoder::sound_rate * clip_encoder::sound_channels);
    for (size_t i = 0; i < tone.size(); ++i) tone[i] = static_cast<int16_t>(6000 * std::sin(static_cast<double>(i / 2) * 2 * 3.14159265 * 440 / clip_encoder::sound_rate));
    if (!clip_encoder::join(pieces, tone, folder / L"joined.mp4", trouble)) { std::cout << "not joined with sound: " << trouble.text << std::endl; return 5; }
    if (!clip_encoder::join(pieces, {}, folder / L"silent.mp4", trouble)) { std::cout << "not joined without sound: " << trouble.text << std::endl; return 6; }
    const auto joined = read(folder / L"joined.mp4"), silent = read(folder / L"silent.mp4");
    print("joined", joined); print("silent", silent);
    if (joined.pictures != 360 || silent.pictures != 360 || !joined.sounds || silent.sounds || std::abs(joined.length - 6 * second) > second / 5 || joined.gap > second / 25) return 7;

    // The recorder itself, on a window that changes its colour.
    WNDCLASSW kind{};
    kind.lpfnWndProc = DefWindowProcW; kind.hInstance = GetModuleHandleW(nullptr); kind.lpszClassName = L"launchme clip test";
    RegisterClassW(&kind);
    const HWND window = CreateWindowExW(WS_EX_TOPMOST, kind.lpszClassName, L"clip", WS_POPUP | WS_VISIBLE, 40, 40, 800, 450, nullptr, nullptr, kind.hInstance, nullptr);
    SetForegroundWindow(window);
    std::cout << "in front: " << (GetForegroundWindow() == window) << ", support: " << static_cast<int>(clip_recorder::support()) << std::endl;
    clip_recorder::Target target;
    target.window = window;
    auto recorder = clip_recorder::start(target);
    int recorded = 0;
    for (int i = 0; i < 480; ++i) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        const HDC canvas = GetDC(window);
        const RECT all{0, 0, 800, 450}, bar{i * 800 / 480, 0, i * 800 / 480 + 40, 450};
        const HBRUSH ground = CreateSolidBrush(RGB(20, 40, 90)), light = CreateSolidBrush(RGB(240, 180, 40));
        FillRect(canvas, &all, ground); FillRect(canvas, &bar, light);
        DeleteObject(ground); DeleteObject(light); ReleaseDC(window, canvas);
        Sleep(25);
        recorded += recorder->state() == clip_recorder::State::recording;
    }
    std::cout << "recorder: state " << static_cast<int>(recorder->state()) << ", recording in " << recorded << " of 480 looks, trouble: " << recorder->trouble() << std::endl;
    if (recorded) {
        const auto clip = recorder->save(folder);
        if (!clip) { std::cout << "the clip was not saved" << std::endl; return 8; }
        print("recorded", read(*clip));
    }
    recorder.reset();
    std::cout << "ended" << std::endl;
    return 0;
}
