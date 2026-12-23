#include "audio.hpp"
#include "audio_output.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

Audio::Audio() { createEngine(); }

Audio::~Audio() { releaseEngine(); }

bool Audio::createEngine() {
    next_engine_attempt_ = GetTickCount64() + 10000;
    engine_ = audio_output::Engine::create();
    return engine_ != nullptr;
}

void Audio::releaseEngine() {
    speech_voice_.reset();
    speech_.clear(); speech_format_.clear(); speech_frames_ = 0; speech_ducked_ = false;
    soundtrack_voice_.reset();
    soundtrack_chunks_.clear(); soundtrack_format_.clear(); soundtrack_frames_ = 0;
    soundtrack_running_ = false; soundtrack_clearing_ = false; soundtrack_last_pushed_ = false;
    soundtrack_volume_ = 0; soundtrack_target_ = 0;
    game_music_voice_.reset(); game_music_running_ = false; game_music_volume_ = 0;
    music_voice_.reset(); music_running_ = false; music_volume_ = 0;
    playing_.clear();
    engine_.reset(); // Voices first, then the output.
}

void Audio::recover() {
    if (engine_ && !engine_->failed()) return;
    releaseEngine();
    if (!createEngine()) return;
    if (!game_music_clip_.samples.empty() && !game_music_clearing_) { auto clip = game_music_clip_; startGameMusic(std::move(clip)); }
    if (!music_clip_.samples.empty()) { auto clip = music_clip_; startMusic(std::move(clip)); } // The theme plays on.
}

void Audio::navigate(bool preview) {
    if (preview) { if (ui_.on) playMove(navigation_sound::main_tone); return; }
    if (!movesHeard()) return; // The desktop window moves silently, like other desktop applications.
    playMove(run_.step(focus_weight_ ? focus_weight_() : navigation_sound::Weight::main, GetTickCount64()));
}
void Audio::edge() {
    if (!movesHeard()) return;
    if (const auto tone = run_.edge(GetTickCount64())) playMove(*tone);
}
void Audio::playMove(navigation_sound::Tone tone) {
    if (!navigation_clip_.samples.empty()) playClip(navigation_clip_, navigation_volume_ * ui_.volume * tone.volume, tone.pitch);
    else play(false, tone);
}
void Audio::setDesktop(bool desktop) {
    if (desktop_ == desktop) return;
    desktop_ = desktop;
    retargetMusic(); // Fades out (or back in) as a game's start would.
}
void Audio::key(key_sound::Key key) {
    if (!engine_ || desktop_ || !ui_.on || !ui_.keys || ui_video_muted_) return;
    const auto pcm = key_sound::samples(key, key_turn_++);
    AudioClip clip;
    const WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, key_sound::rate, key_sound::rate * 2, 2, 16, 0};
    clip.format.assign(reinterpret_cast<const uint8_t*>(&format), reinterpret_cast<const uint8_t*>(&format) + sizeof(format));
    clip.samples.assign(reinterpret_cast<const uint8_t*>(pcm.data()), reinterpret_cast<const uint8_t*>(pcm.data() + pcm.size()));
    playClip(clip, ui_.volume);
}
namespace {
AudioClip tuneClip(jingles::Tune tune) {
    const auto pcm = jingles::samples(tune);
    AudioClip clip;
    const WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, jingles::rate, jingles::rate * 2, 2, 16, 0};
    clip.format.assign(reinterpret_cast<const uint8_t*>(&format), reinterpret_cast<const uint8_t*>(&format) + sizeof(format));
    clip.samples.assign(reinterpret_cast<const uint8_t*>(pcm.data()), reinterpret_cast<const uint8_t*>(pcm.data() + pcm.size()));
    return clip;
}
}
void Audio::jingle(jingles::Tune tune) {
    if (!engine_ || desktop_ || !ui_.on || (!ui_.jingles && tune != jingles::Tune::logo)) return;
    playClip(tuneClip(tune), 0.85f * ui_.volume);
}
void Audio::toast() {
    if (ui_.on && !ui_video_muted_ && !toast_clip_.samples.empty()) playClip(toast_clip_, toast_volume_ * ui_.volume);
}
void Audio::achievement() {
    if (!achievement_clip_.samples.empty()) playClip(achievement_clip_, 0.5f);
}
bool Audio::setAchievement() {
    if (set_achievement_clip_.samples.empty()) return false;
    playClip(set_achievement_clip_, 0.5f);
    return true;
}
void Audio::achievement(jingles::Tune tune) {
    if (engine_) playClip(tuneClip(tune), 0.85f);
}
void Audio::boot() {
    if (auto* sound = playClip(boot_clip_, 0.5f)) sound->startup_boot = boot_pending_;
    boot_pending_ = false; // Missing/disabled/failed boot must not leave music waiting forever.
}
void Audio::launch() {
    run_.drop();
    if (!ui_.on || !ui_.launch) return;
    if (!start_clip_.samples.empty()) playClip(start_clip_, 0.5f * ui_.volume);
    else play(true);
}
void Audio::context() {
    run_.drop();
    if (desktop_ || !ui_.on || !ui_.menus || ui_video_muted_) return;
    if (!open_clip_.samples.empty()) playClip(open_clip_, 0.5f * ui_.volume);
    else navigate(true); // The move's sound, though moves themselves are switched off.
}
void Audio::drawer() { context(); }
void Audio::quick() { context(); }
void Audio::back() {
    run_.drop();
    if (desktop_ || !ui_.on || !ui_.menus || ui_video_muted_ || back_clip_.samples.empty()) return;
    const auto now = GetTickCount64();
    if (now - last_back_ < 90) return;
    last_back_ = now;
    playClip(back_clip_, 0.45f * ui_.volume);
}

void Audio::setCue(SoundCue cue, AudioClip clip) {
    if (cue == SoundCue::music) { setMusic(std::move(clip)); return; }
    if (cue == SoundCue::achievement || cue == SoundCue::set_achievement) { // Played whole, as it is.
        (cue == SoundCue::achievement ? achievement_clip_ : set_achievement_clip_) = clip.samples.empty() || clip.format.size() < sizeof(WAVEFORMATEX) ? AudioClip{} : std::move(clip);
        return;
    }
    if (cue == SoundCue::boot) {
        boot_clip_ = clip.samples.empty() || clip.format.size() < sizeof(WAVEFORMATEX) ? AudioClip{} : std::move(clip);
        return;
    }
    if (cue == SoundCue::open || cue == SoundCue::back || cue == SoundCue::start) { // Played whole; empty clears.
        auto& slot = cue == SoundCue::open ? open_clip_ : cue == SoundCue::back ? back_clip_ : start_clip_;
        slot = clip.samples.empty() || clip.format.size() < sizeof(WAVEFORMATEX) ? AudioClip{} : std::move(clip);
        return;
    }
    if (clip.samples.empty() || clip.format.size() < sizeof(WAVEFORMATEX)) { // None chosen: the synthesized tone, or silence.
        (cue == SoundCue::toast ? toast_clip_ : navigation_clip_) = {};
        return;
    }
    const auto* format = reinterpret_cast<const WAVEFORMATEX*>(clip.format.data());
    if (!format->nBlockAlign || !format->nAvgBytesPerSec) return;
    // A UI cue made for it (UI SFX: under half a second) plays whole, near the synthesized tone's level.
    const bool whole = clip.samples.size() <= static_cast<size_t>(format->nAvgBytesPerSec * 0.6f);
    if (!whole) {
        const size_t limit = static_cast<size_t>(format->nAvgBytesPerSec * 0.34f);
        const size_t size = std::min(clip.samples.size(), limit - limit % format->nBlockAlign);
        if (!size) return;
        clip.samples.resize(size);
        // A short portion of the chord becomes a soft UI cue with no audible edge.
        auto* pcm = reinterpret_cast<int16_t*>(clip.samples.data());
        for (size_t i = 0; i < clip.samples.size() / 2; ++i) {
            const float t = static_cast<float>(i * 2) / std::max<size_t>(1, clip.samples.size());
            const float envelope = std::min(1.0f, t * 35.0f) * std::min(1.0f, (1.0f - t) * 8.0f);
            pcm[i] = static_cast<int16_t>(pcm[i] * envelope);
        }
    }
    if (cue == SoundCue::toast) { toast_clip_ = std::move(clip); toast_volume_ = whole ? 0.42f : 0.28f; }
    else { navigation_clip_ = std::move(clip); navigation_volume_ = whole ? 0.42f : 0.28f; }
}

void Audio::setMusic(AudioClip clip) {
    if (clip.samples.empty() || clip.format.size() < sizeof(WAVEFORMATEX)) return;
    if (!engine_) { music_clip_ = std::move(clip); return; } // Kept for when an output appears (recover()).
    if (music_voice_ && music_volume_ > 0.0005f) pending_music_ = std::move(clip);
    else startMusic(std::move(clip));
}

void Audio::clearMusic() {
    music_voice_.reset();
    music_running_ = false;
    music_volume_ = 0;
    music_clip_ = {}; pending_music_ = {};
}

bool Audio::musicBlocked() const {
    return boot_pending_ || std::any_of(playing_.begin(), playing_.end(), [](const auto& sound) { return sound->startup_boot; });
}

void Audio::startMusic(AudioClip clip) {
    music_voice_.reset();
    music_running_ = false;
    music_volume_ = 0;
    music_clip_ = std::move(clip);
    music_voice_ = engine_->voice(*reinterpret_cast<const WAVEFORMATEX*>(music_clip_.format.data()));
    if (!music_voice_) return;
    music_voice_->setVolume(0);
    if (!music_voice_->submit(music_clip_.samples.data(), music_clip_.samples.size(), true, false)) music_voice_.reset();
    else if (!musicBlocked() && !gameBlocksTheme() && music_target_ > 0 && music_voice_->start()) music_running_ = true;
}

void Audio::stopMusic() {
    music_paused_ = true;
    music_target_ = 0;
    game_music_target_ = 0;
}
void Audio::resumeMusic() {
    music_paused_ = false;
    retargetMusic();
}
void Audio::duckMusic(bool ducked) {
    if (music_ducked_ == ducked) return;
    music_ducked_ = ducked;
    retargetMusic();
}
void Audio::suppressMusic(bool suppressed) {
    if (music_suppressed_ == suppressed) return;
    music_suppressed_ = suppressed;
    retargetMusic();
}
void Audio::retargetMusic() {
    retargetSoundtrack();
    if (music_paused_) return; // Games keep it off; resumeMusic applies the rest.
    retargetGameMusic();
    music_target_ = musicTarget();
    if (!musicBlocked() && !gameBlocksTheme() && music_target_ > 0 && music_voice_ && !music_running_ && music_voice_->start()) music_running_ = true;
}

void Audio::setGameMusic(AudioClip clip) {
    if (clip.samples.empty() || clip.format.size() < sizeof(WAVEFORMATEX)) { clearGameMusic(); return; }
    game_music_clearing_ = false;
    if (!engine_) { game_music_clip_ = std::move(clip); return; }
    if (game_music_voice_ && game_music_volume_ > 0.0005f) pending_game_music_ = std::move(clip);
    else startGameMusic(std::move(clip));
}

void Audio::clearGameMusic(bool immediate) {
    pending_game_music_ = {};
    if (immediate || !game_music_voice_ || game_music_volume_ <= 0.0005f) {
        game_music_voice_.reset();
        game_music_running_ = false;
        game_music_clearing_ = false;
        game_music_volume_ = 0;
        game_music_target_ = 0;
        game_music_clip_ = {};
        return;
    }
    game_music_clearing_ = true;
    game_music_target_ = 0;
}

void Audio::startGameMusic(AudioClip clip) {
    game_music_voice_.reset();
    game_music_running_ = false;
    game_music_clearing_ = false;
    game_music_volume_ = 0;
    game_music_clip_ = std::move(clip);
    game_music_voice_ = engine_->voice(*reinterpret_cast<const WAVEFORMATEX*>(game_music_clip_.format.data()));
    if (!game_music_voice_) { game_music_clip_ = {}; return; }
    game_music_voice_->setVolume(0);
    game_music_target_ = gameMusicTarget();
    if (!game_music_voice_->submit(game_music_clip_.samples.data(), game_music_clip_.samples.size(), true, false)) {
        game_music_voice_.reset();
        game_music_clip_ = {};
    } else if (!musicBlocked() && !themeBlocksGame() && game_music_target_ > 0 && game_music_voice_->start()) {
        game_music_running_ = true;
    }
}

void Audio::setGameMusicLevel(float volume) {
    preferred_game_music_volume_ = std::clamp(volume, 0.0f, 1.0f) * 0.5f;
    retargetGameMusic();
}

void Audio::pauseGameMusic(bool paused) {
    if (game_music_focus_paused_ == paused) return;
    game_music_focus_paused_ = paused;
    retargetGameMusic();
}

void Audio::retargetGameMusic() {
    if (music_paused_) { game_music_target_ = 0; return; }
    game_music_target_ = gameMusicTarget();
    if (!musicBlocked() && !themeBlocksGame() && game_music_target_ > 0 && game_music_voice_ && !game_music_running_ && game_music_voice_->start())
        game_music_running_ = true;
}

bool Audio::beginSoundtrack(const std::vector<uint8_t>& format, double start_seconds) {
    soundtrack_voice_.reset();
    soundtrack_chunks_.clear();
    soundtrack_format_.clear();
    soundtrack_frames_ = 0;
    soundtrack_start_seconds_ = std::max(0.0, start_seconds);
    soundtrack_running_ = false;
    soundtrack_clearing_ = false;
    soundtrack_last_pushed_ = false;
    soundtrack_volume_ = 0.0f;
    soundtrack_target_ = 0.0f;
    if (!engine_ || format.size() < sizeof(WAVEFORMATEX)) return false;
    const auto* wave = reinterpret_cast<const WAVEFORMATEX*>(format.data());
    if (!wave->nBlockAlign || !wave->nSamplesPerSec || !wave->nChannels) return false;
    soundtrack_voice_ = engine_->voice(*wave);
    if (!soundtrack_voice_) return false;
    soundtrack_format_ = format;
    soundtrack_voice_->setVolume(0.0f);
    retargetMusic();
    return true;
}

bool Audio::pushSoundtrackChunk(std::vector<uint8_t> pcm, double start_seconds, bool last) {
    if (!soundtrack_voice_ || soundtrack_clearing_ || soundtrack_format_.size() < sizeof(WAVEFORMATEX)) return false;
    const auto* wave = reinterpret_cast<const WAVEFORMATEX*>(soundtrack_format_.data());
    if (!wave->nBlockAlign) return false;
    const size_t aligned = pcm.size() - (pcm.size() % wave->nBlockAlign);
    pcm.resize(aligned);
    if (pcm.empty()) {
        if (last) soundtrack_last_pushed_ = true;
        return true;
    }
    const uint64_t frames = pcm.size() / wave->nBlockAlign;
    soundtrack_chunks_.push_back({std::move(pcm), soundtrack_frames_, start_seconds});
    const auto& stored = soundtrack_chunks_.back().samples;
    if (!soundtrack_voice_->submit(stored.data(), stored.size(), false, last)) {
        soundtrack_chunks_.pop_back();
        return false;
    }
    soundtrack_frames_ += frames;
    if (last) soundtrack_last_pushed_ = true;
    retargetSoundtrack();
    return true;
}

void Audio::stopSoundtrack(bool immediate) {
    if (immediate || !soundtrack_voice_ || soundtrack_volume_ <= 0.0005f) {
        soundtrack_voice_.reset();
        soundtrack_chunks_.clear();
        soundtrack_format_.clear();
        soundtrack_frames_ = 0;
        soundtrack_running_ = false;
        soundtrack_clearing_ = false;
        soundtrack_last_pushed_ = false;
        soundtrack_volume_ = 0.0f;
        soundtrack_target_ = 0.0f;
        retargetMusic();
        return;
    }
    soundtrack_clearing_ = true;
    soundtrack_target_ = 0.0f;
}

void Audio::setSoundtrackUserPaused(bool paused) {
    if (soundtrack_user_paused_ == paused) return;
    soundtrack_user_paused_ = paused;
    retargetSoundtrack();
}

void Audio::setSoundtrackSystemPaused(bool paused) {
    if (soundtrack_system_paused_ == paused) return;
    soundtrack_system_paused_ = paused;
    retargetSoundtrack();
}

void Audio::setSoundtrackLevel(float volume) {
    preferred_soundtrack_volume_ = std::clamp(volume, 0.0f, 1.0f);
    retargetSoundtrack();
}

void Audio::retargetSoundtrack() {
    soundtrack_target_ = soundtrackTarget();
    if (!musicBlocked() && soundtrack_target_ > 0.0f && soundtrack_voice_ && !soundtrack_running_ && soundtrack_voice_->start())
        soundtrack_running_ = true;
}

uint32_t Audio::soundtrackQueuedChunks() const {
    return soundtrack_voice_ ? soundtrack_voice_->queued() : 0;
}

double Audio::soundtrackPosition() const {
    if (!soundtrack_voice_ || soundtrack_format_.size() < sizeof(WAVEFORMATEX)) return soundtrack_start_seconds_;
    const auto* wave = reinterpret_cast<const WAVEFORMATEX*>(soundtrack_format_.data());
    if (!wave->nSamplesPerSec || !wave->nBlockAlign) return soundtrack_start_seconds_;
    if (soundtrack_chunks_.empty()) return soundtrack_start_seconds_;
    const uint64_t played = soundtrack_voice_->played();
    for (const auto& chunk : soundtrack_chunks_) {
        const uint64_t frames = chunk.samples.size() / wave->nBlockAlign;
        if (played >= chunk.first_frame && played < chunk.first_frame + frames)
            return chunk.start_seconds + static_cast<double>(played - chunk.first_frame) / static_cast<double>(wave->nSamplesPerSec);
    }
    const auto& back = soundtrack_chunks_.back();
    const uint64_t frames = back.samples.size() / wave->nBlockAlign;
    if (played >= back.first_frame + frames)
        return back.start_seconds + static_cast<double>(frames) / static_cast<double>(wave->nSamplesPerSec);
    return soundtrack_chunks_.front().start_seconds;
}

double Audio::soundtrackBufferedPosition() const {
    if (!soundtrack_voice_ || soundtrack_format_.size() < sizeof(WAVEFORMATEX)) return soundtrack_start_seconds_;
    const auto* wave = reinterpret_cast<const WAVEFORMATEX*>(soundtrack_format_.data());
    if (!wave->nSamplesPerSec || !wave->nBlockAlign || soundtrack_chunks_.empty()) return soundtrack_start_seconds_;
    const auto& back = soundtrack_chunks_.back();
    const uint64_t frames = back.samples.size() / wave->nBlockAlign;
    return back.start_seconds + static_cast<double>(frames) / static_cast<double>(wave->nSamplesPerSec);
}

bool Audio::soundtrackFinished() const {
    return soundtrack_voice_ && !soundtrack_clearing_ && soundtrack_last_pushed_ && soundtrack_voice_->queued() == 0;
}

void Audio::speak(AudioClip clip, int speaker) {
    if (!engine_ || clip.samples.empty() || clip.format.size() < sizeof(WAVEFORMATEX)) return;
    const auto* format = reinterpret_cast<const WAVEFORMATEX*>(clip.format.data());
    if (!format->nBlockAlign) return;
    if (speech_voice_ && speech_format_ != clip.format) stopSpeaking(); // Another voice format: start over.
    if (!speech_voice_) {
        speech_voice_ = engine_->voice(*format);
        if (!speech_voice_) return;
        speech_format_ = clip.format;
        speech_frames_ = 0;
        if (!speech_voice_->start()) { stopSpeaking(); return; }
    }
    // A deque keeps every queued clip in place while the voice reads it.
    speech_.push_back({std::move(clip.samples), speech_frames_, speaker});
    const auto& samples = speech_.back().samples;
    if (!speech_voice_->submit(samples.data(), samples.size(), false, false)) { speech_.pop_back(); return; }
    speech_frames_ += samples.size() / format->nBlockAlign;
    if (!speech_ducked_) { speech_ducked_ = true; retargetMusic(); }
}

void Audio::stopSpeaking() {
    speech_voice_.reset();
    speech_.clear(); speech_format_.clear(); speech_frames_ = 0;
    if (speech_ducked_) { speech_ducked_ = false; retargetMusic(); }
}

bool Audio::speaking() const {
    return speech_voice_ && speech_voice_->queued() > 0;
}

float Audio::voiceLevel() const {
    if (!speech_voice_ || speech_.empty() || speech_format_.size() < sizeof(WAVEFORMATEX)) return 0;
    const auto* format = reinterpret_cast<const WAVEFORMATEX*>(speech_format_.data());
    const uint64_t played = speech_voice_->played();
    for (const auto& clip : speech_) {
        const uint64_t frames = clip.samples.size() / format->nBlockAlign;
        if (played < clip.first || played >= clip.first + frames) continue;
        // Loudness of the next 30 ms (first channel), as a mouth opening.
        const auto* pcm = reinterpret_cast<const int16_t*>(clip.samples.data());
        const uint64_t from = played - clip.first, to = std::min<uint64_t>(frames, from + format->nSamplesPerSec * 3 / 100);
        double sum = 0;
        for (uint64_t frame = from; frame < to; ++frame) {
            const double sample = pcm[frame * format->nChannels] / 32768.0;
            sum += sample * sample;
        }
        const double rms = to > from ? std::sqrt(sum / static_cast<double>(to - from)) : 0;
        return static_cast<float>(std::clamp(rms / 0.12, 0.0, 1.0));
    }
    return 0;
}

int Audio::speakingSpeaker() const {
    if (!speech_voice_ || speech_.empty() || speech_format_.size() < sizeof(WAVEFORMATEX)) return -1;
    const auto* format = reinterpret_cast<const WAVEFORMATEX*>(speech_format_.data());
    const uint64_t played = speech_voice_->played();
    for (const auto& clip : speech_) {
        const uint64_t frames = clip.samples.size() / format->nBlockAlign;
        if (played >= clip.first && played < clip.first + frames) return clip.speaker;
    }
    return speech_.front().speaker;
}

void Audio::setMusicLevel(float volume) {
    preferred_music_volume_ = std::clamp(volume, 0.0f, 0.4f);
    music_target_ = musicTarget();
    if (!musicBlocked() && !gameBlocksTheme() && music_target_ > 0 && music_voice_ && !music_running_ && music_voice_->start()) music_running_ = true;
}

Audio::Playing* Audio::playClip(const AudioClip& clip, float volume, float pitch) {
    if (!engine_ || clip.samples.empty() || clip.format.size() < sizeof(WAVEFORMATEX)) return nullptr;
    auto sound = std::make_unique<Playing>();
    sound->samples = clip.samples;
    if (pitch == 1) sound->voice = engine_->voice(*reinterpret_cast<const WAVEFORMATEX*>(clip.format.data()));
    else { // The same samples at another rate: the output resamples them.
        auto header = clip.format;
        auto& format = *reinterpret_cast<WAVEFORMATEX*>(header.data());
        format.nSamplesPerSec = static_cast<uint32_t>(std::lround(format.nSamplesPerSec * pitch));
        format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
        sound->voice = engine_->voice(format);
    }
    if (!sound->voice) return nullptr;
    sound->voice->setVolume(volume);
    if (!sound->voice->submit(sound->samples.data(), sound->samples.size(), false, true) || !sound->voice->start()) return nullptr;
    playing_.push_back(std::move(sound));
    return playing_.back().get();
}

void Audio::play(bool confirm, navigation_sound::Tone tone) {
    if (!engine_) return;
    constexpr int rate = 48000;
    const int count = confirm ? 14400 : 4704;
    auto sound = std::make_unique<Playing>();
    sound->samples.resize(count * sizeof(int16_t));
    auto* pcm = reinterpret_cast<int16_t*>(sound->samples.data());
    for (int i = 0; i < count; ++i) {
        const double t = static_cast<double>(i) / rate;
        const double phase = confirm ? (470.0 * t + 180.0 * t * t) : (670.0 * t + 150.0 * t * t);
        const double fade_in = std::min(1.0, t * 180.0);
        const double envelope = fade_in * std::pow(1.0 - static_cast<double>(i) / count, confirm ? 2.1 : 3.5);
        const double overtone = confirm ? 0.25 * std::sin(2.0 * std::numbers::pi * (phase * 1.5))
                                        : 0.18 * std::sin(2.0 * std::numbers::pi * (phase * 2.0));
        const double wave = std::sin(2.0 * std::numbers::pi * phase) + overtone;
        pcm[i] = static_cast<int16_t>(std::clamp(wave * envelope * 6100.0, -32767.0, 32767.0));
    }
    const auto pitched = static_cast<uint32_t>(std::lround(rate * tone.pitch));
    const WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, pitched, pitched * 2, 2, 16, 0};
    sound->voice = engine_->voice(format);
    if (sound->voice) sound->voice->setVolume(ui_.volume * tone.volume);
    if (!sound->voice || !sound->voice->submit(sound->samples.data(), sound->samples.size(), false, true) ||
        !sound->voice->start()) return;
    playing_.push_back(std::move(sound));
}

void Audio::update(float seconds) {
    if ((engine_ && engine_->failed()) || (!engine_ && GetTickCount64() >= next_engine_attempt_)) recover();
    std::erase_if(playing_, [](const std::unique_ptr<Playing>& sound) { return sound->voice->queued() == 0; });
    if (engine_) engine_->tend(GetTickCount64());
    if (const auto tone = run_.settle(GetTickCount64()); tone && movesHeard()) playMove(*tone); // The element a run stopped on.
    if (speech_voice_) { // Her finished sentences go; the music comes back after the last.
        const uint32_t queued = speech_voice_->queued();
        while (speech_.size() > queued) speech_.pop_front();
        if (speech_.empty() && speech_ducked_) { speech_ducked_ = false; retargetMusic(); }
    }
    if (musicBlocked()) return;
    // Launchme's theme and a game soundtrack never play on top of each other: the outgoing voice
    // fades cleanly to silence and stops before the incoming voice starts fading in.
    if (music_voice_) {
        const float effective_target = gameBlocksTheme() ? 0.0f : music_target_;
        if (!music_running_ && effective_target > 0.0f && music_voice_->start()) music_running_ = true;
        if (!pending_music_.samples.empty()) {
            music_volume_ = std::max(0.0f, music_volume_ - seconds * std::max(0.04f, preferred_music_volume_) * 3.0f);
            if (music_volume_ < 0.0005f) {
                auto next = std::move(pending_music_); pending_music_ = {};
                startMusic(std::move(next));
            }
        } else if (effective_target == 0.0f) {
            music_volume_ = std::max(0.0f, music_volume_ - seconds * std::max(0.06f, preferred_music_volume_) * 5.0f);
        } else {
            music_volume_ += (effective_target - music_volume_) * std::min(1.0f, seconds * 2.0f);
        }
        if (music_voice_) {
            if (effective_target == 0.0f && music_volume_ < 0.0005f) music_volume_ = 0.0f;
            music_voice_->setVolume(music_volume_);
            if (music_running_ && effective_target == 0.0f && music_volume_ == 0.0f) {
                music_voice_->stop();
                music_running_ = false;
            }
        }
    }
    if (game_music_voice_) {
        const float effective_target = themeBlocksGame() ? 0.0f : game_music_target_;
        if (!game_music_running_ && effective_target > 0.0f && game_music_voice_->start()) game_music_running_ = true;
        if (!pending_game_music_.samples.empty()) {
            game_music_volume_ = std::max(0.0f, game_music_volume_ - seconds * std::max(0.12f, preferred_game_music_volume_) * 4.5f);
            if (game_music_volume_ < 0.0005f) {
                auto next = std::move(pending_game_music_); pending_game_music_ = {};
                startGameMusic(std::move(next));
            }
        } else if (game_music_clearing_) {
            game_music_volume_ = std::max(0.0f, game_music_volume_ - seconds * std::max(0.12f, preferred_game_music_volume_) * 4.5f);
            if (game_music_volume_ < 0.0005f) clearGameMusic(true);
        } else if (effective_target == 0.0f) {
            game_music_volume_ = std::max(0.0f, game_music_volume_ - seconds * std::max(0.12f, preferred_game_music_volume_) * 5.0f);
        } else {
            game_music_volume_ += (effective_target - game_music_volume_) * std::min(1.0f, seconds * 3.5f);
        }
        if (game_music_voice_) {
            if (effective_target == 0.0f && game_music_volume_ < 0.0005f) game_music_volume_ = 0.0f;
            game_music_voice_->setVolume(game_music_volume_);
            if (game_music_running_ && effective_target == 0.0f && game_music_volume_ == 0.0f) {
                game_music_voice_->stop();
                game_music_running_ = false;
            }
        }
    }
    if (soundtrack_voice_) {
        const uint32_t queued = soundtrack_voice_->queued();
        while (soundtrack_chunks_.size() > static_cast<size_t>(queued) + 1) soundtrack_chunks_.pop_front();
        const float effective_target = soundtrack_target_;
        if (!soundtrack_running_ && effective_target > 0.0f && soundtrack_voice_->start()) soundtrack_running_ = true;
        if (soundtrack_clearing_) {
            soundtrack_volume_ = std::max(0.0f, soundtrack_volume_ - seconds * std::max(0.18f, preferred_soundtrack_volume_) * 5.0f);
            if (soundtrack_volume_ < 0.0005f) stopSoundtrack(true);
        } else if (effective_target == 0.0f) {
            soundtrack_volume_ = std::max(0.0f, soundtrack_volume_ - seconds * std::max(0.18f, preferred_soundtrack_volume_) * 6.0f);
        } else {
            soundtrack_volume_ += (effective_target - soundtrack_volume_) * std::min(1.0f, seconds * 5.0f);
        }
        if (soundtrack_voice_) {
            if (effective_target == 0.0f && soundtrack_volume_ < 0.0005f) soundtrack_volume_ = 0.0f;
            soundtrack_voice_->setVolume(soundtrack_volume_);
            if (soundtrack_running_ && effective_target == 0.0f && soundtrack_volume_ == 0.0f) {
                soundtrack_voice_->stop();
                soundtrack_running_ = false;
            }
        }
    }
}

namespace {
void computeSpectrum20(const float window[512], float rate, float gain, std::array<float, 20>& bands) {
    constexpr size_t N = 512;
    constexpr float two_pi = 6.28318530718f;
    const float min_f = 65.0f, max_f = std::min(9000.0f, rate * 0.42f);
    const float ratio = std::pow(max_f / min_f, 1.0f / static_cast<float>(bands.size() - 1));
    for (size_t b = 0; b < bands.size(); ++b) {
        const float freq = min_f * std::pow(ratio, static_cast<float>(b));
        const float omega = two_pi * freq / rate;
        const float coeff = 2.0f * std::cos(omega);
        float s1 = 0.0f, s2 = 0.0f;
        for (size_t i = 0; i < N; ++i) {
            const float s0 = window[i] + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        const float power = std::max(0.0f, s1 * s1 + s2 * s2 - coeff * s1 * s2);
        const float mag = std::sqrt(power) / (static_cast<float>(N) * 0.25f);
        const float tilt = 0.85f + 0.075f * static_cast<float>(b);
        bands[b] = std::clamp(std::sqrt(mag * tilt * 2.2f) * gain, 0.0f, 1.0f);
    }
}
} // namespace

bool Audio::gameMusicSpectrum(std::array<float, 20>& bands) const {
    bands.fill(0.0f);
    if (!game_music_voice_ || !game_music_running_ || game_music_volume_ <= 0.004f ||
        game_music_clip_.samples.empty() || game_music_clip_.format.size() < sizeof(WAVEFORMATEX)) return false;
    const auto* format = reinterpret_cast<const WAVEFORMATEX*>(game_music_clip_.format.data());
    if (!format->nBlockAlign || !format->nSamplesPerSec || !format->nChannels || format->wBitsPerSample != 16) return false;
    const uint64_t total_frames = game_music_clip_.samples.size() / format->nBlockAlign;
    if (total_frames < 512) return false;

    constexpr size_t N = 512;
    const uint64_t pos = game_music_voice_->played() % total_frames;
    const auto* pcm = reinterpret_cast<const int16_t*>(game_music_clip_.samples.data());
    const uint32_t channels = format->nChannels;

    float window[N];
    constexpr float two_pi = 6.28318530718f;
    for (size_t i = 0; i < N; ++i) {
        const uint64_t frame = (pos + i) % total_frames;
        float sample = 0.0f;
        for (uint32_t c = 0; c < channels; ++c) sample += pcm[frame * channels + c] / 32768.0f;
        sample /= static_cast<float>(channels);
        const float hann = 0.5f * (1.0f - std::cos(two_pi * static_cast<float>(i) / static_cast<float>(N - 1)));
        window[i] = sample * hann;
    }

    const float gain = std::clamp(game_music_volume_ / std::max(0.05f, preferred_game_music_volume_), 0.0f, 1.0f);
    computeSpectrum20(window, static_cast<float>(format->nSamplesPerSec), gain, bands);
    return true;
}

bool Audio::soundtrackSpectrum(std::array<float, 20>& bands) const {
    bands.fill(0.0f);
    if (!soundtrack_voice_ || !soundtrack_running_ || soundtrack_volume_ <= 0.004f ||
        soundtrack_chunks_.empty() || soundtrack_format_.size() < sizeof(WAVEFORMATEX)) return false;
    const auto* format = reinterpret_cast<const WAVEFORMATEX*>(soundtrack_format_.data());
    if (!format->nBlockAlign || !format->nSamplesPerSec || !format->nChannels || format->wBitsPerSample != 16) return false;

    constexpr size_t N = 512;
    const uint64_t pos = soundtrack_voice_->played();
    const uint32_t channels = format->nChannels;

    size_t chunk_idx = 0;
    bool found = false;
    for (size_t i = 0; i < soundtrack_chunks_.size(); ++i) {
        const uint64_t frames = soundtrack_chunks_[i].samples.size() / format->nBlockAlign;
        if (pos >= soundtrack_chunks_[i].first_frame && pos < soundtrack_chunks_[i].first_frame + frames) {
            chunk_idx = i;
            found = true;
            break;
        }
    }
    if (!found) return false;

    float window[N]{};
    constexpr float two_pi = 6.28318530718f;
    uint64_t cur_frame = pos;
    size_t ci = chunk_idx;
    for (size_t i = 0; i < N; ++i) {
        while (ci < soundtrack_chunks_.size()) {
            const auto& c = soundtrack_chunks_[ci];
            const uint64_t frames = c.samples.size() / format->nBlockAlign;
            if (cur_frame < c.first_frame + frames) break;
            ++ci;
        }
        if (ci >= soundtrack_chunks_.size()) break;
        const auto& c = soundtrack_chunks_[ci];
        if (cur_frame < c.first_frame) break;
        const uint64_t local = cur_frame - c.first_frame;
        const auto* pcm = reinterpret_cast<const int16_t*>(c.samples.data());
        float sample = 0.0f;
        for (uint32_t ch = 0; ch < channels; ++ch) sample += pcm[local * channels + ch] / 32768.0f;
        sample /= static_cast<float>(channels);
        const float hann = 0.5f * (1.0f - std::cos(two_pi * static_cast<float>(i) / static_cast<float>(N - 1)));
        window[i] = sample * hann;
        ++cur_frame;
    }

    const float gain = std::clamp(soundtrack_volume_ / std::max(0.05f, preferred_soundtrack_volume_), 0.0f, 1.0f);
    computeSpectrum20(window, static_cast<float>(format->nSamplesPerSec), gain, bands);
    return true;
}

bool Audio::activeMusicSpectrum(std::array<float, 20>& bands) const {
    if (soundtrackSpectrum(bands)) return true;
    return gameMusicSpectrum(bands);
}
