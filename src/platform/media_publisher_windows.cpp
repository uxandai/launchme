// Windows SMTC publisher (ISystemMediaTransportControlsInterop + WinRT SystemMediaTransportControls).
#include "media_publisher.hpp"

#include <Windows.h>
#include <systemmediatransportcontrolsinterop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <wrl/client.h>

#include <filesystem>

namespace media_publisher {

struct Publisher::Impl {
    winrt::Windows::Media::SystemMediaTransportControls smtc{nullptr};
    winrt::event_token button_token{};
    CommandCallback callback;
    std::filesystem::path last_cover;

    void teardown() {
        if (smtc) {
            try {
                if (button_token.value) smtc.ButtonPressed(button_token);
                smtc.IsEnabled(false);
            } catch (...) {}
            smtc = nullptr;
        }
        button_token = {};
        last_cover.clear();
    }
};

Publisher::Publisher() : impl_(std::make_unique<Impl>()) {}
Publisher::~Publisher() { stop(); }

bool Publisher::start(void* native_window, CommandCallback on_command) {
    stop();
    if (!native_window) return false;
    impl_->callback = std::move(on_command);
    try {
        auto interop = winrt::get_activation_factory<winrt::Windows::Media::SystemMediaTransportControls,
                                                     ISystemMediaTransportControlsInterop>();
        if (!interop) return false;
        winrt::Windows::Media::SystemMediaTransportControls smtc{nullptr};
        const HRESULT hr = interop->GetForWindow(
            static_cast<HWND>(native_window),
            winrt::guid_of<winrt::Windows::Media::SystemMediaTransportControls>(),
            winrt::put_abi(smtc));
        if (FAILED(hr) || !smtc) return false;

        impl_->smtc = smtc;
        impl_->smtc.IsEnabled(false);
        impl_->smtc.IsPlayEnabled(true);
        impl_->smtc.IsPauseEnabled(true);
        impl_->smtc.IsStopEnabled(true);
        impl_->button_token = impl_->smtc.ButtonPressed(
            [cb = impl_->callback](const winrt::Windows::Media::SystemMediaTransportControls&,
                                   const winrt::Windows::Media::SystemMediaTransportControlsButtonPressedEventArgs& args) {
                if (!cb) return;
                using Btn = winrt::Windows::Media::SystemMediaTransportControlsButton;
                switch (args.Button()) {
                case Btn::Play:
                case Btn::Pause:
                case Btn::Stop:
                    cb(media_session::Command::play_pause);
                    break;
                case Btn::Next:
                    cb(media_session::Command::next);
                    break;
                case Btn::Previous:
                    cb(media_session::Command::previous);
                    break;
                default:
                    break;
                }
            });
        return true;
    } catch (...) {
        impl_->teardown();
        return false;
    }
}

void Publisher::update(const Metadata& meta) {
    if (!impl_ || !impl_->smtc) return;
    try {
        if (!meta.active) {
            impl_->smtc.PlaybackStatus(winrt::Windows::Media::MediaPlaybackStatus::Stopped);
            impl_->smtc.IsEnabled(false);
            return;
        }
        impl_->smtc.IsEnabled(true);
        impl_->smtc.IsNextEnabled(meta.can_next);
        impl_->smtc.IsPreviousEnabled(meta.can_previous);
        impl_->smtc.PlaybackStatus(meta.playing
                                       ? winrt::Windows::Media::MediaPlaybackStatus::Playing
                                       : winrt::Windows::Media::MediaPlaybackStatus::Paused);
        auto updater = impl_->smtc.DisplayUpdater();
        updater.Type(winrt::Windows::Media::MediaPlaybackType::Music);
        auto props = updater.MusicProperties();
        props.Title(meta.title);
        props.AlbumTitle(meta.album);
        props.Artist(meta.artist.empty() ? meta.album : meta.artist);

        if (meta.cover_file != impl_->last_cover) {
            impl_->last_cover = meta.cover_file;
            std::error_code ec;
            if (!meta.cover_file.empty() && std::filesystem::is_regular_file(meta.cover_file, ec)) {
                auto file_op = winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(meta.cover_file.wstring());
                if (file_op.wait_for(std::chrono::milliseconds(250)) == winrt::Windows::Foundation::AsyncStatus::Completed) {
                    if (auto file = file_op.GetResults())
                        updater.Thumbnail(winrt::Windows::Storage::Streams::RandomAccessStreamReference::CreateFromFile(file));
                }
            } else {
                updater.Thumbnail(nullptr);
            }
        }
        updater.Update();
    } catch (...) {}
}

void Publisher::stop() {
    if (impl_) impl_->teardown();
}

} // namespace media_publisher
