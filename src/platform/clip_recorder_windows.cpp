#include "clip_recorder.hpp"
#include "clip_encoder_windows.hpp"

#include <audioclient.h>
#include <d3d11_4.h>
#include <dwmapi.h>
#include <dxgi1_2.h>
#include <mferror.h>
#include <mmdeviceapi.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cwchar>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace clip_recorder {
namespace {

using clip_encoder::second;
constexpr int64_t piece_length = 5 * second, frame_length = second / frames_per_second;
constexpr size_t sound_kept = static_cast<size_t>(clip_seconds + 15) * clip_encoder::sound_rate * clip_encoder::sound_channels;

int64_t clockNow() { // The performance counter in 100 ns, as WASAPI stamps its packets.
    static const int64_t frequency = [] { LARGE_INTEGER value{}; QueryPerformanceFrequency(&value); return value.QuadPart; }();
    LARGE_INTEGER count{};
    QueryPerformanceCounter(&count);
    return count.QuadPart / frequency * second + count.QuadPart % frequency * second / frequency;
}

// What the computer plays, as 16-bit stereo.
class Sound {
public:
    ~Sound() { close(); }
    void open() {
        close();
        ComPtr<IMMDeviceEnumerator> devices;
        ComPtr<IMMDevice> device;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(devices.GetAddressOf()))) ||
            FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, device.GetAddressOf())) ||
            FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client_.GetAddressOf())))) { close(); return; }
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = clip_encoder::sound_channels;
        format.nSamplesPerSec = clip_encoder::sound_rate;
        format.wBitsPerSample = 16;
        format.nBlockAlign = format.nChannels * 2;
        format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
        constexpr DWORD flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if (FAILED(client_->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 2 * second, 0, &format, nullptr)) ||
            FAILED(client_->GetService(IID_PPV_ARGS(capture_.GetAddressOf()))) || FAILED(client_->Start())) close();
    }
    void close() {
        if (client_) client_->Stop();
        capture_.Reset(); client_.Reset();
    }
    bool working() const { return capture_ != nullptr; }
    // Gives every packet heard so far to `take(samples, count, time)`; samples are null for silence.
    template <typename Take> void read(Take&& take) {
        while (capture_) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            UINT64 time = 0;
            const HRESULT result = capture_->GetBuffer(&data, &frames, &flags, nullptr, &time);
            if (FAILED(result)) { close(); return; } // The device is gone: opened again within a second.
            if (result == AUDCLNT_S_BUFFER_EMPTY || !frames) return;
            take(flags & AUDCLNT_BUFFERFLAGS_SILENT ? nullptr : reinterpret_cast<const int16_t*>(data), frames,
                 flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR ? int64_t{0} : static_cast<int64_t>(time));
            capture_->ReleaseBuffer(frames);
        }
    }
private:
    ComPtr<IAudioClient> client_;
    ComPtr<IAudioCaptureClient> capture_;
};

// The game's display as the card draws it, and the way from there to the encoder's frames; nothing leaves the card.
class Screen {
public:
    bool open(HMONITOR monitor, const RECT& area, clip_encoder::Trouble& trouble) {
        ComPtr<IDXGIFactory1> factory;
        if (!trouble.ok(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())), "CreateDXGIFactory1")) return false;
        ComPtr<IDXGIAdapter1> adapter;
        for (UINT a = 0; !output_ && factory->EnumAdapters1(a, adapter.ReleaseAndGetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++a) {
            ComPtr<IDXGIOutput> output;
            for (UINT o = 0; adapter->EnumOutputs(o, output.ReleaseAndGetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++o) {
                DXGI_OUTPUT_DESC about{};
                if (FAILED(output->GetDesc(&about)) || about.Monitor != monitor) continue;
                display_ = about.DesktopCoordinates;
                output.As(&output_);
                break;
            }
            if (output_) break;
        }
        if (!trouble.ok(output_ ? S_OK : DXGI_ERROR_NOT_FOUND, "the game's display")) return false;
        const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
        if (!trouble.ok(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                     levels, static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, device_.GetAddressOf(), nullptr, context_.GetAddressOf()), "D3D11CreateDevice")) return false;
        ComPtr<ID3D11Multithread> shared;
        if (SUCCEEDED(context_.As(&shared))) shared->SetMultithreadProtected(TRUE); // The encoder works on threads of its own.
        if (!trouble.ok(device_.As(&video_), "ID3D11VideoDevice") || !trouble.ok(context_.As(&processing_), "ID3D11VideoContext") || !trouble.ok(duplicate(), "DuplicateOutput")) return false;
        UINT token = 0;
        if (!trouble.ok(MFCreateDXGIDeviceManager(&token, manager_.GetAddressOf()), "MFCreateDXGIDeviceManager") || !trouble.ok(manager_->ResetDevice(device_.Get(), token), "ResetDevice")) return false;
        area_ = area;
        size_ = outputSize(static_cast<uint32_t>(area.right - area.left), static_cast<uint32_t>(area.bottom - area.top));
        return size_.width != 0 && trouble.ok(frames(), "InitializeSampleAllocatorEx");
    }
    IMFDXGIDeviceManager* manager() const { return manager_.Get(); }
    Size size() const { return size_; }
    void crop(const RECT& area) { area_ = area; }

    enum class Look { drawn, same, lost };
    // Takes what the display shows now, waiting for it at most `wait` ms.
    Look look(UINT wait) {
        if (!duplication_) return SUCCEEDED(duplicate()) ? Look::same : Look::lost;
        ComPtr<IDXGIResource> resource;
        DXGI_OUTDUPL_FRAME_INFO about{};
        const HRESULT result = duplication_->AcquireNextFrame(wait, &about, resource.GetAddressOf());
        if (result == DXGI_ERROR_WAIT_TIMEOUT) return Look::same;
        if (FAILED(result)) { duplication_.Reset(); return Look::lost; } // A change of the display's mode, or another desktop.
        ComPtr<ID3D11Texture2D> picture;
        const bool drawn = (about.LastPresentTime.QuadPart != 0 || !kept_) && SUCCEEDED(resource.As(&picture)) && keep(picture.Get());
        duplication_->ReleaseFrame();
        return drawn ? Look::drawn : Look::same;
    }
    bool ready() const { return kept_ != nullptr; }

    // The picture taken last, cut to the game and scaled, as a frame for the encoder; null when none is free.
    ComPtr<IMFSample> frame() {
        ComPtr<IMFSample> sample;
        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IMFDXGIBuffer> on_card;
        ComPtr<IMF2DBuffer> plane;
        ComPtr<ID3D11Texture2D> texture;
        UINT index = 0;
        DWORD length = 0;
        if (!kept_ || FAILED(allocator_->AllocateSample(sample.GetAddressOf())) || FAILED(sample->GetBufferByIndex(0, buffer.GetAddressOf())) ||
            FAILED(buffer.As(&on_card)) || FAILED(on_card->GetResource(IID_PPV_ARGS(texture.GetAddressOf()))) || FAILED(on_card->GetSubresourceIndex(&index))) return {};
        D3D11_TEXTURE2D_DESC about{};
        texture->GetDesc(&about);
        D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC into{};
        if (about.ArraySize > 1) {
            into.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2DARRAY;
            into.Texture2DArray.FirstArraySlice = index;
            into.Texture2DArray.ArraySize = 1;
        } else into.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
        ComPtr<ID3D11VideoProcessorOutputView> view;
        if (FAILED(video_->CreateVideoProcessorOutputView(texture.Get(), modes_.Get(), &into, view.GetAddressOf()))) return {};

        RECT from{area_.left - display_.left, area_.top - display_.top, area_.right - display_.left, area_.bottom - display_.top};
        from.left = std::clamp<LONG>(from.left, 0, static_cast<LONG>(kept_size_.width) - 2);
        from.top = std::clamp<LONG>(from.top, 0, static_cast<LONG>(kept_size_.height) - 2);
        from.right = std::clamp<LONG>(from.right, from.left + 2, static_cast<LONG>(kept_size_.width));
        from.bottom = std::clamp<LONG>(from.bottom, from.top + 2, static_cast<LONG>(kept_size_.height));
        const auto place = fitted({static_cast<uint32_t>(from.right - from.left), static_cast<uint32_t>(from.bottom - from.top)}, size_);
        const RECT to{place.left, place.top, place.right, place.bottom}, whole{0, 0, static_cast<LONG>(size_.width), static_cast<LONG>(size_.height)};
        processing_->VideoProcessorSetStreamSourceRect(processor_.Get(), 0, TRUE, &from);
        processing_->VideoProcessorSetStreamDestRect(processor_.Get(), 0, TRUE, &to);
        processing_->VideoProcessorSetOutputTargetRect(processor_.Get(), TRUE, &whole);
        D3D11_VIDEO_PROCESSOR_STREAM stream{};
        stream.Enable = TRUE;
        stream.pInputSurface = input_.Get();
        if (FAILED(processing_->VideoProcessorBlt(processor_.Get(), view.Get(), 0, 1, &stream))) return {};
        // A buffer on the card says it is empty until told otherwise.
        if (FAILED(buffer.As(&plane)) || FAILED(plane->GetContiguousLength(&length)) || FAILED(buffer->SetCurrentLength(length))) return {};
        return sample;
    }
private:
    HRESULT duplicate() {
        duplication_.Reset();
        if (const HRESULT result = output_->DuplicateOutput(device_.Get(), duplication_.GetAddressOf()); FAILED(result)) return result;
        DXGI_OUTDUPL_DESC about{};
        duplication_->GetDesc(&about);
        // A display on its side is not recorded.
        return about.Rotation == DXGI_MODE_ROTATION_IDENTITY || about.Rotation == DXGI_MODE_ROTATION_UNSPECIFIED ? S_OK : DXGI_ERROR_UNSUPPORTED;
    }
    bool keep(ID3D11Texture2D* picture) {
        D3D11_TEXTURE2D_DESC about{};
        picture->GetDesc(&about);
        if (!kept_ || kept_size_ != Size{about.Width, about.Height}) {
            kept_.Reset(); input_.Reset();
            about.Usage = D3D11_USAGE_DEFAULT;
            about.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            about.CPUAccessFlags = 0; about.MiscFlags = 0; about.MipLevels = 1; about.ArraySize = 1;
            if (FAILED(device_->CreateTexture2D(&about, nullptr, kept_.GetAddressOf()))) return false;
            kept_size_ = {about.Width, about.Height};
            if (!processor(about.Format)) { kept_.Reset(); return false; }
        }
        context_->CopyResource(kept_.Get(), picture);
        return true;
    }
    bool processor(DXGI_FORMAT) {
        D3D11_VIDEO_PROCESSOR_CONTENT_DESC content{};
        content.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
        content.InputFrameRate = content.OutputFrameRate = {static_cast<UINT>(frames_per_second), 1};
        content.InputWidth = kept_size_.width; content.InputHeight = kept_size_.height;
        content.OutputWidth = size_.width; content.OutputHeight = size_.height;
        content.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
        modes_.Reset(); processor_.Reset();
        if (FAILED(video_->CreateVideoProcessorEnumerator(&content, modes_.GetAddressOf())) || FAILED(video_->CreateVideoProcessor(modes_.Get(), 0, processor_.GetAddressOf()))) return false;
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC view{};
        view.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
        if (FAILED(video_->CreateVideoProcessorInputView(kept_.Get(), modes_.Get(), &view, input_.GetAddressOf()))) return false;
        D3D11_VIDEO_PROCESSOR_COLOR_SPACE rgb{}, yuv{};
        rgb.YCbCr_Matrix = yuv.YCbCr_Matrix = 1; // BT.709.
        yuv.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
        const D3D11_VIDEO_COLOR black{};
        processing_->VideoProcessorSetStreamColorSpace(processor_.Get(), 0, &rgb);
        processing_->VideoProcessorSetOutputColorSpace(processor_.Get(), &yuv);
        processing_->VideoProcessorSetOutputBackgroundColor(processor_.Get(), FALSE, &black);
        processing_->VideoProcessorSetStreamFrameFormat(processor_.Get(), 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
        processing_->VideoProcessorSetStreamAutoProcessingMode(processor_.Get(), 0, FALSE); // The driver's "improvements" stay out of it.
        return true;
    }
    HRESULT frames() {
        ComPtr<IMFAttributes> options;
        const auto type = clip_encoder::frameType({size_.width, size_.height, frames_per_second, 0});
        HRESULT result = type ? MFCreateVideoSampleAllocatorEx(IID_PPV_ARGS(allocator_.GetAddressOf())) : E_FAIL;
        if (SUCCEEDED(result)) result = MFCreateAttributes(options.GetAddressOf(), 2);
        if (SUCCEEDED(result)) result = allocator_->SetDirectXManager(manager_.Get());
        if (FAILED(result)) return result;
        options->SetUINT32(MF_SA_D3D11_BINDFLAGS, D3D11_BIND_RENDER_TARGET);
        options->SetUINT32(MF_SA_D3D11_USAGE, D3D11_USAGE_DEFAULT);
        return allocator_->InitializeSampleAllocatorEx(4, 16, options.Get(), type.Get());
    }

    ComPtr<IDXGIOutput1> output_;
    ComPtr<IDXGIOutputDuplication> duplication_;
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<ID3D11VideoDevice> video_;
    ComPtr<ID3D11VideoContext> processing_;
    ComPtr<ID3D11VideoProcessorEnumerator> modes_;
    ComPtr<ID3D11VideoProcessor> processor_;
    ComPtr<ID3D11VideoProcessorInputView> input_;
    ComPtr<ID3D11Texture2D> kept_;
    ComPtr<IMFDXGIDeviceManager> manager_;
    ComPtr<IMFVideoSampleAllocatorEx> allocator_;
    Size size_, kept_size_;
    RECT display_{}, area_{};
};

// Where the game draws: its window without the frame, as much of it as the display shows.
bool gameArea(HWND window, HMONITOR& monitor, RECT& area) {
    MONITORINFO about{sizeof(about)};
    RECT client{};
    POINT corner{};
    if (!IsWindow(window) || IsIconic(window)) return false;
    monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    if (!GetMonitorInfoW(monitor, &about) || !GetClientRect(window, &client) || !ClientToScreen(window, &corner)) return false;
    OffsetRect(&client, corner.x, corner.y);
    return IntersectRect(&area, &client, &about.rcMonitor) && area.right - area.left >= 64 && area.bottom - area.top >= 64;
}
bool inFront(HWND window) {
    DWORD game = 0, front = 0;
    GetWindowThreadProcessId(window, &game);
    GetWindowThreadProcessId(GetForegroundWindow(), &front);
    return game && game == front;
}

struct MediaFoundation {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED), media = MFStartup(MF_VERSION);
    ~MediaFoundation() {
        if (SUCCEEDED(media)) MFShutdown();
        if (SUCCEEDED(com)) CoUninitialize();
    }
};

class DuplicationRecorder final : public Recorder {
public:
    explicit DuplicationRecorder(HWND window) : window_(window), thread_([this] {
        try { run(); } catch (...) {}
        std::scoped_lock lock(mutex_);
        state_ = State::failed; // Not reached before the end unless it could not go on.
        changed_.notify_all();
    }) {}
    ~DuplicationRecorder() override {
        stop_ = true;
        thread_.join();
    }
    State state() const override { return state_; }
    std::string trouble() const override { std::scoped_lock lock(mutex_); return trouble_; }

    std::optional<std::filesystem::path> save(const std::filesystem::path& folder) override {
        std::vector<clip_encoder::Piece> pieces;
        std::vector<int16_t> sound;
        {
            std::unique_lock lock(mutex_);
            if (state_ != State::recording || asked_) return std::nullopt;
            asked_ = true;
            changed_.wait_for(lock, std::chrono::seconds(15), [&] { return !asked_ || state_ == State::failed; });
            if (asked_) { asked_ = false; return std::nullopt; }
            pieces.swap(given_); sound.swap(given_sound_);
        }
        if (pieces.empty()) return std::nullopt;
        const MediaFoundation media;
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        const auto file = folder / (L".launchme-clip-" + std::to_wstring(GetTickCount64()) + L".mp4");
        clip_encoder::Trouble trouble;
        if (clip_encoder::join(pieces, sound, file, trouble)) return file;
        say(trouble);
        // The sound is what differs between computers: the pictures without it are still the clip.
        std::filesystem::remove(file, ec);
        if (!sound.empty() && clip_encoder::join(pieces, {}, file, trouble)) return file;
        std::filesystem::remove(file, ec);
        return std::nullopt;
    }

private:
    using Writer = clip_encoder::Writer;
    struct Ending { std::future<std::unique_ptr<Writer>> done; int64_t start = 0, length = 0; };

    void say(const clip_encoder::Trouble& trouble) { std::scoped_lock lock(mutex_); trouble_ = trouble.text; }

    void run() {
        const MediaFoundation media;
        if (FAILED(media.media)) return;
        const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        struct Close { HANDLE handle; ~Close() { if (handle) CloseHandle(handle); } } close{timer};
        int failures = 0;
        while (!stop_ && failures < 5) {
            if (session(timer)) failures = 0;
            else ++failures;
            state_ = failures < 5 ? State::starting : State::failed;
            for (int i = 0; i < 10 && !stop_; ++i) Sleep(100);
        }
    }

    // Records until the game goes to another display or the card is lost. False when nothing could be recorded.
    bool session(HANDLE timer) {
        HMONITOR monitor = nullptr;
        RECT area{};
        while (!gameArea(window_, monitor, area) || !inFront(window_)) { // Not shown yet.
            if (stop_) return true;
            Sleep(200);
        }
        auto screen = std::make_unique<Screen>();
        clip_encoder::Trouble trouble;
        if (!screen->open(monitor, area, trouble)) { say(trouble); return false; }
        const auto size = screen->size();
        const clip_encoder::Format format{size.width, size.height, frames_per_second, bitrate(size)};
        const auto prepare = [format, manager = ComPtr<IMFDXGIDeviceManager>(screen->manager())] {
            clip_encoder::Trouble ignored;
            return Writer::open(format, manager.Get(), ignored);
        };
        auto writer = Writer::open(format, screen->manager(), trouble);
        if (!writer) { say(trouble); return false; }

        std::deque<clip_encoder::Piece> pieces;
        std::deque<Ending> endings;
        std::future<std::unique_ptr<Writer>> next;
        Sound sound;
        sound.open();
        std::vector<int16_t> heard;
        int64_t heard_from = 0; // Which sample `heard` begins with.
        int64_t frame = 0, piece_frame = 0; // Frames recorded, and the first of this piece.
        int64_t epoch = clockNow(), paused = 0, checked = epoch;
        int broken = 0, missed = 0;
        bool recorded = false;
        const auto timeOf = [](int64_t frames) { return frames * second / frames_per_second; };

        const auto collect = [&](bool wait) {
            while (!endings.empty() && (wait || endings.front().done.wait_for(std::chrono::seconds(0)) == std::future_status::ready)) {
                if (const auto ended = endings.front().done.get()) pieces.push_back({ended->file(), endings.front().start, endings.front().length});
                else pieces.clear(); // A hole: what was before it does not join what comes.
                endings.pop_front();
            }
            dropOld(pieces, clip_seconds * second);
        };
        const auto cut = [&] {
            if (!writer || frame == piece_frame) return;
            endings.push_back({std::async(std::launch::async, [ending = std::move(writer)]() mutable { if (!ending->finish()) ending.reset(); return std::move(ending); }),
                               timeOf(piece_frame), timeOf(frame) - timeOf(piece_frame)});
            piece_frame = frame;
            writer = next.valid() ? next.get() : prepare();
        };
        const auto hear = [&](bool keep) {
            sound.read([&](const int16_t* samples, uint32_t frames, int64_t time) {
                if (!keep) return;
                constexpr int64_t channels = clip_encoder::sound_channels, rate = clip_encoder::sound_rate;
                const int64_t end = heard_from + static_cast<int64_t>(heard.size()) / channels;
                const int64_t at = time ? std::max<int64_t>(0, (time - epoch) * rate / second) : end;
                if (at > end + rate / 50) heard.insert(heard.end(), static_cast<size_t>((at - end) * channels), 0); // Nothing played meanwhile.
                const int64_t late = at < end - rate / 20 ? std::min<int64_t>(end - at, frames) : 0;
                const auto count = static_cast<size_t>((frames - late) * channels);
                if (samples) heard.insert(heard.end(), samples + late * channels, samples + late * channels + count);
                else heard.insert(heard.end(), count, 0);
            });
            if (heard.size() > sound_kept + clip_encoder::sound_rate * clip_encoder::sound_channels) {
                const size_t old = heard.size() - sound_kept;
                heard.erase(heard.begin(), heard.begin() + static_cast<ptrdiff_t>(old));
                heard_from += static_cast<int64_t>(old / clip_encoder::sound_channels);
            }
        };
        const auto give = [&] {
            { std::scoped_lock lock(mutex_); if (!asked_) return; }
            hear(!paused);
            cut();
            collect(true);
            std::vector<int16_t> clip;
            if (!pieces.empty() && !heard.empty()) { // From the first piece's beginning to the last one's end.
                constexpr int64_t channels = clip_encoder::sound_channels, rate = clip_encoder::sound_rate;
                const int64_t from = pieces.front().start * rate / second, to = (pieces.back().start + pieces.back().length) * rate / second;
                clip.assign(static_cast<size_t>((to - from) * channels), 0);
                for (int64_t at = std::max(from, heard_from); at < std::min(to, heard_from + static_cast<int64_t>(heard.size()) / channels); ++at)
                    for (int64_t c = 0; c < channels; ++c) clip[static_cast<size_t>((at - from) * channels + c)] = heard[static_cast<size_t>((at - heard_from) * channels + c)];
            }
            std::scoped_lock lock(mutex_);
            given_.assign(pieces.begin(), pieces.end());
            given_sound_ = std::move(clip);
            asked_ = false;
            changed_.notify_all();
        };

        while (!stop_) {
            give();
            if (!writer) return recorded;
            const int64_t now = clockNow();
            if (now - checked >= second / 4) {
                checked = now;
                HMONITOR shown = nullptr;
                const bool visible = gameArea(window_, shown, area) && inFront(window_);
                if (visible && shown != monitor) return true; // Begins again on that one.
                if (visible) screen->crop(area);
                if (!sound.working()) sound.open();
                // Another window in front, ours with the widgets too: nothing of it is recorded, and time stands still.
                if (!visible && !paused) paused = now;
                else if (visible && paused) { hear(false); epoch += now - paused; paused = 0; }
            }
            if (paused) { hear(false); collect(false); Sleep(30); continue; }

            if (const auto look = screen->look(4); look == Screen::Look::lost) {
                if (++broken > 40) return recorded;
                Sleep(100);
            } else broken = 0;
            hear(true);
            const int64_t due = (clockNow() - epoch) * frames_per_second / second;
            if (due - frame > frames_per_second) epoch += timeOf(due - frame); // It stood for over a second: that time is left out.
            else for (; frame <= due && screen->ready() && writer; ++frame) { // Late frames repeat the picture: the clip keeps time.
                const auto picture = screen->frame();
                if (!picture) { // All are with the encoder still: this one is skipped.
                    if (++missed > 5 * frames_per_second) return recorded;
                    continue;
                }
                missed = 0;
                if (!writer->write(picture.Get(), timeOf(frame) - timeOf(piece_frame), frame_length)) return recorded;
                recorded = true;
                state_ = State::recording;
            }
            const int64_t length = timeOf(frame) - timeOf(piece_frame);
            if (!next.valid() && length >= piece_length / 2) next = std::async(std::launch::async, prepare);
            if (length >= piece_length) cut();
            collect(false);
            const int64_t left = epoch + timeOf(frame) - clockNow();
            if (left <= 0) continue;
            LARGE_INTEGER wait{};
            wait.QuadPart = -left;
            if (timer && SetWaitableTimer(timer, &wait, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, 100);
            else Sleep(static_cast<DWORD>(left / 10000));
        }
        return true;
    }

    const HWND window_;
    std::atomic<State> state_{State::starting};
    std::atomic<bool> stop_{false};
    mutable std::mutex mutex_;
    std::string trouble_;
    std::condition_variable changed_;
    bool asked_ = false; // save() waits for the pieces.
    std::vector<clip_encoder::Piece> given_;
    std::vector<int16_t> given_sound_;
    std::thread thread_; // Last: it uses the rest.
};

} // namespace

Support support() {
    const MediaFoundation media;
    return SUCCEEDED(media.media) && clip_encoder::hardwareEncoder() ? Support::ready : Support::no_encoder;
}

std::shared_ptr<Recorder> start(const Target& target) {
    if (!target.window) return nullptr;
    return std::make_shared<DuplicationRecorder>(target.window);
}

} // namespace clip_recorder
