// media_session.hpp and media_publisher.hpp on macOS. Other apps' playback is behind a private framework, so it is
// not shown; publishing to Control Center needs the app's own run loop and is not ported yet.
#include "../platform/media_publisher.hpp"
#include "../platform/media_session.hpp"

namespace media_session {
State poll() { return {}; }
bool send(Command) { return false; }
}
namespace media_publisher {
struct Publisher::Impl {};
Publisher::Publisher() : impl_(std::make_unique<Impl>()) {}
Publisher::~Publisher() = default;
bool Publisher::start(void*, CommandCallback) { return false; }
void Publisher::update(const Metadata&) {}
void Publisher::stop() {}
}
