#include "film_writer.hpp"

#include <initializer_list>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

namespace film_writer {
namespace {
std::string words(int code) {
    char text[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(code, text, sizeof text);
    return text;
}

class FfmpegWriter final : public Writer {
public:
    ~FfmpegWriter() override {
        const bool unfinished = container_ && !finished_;
        sws_freeContext(scaler_);
        av_frame_free(&frame_);
        av_packet_free(&packet_);
        avcodec_free_context(&codec_);
        if (container_) {
            if (container_->pb) avio_closep(&container_->pb);
            avformat_free_context(container_);
        }
        if (unfinished) { std::error_code ec; std::filesystem::remove(file_, ec); }
    }
    bool open(const std::filesystem::path& file, const Format& format) {
        file_ = file; format_ = format;
        if (const int code = avformat_alloc_output_context2(&container_, nullptr, "mp4", file.string().c_str()); code < 0) return fail("mp4", code);
        // The system's own encoder first, then what the bundled FFmpeg has.
        for (const char* name : {"h264_videotoolbox", "libx264", "libopenh264"})
            if (const auto* encoder = avcodec_find_encoder_by_name(name); encoder && start(encoder)) break;
        if (!codec_) if (const auto* encoder = avcodec_find_encoder(AV_CODEC_ID_H264); !encoder || !start(encoder)) { if (trouble_.empty()) trouble_ = "no H.264 encoder"; return false; }
        stream_ = avformat_new_stream(container_, nullptr);
        if (!stream_) return fail("stream", AVERROR(ENOMEM));
        stream_->time_base = codec_->time_base;
        if (const int code = avcodec_parameters_from_context(stream_->codecpar, codec_); code < 0) return fail("parameters", code);
        if (const int code = avio_open(&container_->pb, file.string().c_str(), AVIO_FLAG_WRITE); code < 0) return fail("file", code);
        AVDictionary* options = nullptr;
        av_dict_set(&options, "movflags", "+faststart", 0); // Plays while it loads.
        const int code = avformat_write_header(container_, &options);
        av_dict_free(&options);
        if (code < 0) return fail("header", code);
        packet_ = av_packet_alloc();
        frame_ = av_frame_alloc();
        if (!packet_ || !frame_) return fail("memory", AVERROR(ENOMEM));
        frame_->format = codec_->pix_fmt; frame_->width = codec_->width; frame_->height = codec_->height;
        frame_->colorspace = AVCOL_SPC_BT709; frame_->color_range = AVCOL_RANGE_MPEG;
        if (const int made = av_frame_get_buffer(frame_, 0); made < 0) return fail("frame", made);
        scaler_ = sws_getContext(codec_->width, codec_->height, AV_PIX_FMT_BGRA, codec_->width, codec_->height, codec_->pix_fmt, SWS_BICUBIC, nullptr, nullptr, nullptr);
        if (!scaler_) return fail("scaler", AVERROR(EINVAL));
        sws_setColorspaceDetails(scaler_, sws_getCoefficients(SWS_CS_ITU709), 1, sws_getCoefficients(SWS_CS_ITU709), 0, 0, 1 << 16, 1 << 16);
        return true;
    }
    bool write(std::span<const uint8_t> pixels) override {
        if (pixels.size() != static_cast<size_t>(format_.width) * format_.height * 4) return false;
        if (const int code = av_frame_make_writable(frame_); code < 0) return fail("frame", code);
        const uint8_t* const source[] = {pixels.data()};
        const int stride[] = {static_cast<int>(format_.width) * 4};
        sws_scale(scaler_, source, stride, 0, static_cast<int>(format_.height), frame_->data, frame_->linesize);
        frame_->pts = next_++;
        return encode(frame_);
    }
    bool finish() override {
        if (!encode(nullptr)) return false;
        if (const int code = av_write_trailer(container_); code < 0) return fail("trailer", code);
        if (const int code = avio_closep(&container_->pb); code < 0) return fail("file", code);
        return finished_ = true;
    }
    std::string trouble() const override { return trouble_; }
private:
    bool fail(const char* what, int code) { trouble_ = std::string(what) + ": " + words(code); return false; }
    bool start(const AVCodec* encoder) {
        codec_ = avcodec_alloc_context3(encoder);
        if (!codec_) return false;
        codec_->width = static_cast<int>(format_.width); codec_->height = static_cast<int>(format_.height);
        codec_->time_base = {1, static_cast<int>(format_.fps)}; codec_->framerate = {static_cast<int>(format_.fps), 1};
        codec_->pix_fmt = AV_PIX_FMT_YUV420P;
        codec_->bit_rate = bitrate(format_);
        codec_->gop_size = static_cast<int>(format_.fps) * 2;
        codec_->color_range = AVCOL_RANGE_MPEG; codec_->colorspace = AVCOL_SPC_BT709;
        codec_->color_primaries = AVCOL_PRI_BT709; codec_->color_trc = AVCOL_TRC_BT709;
        if (container_->oformat->flags & AVFMT_GLOBALHEADER) codec_->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        const std::string name = encoder->name;
        if (name == "libx264") { av_opt_set(codec_->priv_data, "preset", "veryfast", 0); av_opt_set(codec_->priv_data, "profile", "high", 0); }
        if (name == "h264_videotoolbox") av_opt_set(codec_->priv_data, "allow_sw", "1", 0);
        const int code = avcodec_open2(codec_, encoder, nullptr);
        if (code >= 0) { trouble_.clear(); return true; }
        fail(encoder->name, code);
        avcodec_free_context(&codec_);
        return false;
    }
    bool encode(const AVFrame* frame) {
        if (const int code = avcodec_send_frame(codec_, frame); code < 0) return fail("encoder", code);
        for (;;) {
            const int code = avcodec_receive_packet(codec_, packet_);
            if (code == AVERROR(EAGAIN) || code == AVERROR_EOF) return true;
            if (code < 0) return fail("encoder", code);
            av_packet_rescale_ts(packet_, codec_->time_base, stream_->time_base);
            packet_->stream_index = stream_->index;
            packet_->duration = av_rescale_q(1, codec_->time_base, stream_->time_base);
            if (const int written = av_interleaved_write_frame(container_, packet_); written < 0) return fail("file", written);
        }
    }
    std::filesystem::path file_;
    Format format_;
    std::string trouble_;
    AVFormatContext* container_ = nullptr;
    AVCodecContext* codec_ = nullptr;
    AVStream* stream_ = nullptr;
    AVFrame* frame_ = nullptr;
    AVPacket* packet_ = nullptr;
    SwsContext* scaler_ = nullptr;
    int64_t next_ = 0;
    bool finished_ = false;
};
}

std::unique_ptr<Writer> open(const std::filesystem::path& file, const Format& format, std::string& trouble) {
    auto writer = std::make_unique<FfmpegWriter>();
    if (writer->open(file, format)) return writer;
    trouble = writer->trouble();
    return nullptr;
}
}
