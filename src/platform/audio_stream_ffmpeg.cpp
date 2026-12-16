// Streaming audio decoder on Linux: FFmpeg (libavformat/libavcodec/libswresample) for local
// files and HTTP(S) audio URLs with reconnect and seek support (audio_stream.hpp).
#include "audio_stream.hpp"
#include "text_encoding.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/dict.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

#include <algorithm>
#include <atomic>
#include <cstring>
#include <cwctype>
#include <filesystem>

namespace audio_stream {
namespace {

struct Close {
    void operator()(AVFormatContext* p) const { avformat_close_input(&p); }
    void operator()(AVCodecContext* p) const { avcodec_free_context(&p); }
    void operator()(SwrContext* p) const { swr_free(&p); }
    void operator()(AVPacket* p) const { av_packet_free(&p); }
    void operator()(AVFrame* p) const { av_frame_free(&p); }
};
template <class T> using Owned = std::unique_ptr<T, Close>;

bool isHttpUrl(const std::wstring& source) {
    if (source.size() < 8) return false;
    std::wstring prefix = source.substr(0, 8);
    for (auto& ch : prefix) ch = static_cast<wchar_t>(std::towlower(ch));
    return prefix.starts_with(L"http://") || prefix.starts_with(L"https://");
}

} // namespace

struct Decoder::Impl {
    Owned<AVFormatContext> input;
    Owned<AVCodecContext> decoder;
    Owned<SwrContext> resampler;
    Owned<AVPacket> packet;
    Owned<AVFrame> frame;
    int stream_index = -1;
    std::vector<uint8_t> format;
    uint32_t block_align = 0;
    uint32_t avg_bytes_per_sec = 0;
    double duration_sec = 0.0;
    double cursor_sec = 0.0;
    std::vector<uint8_t> leftover;
    bool eof = false;
    bool draining = false;
    const std::function<bool()>* cancel_cb = nullptr;

    static int interruptCheck(void* opaque) {
        const auto* self = static_cast<const Impl*>(opaque);
        return self && self->cancel_cb && *self->cancel_cb && (*self->cancel_cb)() ? 1 : 0;
    }

    void reset() {
        frame.reset();
        packet.reset();
        resampler.reset();
        decoder.reset();
        input.reset();
        stream_index = -1;
        format.clear();
        block_align = 0;
        avg_bytes_per_sec = 0;
        duration_sec = 0.0;
        cursor_sec = 0.0;
        leftover.clear();
        eof = false;
        draining = false;
        cancel_cb = nullptr;
    }
};

Decoder::Decoder() : impl_(std::make_unique<Impl>()) {}
Decoder::~Decoder() = default;

bool Decoder::open(const std::wstring& source, const std::wstring& headers, const std::function<bool()>& cancelled) {
    close();
    av_log_set_level(AV_LOG_ERROR);
    if (source.empty() || (cancelled && cancelled())) return false;

    const bool http = isHttpUrl(source);
    if (!http) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(source, ec)) return false;
    }

    AVFormatContext* opened = avformat_alloc_context();
    if (!opened) return false;
    impl_->cancel_cb = &cancelled;
    opened->interrupt_callback.callback = &Impl::interruptCheck;
    opened->interrupt_callback.opaque = impl_.get();

    AVDictionary* opts = nullptr;
    if (http) {
        av_dict_set(&opts, "reconnect", "1", 0);
        av_dict_set(&opts, "reconnect_streamed", "1", 0);
        av_dict_set(&opts, "reconnect_delay_max", "5", 0);
        av_dict_set(&opts, "rw_timeout", "15000000", 0);
        if (!headers.empty()) {
            const auto h8 = text_encoding::utf8(headers);
            av_dict_set(&opts, "headers", h8.c_str(), 0);
        }
    }
    const auto url = text_encoding::utf8(source);
    const int rc = avformat_open_input(&opened, url.c_str(), nullptr, &opts);
    av_dict_free(&opts);
    impl_->cancel_cb = nullptr;
    if (rc < 0 || !opened) {
        if (opened) avformat_free_context(opened);
        return false;
    }
    Owned<AVFormatContext> input(opened);
    impl_->cancel_cb = &cancelled;
    const int info_rc = avformat_find_stream_info(input.get(), nullptr);
    impl_->cancel_cb = nullptr;
    if (info_rc < 0 || (cancelled && cancelled())) return false;

    const AVCodec* codec = nullptr;
    const int index = av_find_best_stream(input.get(), AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (index < 0 || !codec) return false;

    Owned<AVCodecContext> decoder(avcodec_alloc_context3(codec));
    if (!decoder || avcodec_parameters_to_context(decoder.get(), input->streams[index]->codecpar) < 0 ||
        avcodec_open2(decoder.get(), codec, nullptr) < 0)
        return false;

    const int rate = decoder->sample_rate;
    const int channels = decoder->ch_layout.nb_channels;
    if (rate <= 0 || channels <= 0 || channels > 8) return false;

    AVChannelLayout layout{};
    av_channel_layout_default(&layout, channels);
    SwrContext* converter = nullptr;
    if (swr_alloc_set_opts2(&converter, &layout, AV_SAMPLE_FMT_S16, rate,
                            &decoder->ch_layout, decoder->sample_fmt, rate, 0, nullptr) < 0)
        return false;
    Owned<SwrContext> resampler(converter);
    if (swr_init(resampler.get()) < 0) return false;

    Owned<AVPacket> packet(av_packet_alloc());
    Owned<AVFrame> frame(av_frame_alloc());
    if (!packet || !frame) return false;

    WAVEFORMATEX wave{};
    wave.wFormatTag = WAVE_FORMAT_PCM;
    wave.nChannels = static_cast<uint16_t>(channels);
    wave.nSamplesPerSec = static_cast<uint32_t>(rate);
    wave.wBitsPerSample = 16;
    wave.nBlockAlign = static_cast<uint16_t>(channels * 2);
    wave.nAvgBytesPerSec = wave.nSamplesPerSec * wave.nBlockAlign;

    impl_->format.resize(sizeof(WAVEFORMATEX));
    std::memcpy(impl_->format.data(), &wave, sizeof(WAVEFORMATEX));
    impl_->block_align = wave.nBlockAlign;
    impl_->avg_bytes_per_sec = wave.nAvgBytesPerSec;
    if (input->duration > 0 && input->duration != AV_NOPTS_VALUE)
        impl_->duration_sec = static_cast<double>(input->duration) / static_cast<double>(AV_TIME_BASE);
    else if (input->streams[index]->duration > 0 && input->streams[index]->duration != AV_NOPTS_VALUE)
        impl_->duration_sec = static_cast<double>(input->streams[index]->duration) * av_q2d(input->streams[index]->time_base);

    impl_->input = std::move(input);
    impl_->decoder = std::move(decoder);
    impl_->resampler = std::move(resampler);
    impl_->packet = std::move(packet);
    impl_->frame = std::move(frame);
    impl_->stream_index = index;
    impl_->cursor_sec = 0.0;
    impl_->eof = false;
    impl_->draining = false;
    return true;
}

void Decoder::close() {
    if (impl_) impl_->reset();
}

bool Decoder::isOpen() const {
    return impl_ && impl_->input && impl_->decoder;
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
    const AVRational tb = impl_->input->streams[impl_->stream_index]->time_base;
    const int64_t target = tb.num > 0 && tb.den > 0 ? static_cast<int64_t>(clamped / av_q2d(tb)) : static_cast<int64_t>(clamped * AV_TIME_BASE);
    const int stream = tb.num > 0 && tb.den > 0 ? impl_->stream_index : -1;
    if (av_seek_frame(impl_->input.get(), stream, target, AVSEEK_FLAG_BACKWARD) < 0) return false;
    avcodec_flush_buffers(impl_->decoder.get());
    impl_->leftover.clear();
    impl_->cursor_sec = clamped;
    impl_->eof = false;
    impl_->draining = false;
    return true;
}

ReadStatus Decoder::readChunk(Chunk& out, size_t target_bytes, const std::function<bool()>& cancelled) {
    out = {};
    if (!isOpen() || !impl_->block_align || !impl_->avg_bytes_per_sec) return ReadStatus::error;
    if (cancelled && cancelled()) return ReadStatus::cancelled;

    impl_->cancel_cb = &cancelled;
    struct ClearCb { Impl* i; ~ClearCb() { i->cancel_cb = nullptr; } } clear_cb{impl_.get()};

    const size_t min_chunk = std::max<size_t>(impl_->block_align, target_bytes - (target_bytes % impl_->block_align));
    out.start_seconds = impl_->cursor_sec;

    auto takeFromLeftover = [&] {
        if (impl_->leftover.empty() || out.pcm.size() >= min_chunk) return;
        const size_t need = min_chunk - out.pcm.size();
        const size_t take = std::min(impl_->leftover.size(), need);
        const size_t aligned = take - (take % impl_->block_align);
        if (aligned > 0) {
            out.pcm.insert(out.pcm.end(), impl_->leftover.begin(), impl_->leftover.begin() + static_cast<ptrdiff_t>(aligned));
            impl_->leftover.erase(impl_->leftover.begin(), impl_->leftover.begin() + static_cast<ptrdiff_t>(aligned));
        }
    };
    takeFromLeftover();

    auto appendConverted = [&](const AVFrame* src) -> bool {
        const int in_samples = src ? src->nb_samples : 0;
        const int room = swr_get_out_samples(impl_->resampler.get(), in_samples);
        if (room <= 0) return true;
        std::vector<uint8_t> tmp(static_cast<size_t>(room) * impl_->block_align);
        uint8_t* ptr = tmp.data();
        const int done = swr_convert(impl_->resampler.get(), &ptr, room,
                                     src ? const_cast<const uint8_t**>(src->extended_data) : nullptr, in_samples);
        if (done < 0) return false;
        const size_t bytes = static_cast<size_t>(done) * impl_->block_align;
        if (bytes == 0) return true;
        if (out.pcm.empty() && src && src->best_effort_timestamp != AV_NOPTS_VALUE) {
            const double ts = static_cast<double>(src->best_effort_timestamp) *
                              av_q2d(impl_->input->streams[impl_->stream_index]->time_base);
            if (ts >= 0.0) { out.start_seconds = ts; impl_->cursor_sec = ts; }
        }
        const size_t need = min_chunk - std::min(min_chunk, out.pcm.size());
        const size_t take = std::min(bytes, need);
        out.pcm.insert(out.pcm.end(), tmp.data(), tmp.data() + take);
        if (bytes > take) impl_->leftover.insert(impl_->leftover.end(), tmp.data() + take, tmp.data() + bytes);
        return true;
    };

    while (out.pcm.size() < min_chunk && !impl_->eof) {
        if (cancelled && cancelled()) return ReadStatus::cancelled;
        for (;;) {
            const int got = avcodec_receive_frame(impl_->decoder.get(), impl_->frame.get());
            if (got == AVERROR(EAGAIN)) break;
            if (got == AVERROR_EOF) {
                if (!appendConverted(nullptr)) return ReadStatus::error;
                impl_->eof = true;
                break;
            }
            if (got < 0) return ReadStatus::error;
            const bool ok = appendConverted(impl_->frame.get());
            av_frame_unref(impl_->frame.get());
            if (!ok) return ReadStatus::error;
            if (out.pcm.size() >= min_chunk) break;
        }
        if (out.pcm.size() >= min_chunk || impl_->eof) break;

        if (!impl_->draining) {
            const int rd = av_read_frame(impl_->input.get(), impl_->packet.get());
            if (rd == AVERROR_EOF) {
                impl_->draining = true;
                avcodec_send_packet(impl_->decoder.get(), nullptr);
                continue;
            }
            if (rd < 0) return cancelled && cancelled() ? ReadStatus::cancelled : ReadStatus::error;
            if (impl_->packet->stream_index != impl_->stream_index) {
                av_packet_unref(impl_->packet.get());
                continue;
            }
            const int sent = avcodec_send_packet(impl_->decoder.get(), impl_->packet.get());
            av_packet_unref(impl_->packet.get());
            if (sent < 0 && sent != AVERROR_INVALIDDATA) return ReadStatus::error;
        }
    }

    if (!out.pcm.empty()) {
        out.duration_seconds = static_cast<double>(out.pcm.size()) / static_cast<double>(impl_->avg_bytes_per_sec);
        impl_->cursor_sec = out.start_seconds + out.duration_seconds;
    }
    return impl_->eof && impl_->leftover.empty() ? ReadStatus::eof : ReadStatus::ok;
}

} // namespace audio_stream
