// Linux MPRIS2 D-Bus publisher (org.mpris.MediaPlayer2.launchme via GIO/GDBus, already linked via gio-2.0).
#include "media_publisher.hpp"
#include "text_encoding.hpp"

#include <gio/gio.h>

#include <mutex>
#include <thread>

namespace media_publisher {
namespace {

constexpr const char* mpris_xml = R"xml(
<node>
  <interface name="org.mpris.MediaPlayer2">
    <method name="Raise"/>
    <method name="Quit"/>
    <property name="CanQuit" type="b" access="read"/>
    <property name="CanRaise" type="b" access="read"/>
    <property name="HasTrackList" type="b" access="read"/>
    <property name="Identity" type="s" access="read"/>
    <property name="DesktopEntry" type="s" access="read"/>
  </interface>
  <interface name="org.mpris.MediaPlayer2.Player">
    <method name="Next"/>
    <method name="Previous"/>
    <method name="Pause"/>
    <method name="PlayPause"/>
    <method name="Stop"/>
    <method name="Play"/>
    <property name="PlaybackStatus" type="s" access="read"/>
    <property name="Metadata" type="a{sv}" access="read"/>
    <property name="CanGoNext" type="b" access="read"/>
    <property name="CanGoPrevious" type="b" access="read"/>
    <property name="CanPlay" type="b" access="read"/>
    <property name="CanPause" type="b" access="read"/>
    <property name="CanControl" type="b" access="read"/>
  </interface>
</node>
)xml";

} // namespace

struct Publisher::Impl {
    std::mutex mutex;
    Metadata meta;
    CommandCallback callback;
    GDBusConnection* conn = nullptr;
    GDBusNodeInfo* intro = nullptr;
    guint owner_id = 0;
    guint reg_root = 0;
    guint reg_player = 0;
    GMainContext* ctx = nullptr;
    GMainLoop* loop = nullptr;
    std::thread thread;

    GVariant* buildMetadataVariantLocked() const {
        GVariantBuilder b;
        g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&b, "{sv}", "mpris:trackid", g_variant_new_object_path("/org/launchme/soundtrack/current"));
        if (!meta.title.empty())
            g_variant_builder_add(&b, "{sv}", "xesam:title", g_variant_new_string(text_encoding::utf8(meta.title).c_str()));
        if (!meta.album.empty())
            g_variant_builder_add(&b, "{sv}", "xesam:album", g_variant_new_string(text_encoding::utf8(meta.album).c_str()));
        const auto artist = meta.artist.empty() ? meta.album : meta.artist;
        if (!artist.empty()) {
            const auto a8 = text_encoding::utf8(artist);
            const char* arr[] = {a8.c_str(), nullptr};
            g_variant_builder_add(&b, "{sv}", "xesam:artist", g_variant_new_strv(arr, 1));
        }
        if (!meta.cover_file.empty()) {
            const auto uri = "file://" + text_encoding::utf8(meta.cover_file.wstring());
            g_variant_builder_add(&b, "{sv}", "mpris:artUrl", g_variant_new_string(uri.c_str()));
        }
        return g_variant_builder_end(&b);
    }

    static void onMethodCall(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar* method,
                             GVariant*, GDBusMethodInvocation* invocation, gpointer user) {
        auto* self = static_cast<Impl*>(user);
        CommandCallback cb;
        {
            std::lock_guard lock(self->mutex);
            cb = self->callback;
        }
        if (cb) {
            if (g_strcmp0(method, "PlayPause") == 0 || g_strcmp0(method, "Play") == 0 ||
                g_strcmp0(method, "Pause") == 0 || g_strcmp0(method, "Stop") == 0)
                cb(media_session::Command::play_pause);
            else if (g_strcmp0(method, "Next") == 0)
                cb(media_session::Command::next);
            else if (g_strcmp0(method, "Previous") == 0)
                cb(media_session::Command::previous);
        }
        g_dbus_method_invocation_return_value(invocation, nullptr);
    }

    static GVariant* onGetProp(GDBusConnection*, const gchar*, const gchar*, const gchar* iface,
                               const gchar* prop, GError**, gpointer user) {
        auto* self = static_cast<Impl*>(user);
        std::lock_guard lock(self->mutex);
        if (g_strcmp0(iface, "org.mpris.MediaPlayer2") == 0) {
            if (g_strcmp0(prop, "Identity") == 0) return g_variant_new_string("Launchme");
            if (g_strcmp0(prop, "DesktopEntry") == 0) return g_variant_new_string("launchme");
            return g_variant_new_boolean(FALSE);
        }
        if (g_strcmp0(prop, "PlaybackStatus") == 0) {
            const char* st = !self->meta.active ? "Stopped" : self->meta.playing ? "Playing" : "Paused";
            return g_variant_new_string(st);
        }
        if (g_strcmp0(prop, "Metadata") == 0) return self->buildMetadataVariantLocked();
        if (g_strcmp0(prop, "CanGoNext") == 0) return g_variant_new_boolean(self->meta.can_next ? TRUE : FALSE);
        if (g_strcmp0(prop, "CanGoPrevious") == 0) return g_variant_new_boolean(self->meta.can_previous ? TRUE : FALSE);
        return g_variant_new_boolean(TRUE);
    }

    static void onBusAcquired(GDBusConnection* connection, const gchar*, gpointer user) {
        auto* self = static_cast<Impl*>(user);
        static const GDBusInterfaceVTable vtable = { &Impl::onMethodCall, &Impl::onGetProp, nullptr, {0} };
        std::lock_guard lock(self->mutex);
        self->conn = connection;
        if (self->intro && self->intro->interfaces[0] && self->intro->interfaces[1]) {
            self->reg_root = g_dbus_connection_register_object(connection, "/org/mpris/MediaPlayer2",
                                                               self->intro->interfaces[0], &vtable, self, nullptr, nullptr);
            self->reg_player = g_dbus_connection_register_object(connection, "/org/mpris/MediaPlayer2",
                                                                 self->intro->interfaces[1], &vtable, self, nullptr, nullptr);
        }
    }

    void emitChanged() {
        std::lock_guard lock(mutex);
        if (!conn) return;
        GVariantBuilder changed;
        g_variant_builder_init(&changed, G_VARIANT_TYPE("a{sv}"));
        const char* st = !meta.active ? "Stopped" : meta.playing ? "Playing" : "Paused";
        g_variant_builder_add(&changed, "{sv}", "PlaybackStatus", g_variant_new_string(st));
        g_variant_builder_add(&changed, "{sv}", "Metadata", buildMetadataVariantLocked());
        g_variant_builder_add(&changed, "{sv}", "CanGoNext", g_variant_new_boolean(meta.can_next ? TRUE : FALSE));
        g_variant_builder_add(&changed, "{sv}", "CanGoPrevious", g_variant_new_boolean(meta.can_previous ? TRUE : FALSE));
        GVariantBuilder invalidated;
        g_variant_builder_init(&invalidated, G_VARIANT_TYPE("as"));
        g_dbus_connection_emit_signal(conn, nullptr, "/org/mpris/MediaPlayer2",
                                      "org.freedesktop.DBus.Properties", "PropertiesChanged",
                                      g_variant_new("(sa{sv}as)", "org.mpris.MediaPlayer2.Player", &changed, &invalidated),
                                      nullptr);
    }
};

Publisher::Publisher() : impl_(std::make_unique<Impl>()) {}
Publisher::~Publisher() { stop(); }

bool Publisher::start(void*, CommandCallback on_command) {
    stop();
    impl_->callback = std::move(on_command);
    impl_->intro = g_dbus_node_info_new_for_xml(mpris_xml, nullptr);
    if (!impl_->intro) return false;
    impl_->ctx = g_main_context_new();
    impl_->loop = g_main_loop_new(impl_->ctx, FALSE);
    impl_->thread = std::thread([self = impl_.get()] {
        g_main_context_push_thread_default(self->ctx);
        self->owner_id = g_bus_own_name(G_BUS_TYPE_SESSION, "org.mpris.MediaPlayer2.launchme",
                                        G_BUS_NAME_OWNER_FLAGS_NONE, &Impl::onBusAcquired, nullptr, nullptr, self, nullptr);
        g_main_loop_run(self->loop);
        if (self->owner_id) { g_bus_unown_name(self->owner_id); self->owner_id = 0; }
        {
            std::lock_guard lock(self->mutex);
            if (self->conn) {
                if (self->reg_root) g_dbus_connection_unregister_object(self->conn, self->reg_root);
                if (self->reg_player) g_dbus_connection_unregister_object(self->conn, self->reg_player);
                self->reg_root = self->reg_player = 0;
                self->conn = nullptr;
            }
        }
        g_main_context_pop_thread_default(self->ctx);
    });
    return true;
}

void Publisher::update(const Metadata& meta) {
    if (!impl_) return;
    {
        std::lock_guard lock(impl_->mutex);
        impl_->meta = meta;
    }
    impl_->emitChanged();
}

void Publisher::stop() {
    if (!impl_) return;
    if (impl_->loop) g_main_loop_quit(impl_->loop);
    if (impl_->thread.joinable()) impl_->thread.join();
    if (impl_->loop) { g_main_loop_unref(impl_->loop); impl_->loop = nullptr; }
    if (impl_->ctx) { g_main_context_unref(impl_->ctx); impl_->ctx = nullptr; }
    if (impl_->intro) { g_dbus_node_info_unref(impl_->intro); impl_->intro = nullptr; }
}

} // namespace media_publisher
