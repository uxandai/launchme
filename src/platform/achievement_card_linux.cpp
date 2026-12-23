// Linux side of achievement_card.hpp: org.freedesktop.Notifications on the session bus.
#include "achievement_card.hpp"
#include "text_encoding.hpp"
#include "../artwork/image_codec.hpp"

#include <gio/gio.h>

namespace achievement_card {
namespace {
constexpr uint32_t icon_edge = 96;

// The picture as the specification's "image-data": width, height, row bytes, alpha, bits, channels, RGBA.
GVariant* pictureHint(const std::vector<uint8_t>& bytes) {
    const auto image = image_codec::decode(bytes, [](const image_codec::Info& info) -> std::optional<image_codec::Size> {
        const uint32_t longer = std::max(info.width, info.height);
        if (longer <= icon_edge) return image_codec::Size{info.width, info.height};
        return image_codec::Size{std::max(1u, info.width * icon_edge / longer), std::max(1u, info.height * icon_edge / longer)};
    });
    if (!image || !image->width || image->pixels.size() < static_cast<size_t>(image->width) * image->height * 4) return nullptr;
    std::vector<uint8_t> rgba(image->pixels);
    for (size_t i = 0; i + 3 < rgba.size(); i += 4) std::swap(rgba[i], rgba[i + 2]);
    const auto size = static_cast<gsize>(image->width) * image->height * 4;
    GVariant* data = g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, rgba.data(), size, 1);
    return g_variant_new("(iiibii@ay)", static_cast<gint32>(image->width), static_cast<gint32>(image->height), static_cast<gint32>(image->width * 4), TRUE, 8, 4, data);
}

// The body may be read as markup.
std::string escaped(const std::wstring& text) {
    char* plain = g_markup_escape_text(text_encoding::utf8Lenient(text).c_str(), -1);
    std::string result = plain ? plain : "";
    g_free(plain);
    return result;
}
}

bool show(const Card& card) {
    GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    if (!bus) return false;
    GVariantBuilder hints;
    g_variant_builder_init(&hints, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&hints, "{sv}", "desktop-entry", g_variant_new_string("launchme"));
    g_variant_builder_add(&hints, "{sv}", "suppress-sound", g_variant_new_boolean(TRUE)); // Launchme plays its own.
    g_variant_builder_add(&hints, "{sv}", "transient", g_variant_new_boolean(TRUE));      // Its history is Launchme's.
    if (card.icon) if (GVariant* picture = pictureHint(*card.icon)) g_variant_builder_add(&hints, "{sv}", "image-data", picture);
    const auto name = text_encoding::utf8Lenient(card.name);
    auto body = escaped(card.note.empty() ? card.heading : card.heading + L" · " + card.note);
    if (!card.description.empty()) body += "\n" + escaped(card.description);
    GVariant* arguments = g_variant_new("(susssasa{sv}i)", "Launchme", guint32{0}, "launchme", name.c_str(), body.c_str(), nullptr, &hints, gint32{6000});
    GVariant* answer = g_dbus_connection_call_sync(bus, "org.freedesktop.Notifications", "/org/freedesktop/Notifications", "org.freedesktop.Notifications", "Notify",
                                                   arguments, G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 3000, nullptr, nullptr);
    g_object_unref(bus);
    if (!answer) return false;
    g_variant_unref(answer);
    return true;
}
}
