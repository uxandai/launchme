// SystemAudio on macOS: Core Audio's hardware objects. Device UIDs are the endpoint ids.
#include "../platform/system_audio.hpp"
#include "../i18n/i18n.hpp"
#include "../platform/text_encoding.hpp"

#include <CoreAudio/CoreAudio.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {
constexpr AudioObjectPropertyScope scopeOf(bool input) { return input ? kAudioObjectPropertyScopeInput : kAudioObjectPropertyScopeOutput; }
AudioObjectPropertyAddress address(AudioObjectPropertySelector selector, AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal,
                                   AudioObjectPropertyElement element = kAudioObjectPropertyElementMain) { return {selector, scope, element}; }

template <class T> std::optional<T> get(AudioObjectID object, const AudioObjectPropertyAddress& what) {
    T value{};
    UInt32 size = sizeof(value);
    if (!AudioObjectHasProperty(object, &what) || AudioObjectGetPropertyData(object, &what, 0, nullptr, &size, &value) != noErr || size != sizeof(value)) return {};
    return value;
}
template <class T> bool set(AudioObjectID object, const AudioObjectPropertyAddress& what, T value) {
    Boolean settable = false;
    if (!AudioObjectHasProperty(object, &what) || AudioObjectIsPropertySettable(object, &what, &settable) != noErr || !settable) return false;
    return AudioObjectSetPropertyData(object, &what, 0, nullptr, sizeof(value), &value) == noErr;
}
std::wstring text(AudioObjectID object, AudioObjectPropertySelector selector) {
    const auto value = get<CFStringRef>(object, address(selector));
    if (!value || !*value) return {};
    std::string bytes(static_cast<size_t>(CFStringGetMaximumSizeForEncoding(CFStringGetLength(*value), kCFStringEncodingUTF8)) + 1, '\0');
    const bool copied = CFStringGetCString(*value, bytes.data(), static_cast<CFIndex>(bytes.size()), kCFStringEncodingUTF8);
    CFRelease(*value);
    return copied ? text_encoding::wideLenient(bytes.c_str()) : std::wstring{};
}
std::optional<AudioObjectID> defaultDevice(bool input) {
    const auto id = get<AudioObjectID>(kAudioObjectSystemObject, address(input ? kAudioHardwarePropertyDefaultInputDevice : kAudioHardwarePropertyDefaultOutputDevice));
    return id && *id != kAudioObjectUnknown ? id : std::nullopt;
}
UInt32 channels(AudioObjectID device, bool input) {
    const auto what = address(kAudioDevicePropertyStreamConfiguration, scopeOf(input));
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(device, &what, 0, nullptr, &size) != noErr || size < sizeof(AudioBufferList)) return 0;
    std::vector<uint8_t> bytes(size);
    auto* list = reinterpret_cast<AudioBufferList*>(bytes.data());
    if (AudioObjectGetPropertyData(device, &what, 0, nullptr, &size, list) != noErr) return 0;
    UInt32 count = 0;
    for (UInt32 i = 0; i < list->mNumberBuffers; ++i) count += list->mBuffers[i].mNumberChannels;
    return count;
}
std::optional<std::vector<AudioObjectID>> allDevices() {
    const auto what = address(kAudioHardwarePropertyDevices);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &what, 0, nullptr, &size) != noErr) return {};
    std::vector<AudioObjectID> ids(size / sizeof(AudioObjectID));
    if (!ids.empty() && AudioObjectGetPropertyData(kAudioObjectSystemObject, &what, 0, nullptr, &size, ids.data()) != noErr) return {};
    ids.resize(size / sizeof(AudioObjectID));
    return ids;
}
// The master volume, else the loudest channel (many interfaces have no master).
std::optional<float> volume(AudioObjectID device, bool input) {
    if (const auto master = get<Float32>(device, address(kAudioDevicePropertyVolumeScalar, scopeOf(input)))) return *master;
    std::optional<float> loudest;
    for (UInt32 channel = 1, count = channels(device, input); channel <= count; ++channel)
        if (const auto level = get<Float32>(device, address(kAudioDevicePropertyVolumeScalar, scopeOf(input), channel))) loudest = std::max(loudest.value_or(0.0f), *level);
    return loudest;
}
bool changeVolume(AudioObjectID device, bool input, float level) {
    if (set<Float32>(device, address(kAudioDevicePropertyVolumeScalar, scopeOf(input)), level)) return true;
    // Scaled together: the balance between channels stays.
    const float old = volume(device, input).value_or(0.0f);
    bool done = false;
    for (UInt32 channel = 1, count = channels(device, input); channel <= count; ++channel) {
        const auto what = address(kAudioDevicePropertyVolumeScalar, scopeOf(input), channel);
        const auto own = get<Float32>(device, what);
        if (own) done = set<Float32>(device, what, old > 0.0001f ? std::clamp(*own * level / old, 0.0f, 1.0f) : level) || done;
    }
    return done;
}
}

struct SystemAudio::Impl {};
SystemAudio::SystemAudio() : impl_(std::make_unique<Impl>()) {}
SystemAudio::~SystemAudio() = default;

bool SystemAudio::read(VolumeLevel& value, bool input) {
    const auto device = defaultDevice(input);
    endpoint_ids_[input] = device ? text(*device, kAudioDevicePropertyDeviceUID) : std::wstring{};
    if (endpoint_ids_[input].empty()) return false;
    // A device without a volume of its own (HDMI, a digital output) plays at full.
    value.level = std::clamp(volume(*device, input).value_or(1.0f), 0.0f, 1.0f);
    value.muted = get<UInt32>(*device, address(kAudioDevicePropertyMute, scopeOf(input))).value_or(0) != 0;
    return true;
}

void SystemAudio::refreshDevice() { endpoint_ids_ = {}; } // Core Audio is asked each time.

std::optional<bool> SystemAudio::headphonesConnected() {
    const auto state = headphonesState();
    return state ? std::optional<bool>{state->connected} : std::nullopt;
}

std::optional<headphones::State> SystemAudio::headphonesState() {
    const auto devices = allDevices();
    if (!devices) return {};
    headphones::State state;
    for (const auto device : *devices)
        if (channels(device, false) && headphones::supported(text(device, kAudioObjectPropertyName))) state.connected = true;
    return state;
}

devices::Snapshot SystemAudio::enumerate() {
    devices::Snapshot result;
    for (const bool input : {false, true}) {
        VolumeLevel level;
        auto& channel = result.audio[input];
        channel.available = read(level, input);
        channel.volume = level.level; channel.muted = level.muted; channel.endpoint = endpoint_ids_[input];
    }
    const auto devices = allDevices();
    if (!devices) { result.status = tr(L"Nie można odczytać urządzeń audio."); return result; }
    for (const bool input : {false, true}) {
        for (const auto device : *devices) {
            if (!channels(device, input) || get<UInt32>(device, address(kAudioDevicePropertyIsHidden)).value_or(0)) continue;
            const auto id = text(device, kAudioDevicePropertyDeviceUID);
            if (id.empty()) continue;
            auto name = text(device, kAudioObjectPropertyName);
            result.endpoints.push_back({id, name.empty() ? tr(L"Urządzenie audio") : std::move(name), input, id == endpoint_ids_[input]});
        }
    }
    return result;
}

std::wstring SystemAudio::setVolume(float level, bool input, const std::wstring& expected) {
    if (!std::isfinite(level)) return tr(L"Nieprawidłowy poziom głośności.");
    VolumeLevel old;
    if (!read(old, input)) return input ? tr(L"Brak dostępnego wejścia audio.") : tr(L"Brak dostępnego wyjścia audio.");
    if (!expected.empty() && expected != endpoint_ids_[input]) return tr(L"Urządzenie audio zmieniło się. Ponów zmianę.");
    const auto device = defaultDevice(input);
    return device && changeVolume(*device, input, std::clamp(level, 0.0f, 1.0f)) ? L"" : tr(L"Nie udało się zmienić głośności.");
}

std::wstring SystemAudio::setMuted(bool muted, bool input, const std::wstring& expected) {
    VolumeLevel old;
    if (!read(old, input)) return input ? tr(L"Brak dostępnego wejścia audio.") : tr(L"Brak dostępnego wyjścia audio.");
    if (!expected.empty() && expected != endpoint_ids_[input]) return tr(L"Urządzenie audio zmieniło się. Ponów zmianę.");
    const auto device = defaultDevice(input);
    return device && set<UInt32>(*device, address(kAudioDevicePropertyMute, scopeOf(input)), muted ? 1 : 0) ? L"" : tr(L"Nie udało się zmienić wyciszenia.");
}

std::wstring SystemAudio::setDefault(const std::wstring& id, bool input) {
    for (const auto device : allDevices().value_or(std::vector<AudioObjectID>{})) {
        if (!channels(device, input) || text(device, kAudioDevicePropertyDeviceUID) != id) continue;
        return set<AudioObjectID>(kAudioObjectSystemObject, address(input ? kAudioHardwarePropertyDefaultInputDevice : kAudioHardwarePropertyDefaultOutputDevice), device)
            ? L"" : tr(L"Zmiana nie powiodła się. Przywrócono poprzednie urządzenia.");
    }
    return tr(L"Urządzenie nie jest już dostępne.");
}
