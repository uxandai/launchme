#include "clip_encoder_windows.hpp"

#include <codecapi.h>
#include <mferror.h>
#include <shlwapi.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace clip_encoder {
namespace {

constexpr DWORD video_stream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
constexpr DWORD all_streams = static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS);

ComPtr<IMFMediaType> videoType(const GUID& subtype, const Format& format) {
    ComPtr<IMFMediaType> type;
    if (FAILED(MFCreateMediaType(type.GetAddressOf()))) return {};
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    type->SetGUID(MF_MT_SUBTYPE, subtype);
    type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    type->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
    type->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
    type->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
    type->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
    MFSetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, format.width, format.height);
    MFSetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, format.fps, 1);
    MFSetAttributeRatio(type.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    return type;
}

ComPtr<IMFMediaType> soundType(bool encoded) {
    ComPtr<IMFMediaType> type;
    if (FAILED(MFCreateMediaType(type.GetAddressOf()))) return {};
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    type->SetGUID(MF_MT_SUBTYPE, encoded ? MFAudioFormat_AAC : MFAudioFormat_PCM);
    type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, sound_rate);
    type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, sound_channels);
    if (encoded) type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000); // 192 kbit/s.
    else {
        type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, sound_channels * 2);
        type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, sound_rate * sound_channels * 2);
    }
    return type;
}

ComPtr<IMFSample> soundSample(std::span<const int16_t> sound, int64_t time) {
    const auto bytes = static_cast<DWORD>(sound.size_bytes());
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMFSample> sample;
    BYTE* data = nullptr;
    if (FAILED(MFCreateMemoryBuffer(bytes, buffer.GetAddressOf())) || FAILED(buffer->Lock(&data, nullptr, nullptr))) return {};
    std::memcpy(data, sound.data(), bytes);
    buffer->Unlock();
    if (FAILED(buffer->SetCurrentLength(bytes)) || FAILED(MFCreateSample(sample.GetAddressOf())) || FAILED(sample->AddBuffer(buffer.Get()))) return {};
    sample->SetSampleTime(time);
    sample->SetSampleDuration(static_cast<LONGLONG>(sound.size() / sound_channels) * second / sound_rate);
    return sample;
}

ComPtr<IMFSourceReader> openPiece(IStream* file, Trouble& trouble) {
    LARGE_INTEGER start{};
    ComPtr<IMFByteStream> bytes;
    ComPtr<IMFAttributes> about;
    ComPtr<IMFSourceReader> reader;
    if (FAILED(file->Seek(start, STREAM_SEEK_SET, nullptr)) || FAILED(MFCreateMFByteStreamOnStream(file, bytes.GetAddressOf()))) return {};
    if (SUCCEEDED(bytes.As(&about))) about->SetString(MF_BYTESTREAM_CONTENT_TYPE, L"video/mp4"); // It has no name to tell by.
    if (!trouble.ok(MFCreateSourceReaderFromByteStream(bytes.Get(), nullptr, reader.GetAddressOf()), "MFCreateSourceReaderFromByteStream")) return {};
    reader->SetStreamSelection(all_streams, FALSE);
    reader->SetStreamSelection(video_stream, TRUE);
    return reader;
}

} // namespace

bool hardwareEncoder() {
    MFT_REGISTER_TYPE_INFO wanted{MFMediaType_Video, MFVideoFormat_H264};
    IMFActivate** found = nullptr;
    UINT32 count = 0;
    if (FAILED(MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER, nullptr, &wanted, &found, &count))) return false;
    for (UINT32 i = 0; i < count; ++i) found[i]->Release();
    CoTaskMemFree(found);
    return count > 0;
}

ComPtr<IMFMediaType> frameType(const Format& format) { return videoType(MFVideoFormat_NV12, format); }

bool Trouble::ok(HRESULT result, const char* call) {
    if (SUCCEEDED(result)) return true;
    char code[16];
    std::snprintf(code, sizeof code, " 0x%08lX", static_cast<unsigned long>(result));
    text = std::string(call) + code;
    return false;
}

std::unique_ptr<Writer> Writer::open(const Format& format, IMFDXGIDeviceManager* device, Trouble& trouble) {
    auto made = std::make_unique<Writer>();
    ComPtr<IMFByteStream> bytes;
    ComPtr<IMFAttributes> options, coding;
    made->file_.Attach(SHCreateMemStream(nullptr, 0)); // The MP4 writer refuses CreateStreamOnHGlobal's (E_INVALIDARG).
    if (!trouble.ok(made->file_ ? S_OK : E_OUTOFMEMORY, "SHCreateMemStream") ||
        !trouble.ok(MFCreateMFByteStreamOnStream(made->file_.Get(), bytes.GetAddressOf()), "MFCreateMFByteStreamOnStream") ||
        !trouble.ok(MFCreateAttributes(options.GetAddressOf(), 5), "MFCreateAttributes")) return nullptr;
    options->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
    options->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    options->SetUINT32(MF_LOW_LATENCY, TRUE);
    options->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE); // The game sets the pace.
    if (device) options->SetUnknown(MF_SINK_WRITER_D3D_MANAGER, device);
    if (!trouble.ok(MFCreateSinkWriterFromURL(nullptr, bytes.Get(), options.Get(), made->writer_.GetAddressOf()), "MFCreateSinkWriterFromURL")) return nullptr;
    const auto encoded = videoType(MFVideoFormat_H264, format), frames = frameType(format);
    if (!encoded || !frames) return nullptr;
    encoded->SetUINT32(MF_MT_AVG_BITRATE, format.bitrate);
    encoded->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_Main);
    if (!trouble.ok(made->writer_->AddStream(encoded.Get(), &made->stream_), "AddStream")) return nullptr;
    // No frames that lean on later ones: a piece ends where it is cut, and the next one follows it.
    if (SUCCEEDED(MFCreateAttributes(coding.GetAddressOf(), 2))) {
        coding->SetUINT32(CODECAPI_AVEncMPVDefaultBPictureCount, 0);
        coding->SetUINT32(CODECAPI_AVEncMPVGOPSize, format.fps * 2);
    }
    if (FAILED(made->writer_->SetInputMediaType(made->stream_, frames.Get(), coding.Get())) &&
        !trouble.ok(made->writer_->SetInputMediaType(made->stream_, frames.Get(), nullptr), "SetInputMediaType")) return nullptr;
    if (!trouble.ok(made->writer_->BeginWriting(), "BeginWriting")) return nullptr;
    return made;
}

bool Writer::write(IMFSample* frame, int64_t time, int64_t duration) {
    return SUCCEEDED(frame->SetSampleTime(time)) && SUCCEEDED(frame->SetSampleDuration(duration)) && SUCCEEDED(writer_->WriteSample(stream_, frame));
}

bool Writer::finish() {
    const bool done = SUCCEEDED(writer_->Finalize());
    writer_.Reset();
    return done;
}

bool join(const std::vector<Piece>& pieces, std::span<const int16_t> sound, const std::filesystem::path& file, Trouble& trouble) {
    if (pieces.empty()) return false;
    ComPtr<IMFAttributes> options;
    ComPtr<IMFSinkWriter> writer;
    if (FAILED(MFCreateAttributes(options.GetAddressOf(), 2))) return false;
    options->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
    options->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
    if (!trouble.ok(MFCreateSinkWriterFromURL(file.c_str(), nullptr, options.Get(), writer.GetAddressOf()), "MFCreateSinkWriterFromURL")) return false;

    DWORD pictures = 0, audio = 0;
    bool began = false;
    size_t heard = 0; // Samples of `sound` written.
    const auto soundUntil = [&](int64_t time) {
        constexpr size_t block = sound_rate / 10 * sound_channels;
        while (heard < sound.size() && static_cast<int64_t>(heard / sound_channels) * second / sound_rate <= time) {
            const auto part = sound.subspan(heard, std::min(block, sound.size() - heard));
            const auto sample = soundSample(part, static_cast<int64_t>(heard / sound_channels) * second / sound_rate);
            if (!sample || !trouble.ok(writer->WriteSample(audio, sample.Get()), "WriteSample (sound)")) return false;
            heard += part.size();
        }
        return true;
    };
    for (const auto& piece : pieces) {
        const auto reader = openPiece(piece.file.Get(), trouble);
        ComPtr<IMFMediaType> type;
        if (!reader || !trouble.ok(reader->GetNativeMediaType(video_stream, 0, type.GetAddressOf()), "GetNativeMediaType") ||
            !trouble.ok(reader->SetCurrentMediaType(video_stream, nullptr, type.Get()), "SetCurrentMediaType")) return false;
        if (!began) { // As they are: the same type in and out encodes nothing.
            if (!trouble.ok(writer->AddStream(type.Get(), &pictures), "AddStream (pictures)") || !trouble.ok(writer->SetInputMediaType(pictures, type.Get(), nullptr), "SetInputMediaType (pictures)")) return false;
            if (!sound.empty()) {
                const auto out = soundType(true), in = soundType(false);
                if (!out || !in || !trouble.ok(writer->AddStream(out.Get(), &audio), "AddStream (sound)") || !trouble.ok(writer->SetInputMediaType(audio, in.Get(), nullptr), "SetInputMediaType (sound)")) return false;
            }
            if (!trouble.ok(writer->BeginWriting(), "BeginWriting")) return false;
            began = true;
        }
        const int64_t offset = piece.start - pieces.front().start;
        for (;;) {
            DWORD flags = 0;
            LONGLONG time = 0;
            ComPtr<IMFSample> sample;
            if (!trouble.ok(reader->ReadSample(video_stream, 0, nullptr, &flags, &time, sample.GetAddressOf()), "ReadSample") || (flags & MF_SOURCE_READERF_ERROR)) return false;
            if (sample) {
                UINT64 decoded = 0;
                sample->SetSampleTime(time + offset);
                if (SUCCEEDED(sample->GetUINT64(MFSampleExtension_DecodeTimestamp, &decoded)))
                    sample->SetUINT64(MFSampleExtension_DecodeTimestamp, static_cast<UINT64>(static_cast<int64_t>(decoded) + offset));
                if (!soundUntil(time + offset) || !trouble.ok(writer->WriteSample(pictures, sample.Get()), "WriteSample (pictures)")) return false;
            }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        }
    }
    return soundUntil(pieces.back().start + pieces.back().length - pieces.front().start) && trouble.ok(writer->Finalize(), "Finalize");
}

} // namespace clip_encoder
