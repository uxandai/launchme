#pragma once

#ifdef _WIN32 // Kept for the callers that rely on them; Audio itself needs no platform types.
#include <Windows.h>
#include <xaudio2.h>
#include <wrl/client.h>
#endif

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <vector>
#include "flac.hpp"
#include "jingles.hpp"
#include "key_sound.hpp"
#include "navigation_sound.hpp"

// The platform half (audio_output.hpp): XAudio2 on Windows, SDL3 audio streams elsewhere.
namespace audio_output { class Engine; class Voice; }

// open, back, start: UI SFX's cues beside its focus one (navigation), played whole; empty with the
// synthesized sound. set_achievement: the chosen set's own achievement sound, when it has one.
enum class SoundCue { navigation, toast, boot, music, achievement, open, back, start, set_achievement };

inline int soundCueSlot(SoundCue cue) {
    switch (cue) {
    case SoundCue::navigation: return 0;
    case SoundCue::toast: return 1;
    case SoundCue::boot: return 2;
    default: return -1;
    }
}

class Audio {
    friend class LauncherUiTest;
public:
    Audio();
    ~Audio();
    // Dźwięki interfejsu: a set chosen (not Brak), not muted and above 0%; which of its moments play; its volume.
    struct UiSounds { bool on = true, moves = true, menus = true, launch = true, keys = true, jingles = true; float volume = 1; };
    void setUiSounds(UiSounds sounds) { ui_ = sounds; }
    // preview: a choice in Ustawienia, heard in the desktop window too and with moves switched off.
    // Its pitch and volume follow navigation_sound.hpp: the focused element's weight, held directions, runs.
    void navigate(bool preview = false);
    void edge(); // The end of a list or grid: the move's sound, low; once per press.
    void setFocusWeight(std::function<navigation_sound::Weight()> weight) { focus_weight_ = std::move(weight); }
    // A direction key or the pad's direction goes down / up (any id but 0).
    void holdDirection(int id) { run_.hold(id); }
    void releaseDirection(int id) { run_.release(id); }
    void releaseDirections() { run_.releaseAll(); }
    void key(key_sound::Key key); // A key of the on-screen keyboard.
    void jingle(jingles::Tune tune); // The start, the exit; the logo's with the logo itself.
    void toast();
    void achievement(); // An achievement unlocked over a game: the older sound (assets/achievement.mp3), at half volume.
    bool setAchievement(); // The chosen sound set's; false: it has none.
    void achievement(jingles::Tune tune); // Launchme's own; both have a choice of their own, whatever the interface's sounds.
    void prepareBoot() { boot_pending_ = true; }
    void boot();
    void skipBoot() { boot_pending_ = false; } // The desktop window starts silently: music is not left waiting.
    // The desktop window: no menu music and no navigation cues (toasts and the launch keep theirs).
    void setDesktop(bool desktop);
    void launch();
    // Opening a context menu, drawer or quick menu: the pack's open cue, else the navigation one.
    void context();
    void drawer();
    void quick();
    // Back (Esc, B): the pack's back cue, at most one per 90 ms (Back repeated to leave several levels).
    void back();
    void setCue(SoundCue cue, AudioClip clip);
    void setMusic(AudioClip clip);
    void clearMusic();
    void cancelPendingMusic() { pending_music_ = {}; }
    void stopMusic();
    void resumeMusic();
    void setMusicLevel(float volume);
    // A game video plays: music fades out and back, apart from stopMusic/resumeMusic (games).
    void duckMusic(bool ducked);
    // Game music mode: Launchme's own background music is always silent while enabled.
    void suppressMusic(bool suppressed);
    bool musicSuppressed() const { return music_suppressed_; }
    // Focused game's soundtrack (src/app/game_music.cpp): plays on a dedicated voice with smooth
    // crossfade and fade-out, paused while a game runs and ducked under the companion's voice.
    void setGameMusic(AudioClip clip);
    void clearGameMusic(bool immediate = false);
    void cancelPendingGameMusic() { pending_game_music_ = {}; }
    void setGameMusicLevel(float volume);
    void pauseGameMusic(bool paused);
    bool gameMusicPaused() const { return game_music_focus_paused_; }
    bool gameMusicActive() const { return game_music_voice_ != nullptr && !game_music_clearing_; }
    // Real-time 20-band spectrum (0..1 per band) of the currently playing game soundtrack, sampled
    // around the voice's live playback position. Returns false when no game music is audible.
    bool gameMusicSpectrum(std::array<float, 20>& bands) const;
    // Dedicated streaming soundtrack player (src/app/music_player.cpp): works in both TV and
    // Desktop modes, independent of AppSettings::game_music. Higher priority than menu and game
    // background music (neither plays on top of it), ducked under the companion's voice.
    bool beginSoundtrack(const std::vector<uint8_t>& format, double start_seconds = 0.0);
    bool pushSoundtrackChunk(std::vector<uint8_t> pcm, double start_seconds, bool last = false);
    void stopSoundtrack(bool immediate = false);
    void setSoundtrackUserPaused(bool paused);
    void setSoundtrackSystemPaused(bool paused);
    void setSoundtrackLevel(float volume);
    bool soundtrackActive() const { return soundtrack_voice_ != nullptr && !soundtrack_clearing_; }
    bool soundtrackPlaying() const { return soundtrackActive() && !soundtrack_user_paused_ && !soundtrack_system_paused_; }
    bool soundtrackUserPaused() const { return soundtrack_user_paused_; }
    bool soundtrackSystemPaused() const { return soundtrack_system_paused_; }
    bool soundtrackHoldsFloor() const { return soundtrack_voice_ != nullptr && !soundtrack_clearing_; }
    uint32_t soundtrackQueuedChunks() const;
    double soundtrackPosition() const;
    double soundtrackBufferedPosition() const;
    bool soundtrackLastPushed() const { return soundtrack_last_pushed_; }
    bool soundtrackFinished() const;
    bool soundtrackSpectrum(std::array<float, 20>& bands) const;
    // Returns the live spectrum of whichever music source is audible (soundtrack player first,
    // then focused game's background soundtrack).
    bool activeMusicSpectrum(std::array<float, 20>& bands) const;
    void muteUiForVideo(bool muted) { ui_video_muted_ = muted; }
    bool uiMutedForVideo() const { return ui_video_muted_; }
    void update(float seconds);
    // Her voice (src/app/companion_voice.cpp): 16-bit PCM clips queued back to back on one source
    // voice; the menu music dips while she speaks. voiceLevel(): her loudness right now, 0–1;
    // speakingSpeaker(): the companion index of the clip currently playing (-1 when unspecified).
    void speak(AudioClip clip, int speaker = -1);
    void stopSpeaking();
    bool speaking() const;
    float voiceLevel() const;
    int speakingSpeaker() const;
    // After sleep or a change of audio devices: rebuild the engine if its output is gone.
    void recover();

private:
    struct Playing {
        // Declared before `voice`, so it is destroyed after it: the voice's destructor (DestroyVoice)
        // waits for the audio thread, which reads these samples until then.
        std::vector<uint8_t> samples;
        std::unique_ptr<audio_output::Voice> voice;
        bool startup_boot = false;
    };
    void play(bool confirm, navigation_sound::Tone tone = {});
    // pitch: how much faster (and higher) than recorded.
    Playing* playClip(const AudioClip& clip, float volume, float pitch = 1);
    bool movesHeard() const { return ui_.on && !desktop_ && ui_.moves && !ui_video_muted_; }
    void playMove(navigation_sound::Tone tone);
    navigation_sound::Run run_;
    unsigned key_turn_ = 0;
    std::function<navigation_sound::Weight()> focus_weight_; // Of the element the focus is on now.
    bool musicBlocked() const;
    void startMusic(AudioClip clip);
    void startGameMusic(AudioClip clip);
    // The engine and its output. No output device at start (a TV that is off) or a lost device
    // (XAudio2's critical error) is not silence for the rest of the run: update() tries again.
    bool createEngine();
    void releaseEngine();
    uint64_t next_engine_attempt_ = 0;
    std::unique_ptr<audio_output::Engine> engine_;
    std::vector<std::unique_ptr<Playing>> playing_;
    AudioClip navigation_clip_;
    AudioClip toast_clip_;
    AudioClip open_clip_, back_clip_, start_clip_; // UI SFX (Minimal).
    float navigation_volume_ = 0.28f, toast_volume_ = 0.28f; // A whole short file plays louder than a shaped excerpt.
    UiSounds ui_;
    uint64_t last_back_ = 0;
    AudioClip boot_clip_;
    AudioClip achievement_clip_, set_achievement_clip_;
    AudioClip music_clip_;
    AudioClip pending_music_;
    std::unique_ptr<audio_output::Voice> music_voice_;
    bool music_running_ = false;
    bool music_paused_ = false;
    bool music_ducked_ = false;
    bool music_suppressed_ = false;
    bool ui_video_muted_ = false;
    bool desktop_ = false;
    float musicTarget() const { return music_paused_ || music_ducked_ || desktop_ || music_suppressed_ || soundtrackHoldsFloor() ? 0.0f : preferred_music_volume_ * (speech_ducked_ ? 0.3f : 1.0f); }
    bool soundtrackBlocksOthers() const { return soundtrack_voice_ && (!soundtrack_clearing_ || soundtrack_volume_ > 0.0005f); }
    bool gameBlocksTheme() const { return soundtrackBlocksOthers() || (game_music_voice_ && (game_music_volume_ > 0.0005f || game_music_target_ > 0.0f)); }
    bool themeBlocksGame() const { return soundtrackBlocksOthers() || (music_voice_ && music_volume_ > 0.0005f); }
    void retargetMusic();
    AudioClip game_music_clip_;
    AudioClip pending_game_music_;
    std::unique_ptr<audio_output::Voice> game_music_voice_;
    bool game_music_running_ = false;
    bool game_music_clearing_ = false;
    bool game_music_focus_paused_ = false;
    float game_music_volume_ = 0.0f;
    float game_music_target_ = 0.0f;
    float preferred_game_music_volume_ = 0.25f;
    float gameMusicTarget() const { return music_paused_ || music_ducked_ || desktop_ || game_music_focus_paused_ || game_music_clearing_ || soundtrackHoldsFloor() ? 0.0f : preferred_game_music_volume_ * (speech_ducked_ ? 0.3f : 1.0f); }
    void retargetGameMusic();
    // Streaming soundtrack player voice: chunked 16-bit PCM buffers queued back-to-back.
    struct SoundtrackChunk {
        std::vector<uint8_t> samples;
        uint64_t first_frame = 0;
        double start_seconds = 0.0;
    };
    std::unique_ptr<audio_output::Voice> soundtrack_voice_;
    std::vector<uint8_t> soundtrack_format_;
    std::deque<SoundtrackChunk> soundtrack_chunks_;
    uint64_t soundtrack_frames_ = 0;
    double soundtrack_start_seconds_ = 0.0;
    bool soundtrack_running_ = false;
    bool soundtrack_clearing_ = false;
    bool soundtrack_user_paused_ = false;
    bool soundtrack_system_paused_ = false;
    bool soundtrack_last_pushed_ = false;
    float soundtrack_volume_ = 0.0f;
    float soundtrack_target_ = 0.0f;
    float preferred_soundtrack_volume_ = 0.55f;
    float soundtrackTarget() const {
        return soundtrack_user_paused_ || soundtrack_system_paused_ || soundtrack_clearing_
                   ? 0.0f
                   : preferred_soundtrack_volume_ * (speech_ducked_ ? 0.3f : 1.0f);
    }
    void retargetSoundtrack();
    // Her voice: the clips still queued, each with the index of its first frame in the voice's stream.
    struct Speech { std::vector<uint8_t> samples; uint64_t first = 0; int speaker = -1; };
    std::unique_ptr<audio_output::Voice> speech_voice_;
    std::vector<uint8_t> speech_format_;
    std::deque<Speech> speech_;
    uint64_t speech_frames_ = 0;
    bool speech_ducked_ = false;
    bool boot_pending_ = false;
    float music_volume_ = 0;
    float music_target_ = 0.075f;
    float preferred_music_volume_ = 0.075f;
};
