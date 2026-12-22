#pragma once
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

// The plain fields of a protobuf message (Ubisoft Connect's cache files). `bytes` points into the message.
namespace protobuf {
struct Field { unsigned id = 0, wire = 0; uint64_t number = 0; std::string_view bytes; };

// Groups and malformed lengths reject the whole buffer.
inline std::optional<std::vector<Field>> decode(std::string_view bytes) {
    std::vector<Field> fields;
    size_t cursor = 0;
    const auto varint = [&]() -> std::optional<uint64_t> {
        uint64_t value = 0;
        for (unsigned shift = 0; shift < 64 && cursor < bytes.size(); shift += 7) {
            const auto byte = static_cast<unsigned char>(bytes[cursor++]);
            if (shift == 63 && byte > 1) return {};
            value |= static_cast<uint64_t>(byte & 127) << shift;
            if (!(byte & 128)) return value;
        }
        return {};
    };
    while (cursor < bytes.size()) {
        if (fields.size() >= 20000) return {};
        const auto tag = varint();
        if (!tag || !(*tag >> 3) || (*tag >> 3) > 0x1fffffff) return {};
        Field field{static_cast<unsigned>(*tag >> 3), static_cast<unsigned>(*tag & 7)};
        if (!field.wire) {
            const auto value = varint();
            if (!value) return {};
            field.number = *value;
        } else {
            const auto size = field.wire == 2 ? varint() : field.wire == 1 ? std::optional<uint64_t>{8} :
                              field.wire == 5 ? std::optional<uint64_t>{4} : std::nullopt;
            if (!size || *size > bytes.size() - cursor) return {};
            field.bytes = bytes.substr(cursor, static_cast<size_t>(*size));
            cursor += static_cast<size_t>(*size);
        }
        fields.push_back(field);
    }
    return fields;
}
}
