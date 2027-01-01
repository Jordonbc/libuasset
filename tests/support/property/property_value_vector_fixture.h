// SPDX-License-Identifier: MPL-2.0

#ifndef PROPERTY_VALUE_VECTOR_FIXTURE_H
#define PROPERTY_VALUE_VECTOR_FIXTURE_H

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace property_value_vectors {

inline int GFailures = 0;

inline void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define A1_CHECK(expression) check((expression), #expression, __LINE__)

inline void put_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

inline void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    put_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
    put_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    put_u8(out, static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    put_u8(out, static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

inline void put_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    put_u32(out, static_cast<std::uint32_t>(value));
}

inline void put_name(std::vector<std::uint8_t>& out, std::uint32_t index,
                     std::uint32_t number = 0U) {
    put_u32(out, index);
    put_u32(out, number);
}

struct TypeNode {
    std::uint32_t name;
    std::uint32_t children;
};

inline void put_tag(std::vector<std::uint8_t>& out, std::uint32_t property_name,
                    const std::vector<TypeNode>& nodes, const std::vector<std::uint8_t>& value,
                    std::uint8_t flags = 0U) {
    put_name(out, property_name);
    for (const TypeNode& node : nodes) {
        put_name(out, node.name);
        put_u32(out, node.children);
    }
    put_u32(out, static_cast<std::uint32_t>(value.size()));
    put_u8(out, flags);
    out.insert(out.end(), value.begin(), value.end());
}

inline void put_terminator(std::vector<std::uint8_t>& out) {
    put_name(out, 0U);
}

struct Fixture {
    uasset_package* package = nullptr;
    uasset_tagged_stream_range range{};
    std::vector<std::uint8_t> payload;
};

inline Fixture make_fixture(const std::vector<std::uint8_t>& payload, std::size_t stream_length,
                            std::uint8_t class_stream,
                            const std::map<std::uint32_t, std::string>& names,
                            std::int32_t ue5_version = 1018) {
    Fixture fixture;
    fixture.payload = payload;
    fixture.package = uasset_package_create(nullptr);
    if (fixture.package == nullptr) {
        return fixture;
    }
    if (ue5_version != 1018) {
        fixture.package->package.summary.versions.ue5 = ue5_version;
    }
    static const uasset_custom_version_key kFortnite = {0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                        0x0DEAC7D6U};
    static const uasset_custom_version_key kEditor = {0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU,
                                                      0x2E46BB41U};
    if (uasset_package_declare_custom_version(fixture.package, kFortnite, 273, nullptr) !=
            UASSET_OK ||
        uasset_package_declare_custom_version(fixture.package, kEditor, 40, nullptr) != UASSET_OK) {
        return fixture;
    }
    std::uint32_t max_index = 5U;
    for (const std::pair<const std::uint32_t, std::string>& entry : names) {
        if (entry.first > max_index) {
            max_index = entry.first;
        }
    }
    const char* base_names[] = {"None", "/Script/CoreUObject", "Package", "Class", "Object",
                                "Asset"};
    for (std::uint32_t index = 0U; index <= max_index; ++index) {
        std::string text;
        if (index < 6U) {
            text = base_names[index];
        } else {
            const std::map<std::uint32_t, std::string>::const_iterator found = names.find(index);
            text = found != names.end() ? found->second : ("Pad" + std::to_string(index));
        }
        std::uint32_t added = 0U;
        if (uasset_package_add_name(fixture.package, text.c_str(), &added, nullptr) != UASSET_OK ||
            added != index) {
            return fixture;
        }
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    std::uint32_t import_index = 0U;
    if (uasset_package_add_import(fixture.package, &import, &import_index, nullptr) != UASSET_OK) {
        return fixture;
    }
    import.class_name.index = 3;
    import.outer_index = -1;
    import.object_name.index = 4;
    if (uasset_package_add_import(fixture.package, &import, &import_index, nullptr) != UASSET_OK) {
        return fixture;
    }
    std::vector<std::uint8_t> stored = payload;
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    std::uint32_t export_index = 0U;
    if (uasset_package_add_export(fixture.package, &entry, stored.data(), stored.size(),
                                  &export_index, nullptr) != UASSET_OK) {
        return fixture;
    }
    fixture.range.offset = 0U;
    fixture.range.length = stream_length;
    fixture.range.export_index = export_index;
    fixture.range.class_stream = class_stream;
    return fixture;
}

inline void release_fixture(Fixture& fixture) {
    uasset_package_release(fixture.package);
    fixture.package = nullptr;
}

inline uasset_status decode_ordinal(const Fixture& fixture, std::uint32_t ordinal,
                                    uasset_property_value** out, uasset_error* error = nullptr) {
    return uasset_package_decode_property_value(fixture.package, &fixture.range, ordinal, out,
                                                error);
}

inline bool node_info(const uasset_property_value* value, std::uint32_t index,
                      uasset_value_node_info& out) {
    std::memset(&out, 0, sizeof(out));
    return uasset_property_value_get_node(value, index, &out, nullptr) == UASSET_OK;
}

inline bool text_equals(uasset_string& text, const char* expected) {
    const bool equal = text.data != nullptr && text.length == std::strlen(expected) &&
                       std::memcmp(text.data, expected, text.length) == 0;
    uasset_string_release(&text);
    return equal;
}

inline bool property_text_equals(const uasset_property_value* value, std::uint32_t index,
                                 const char* expected) {
    uasset_string text{};
    if (uasset_property_value_get_property_name(value, index, &text, nullptr) != UASSET_OK) {
        return false;
    }
    return text_equals(text, expected);
}

inline bool type_text_equals(const uasset_property_value* value, std::uint32_t index,
                             const char* expected) {
    uasset_string text{};
    if (uasset_property_value_get_type_name(value, index, &text, nullptr) != UASSET_OK) {
        return false;
    }
    return text_equals(text, expected);
}

inline bool name_text_equals(const uasset_property_value* value, std::uint32_t index,
                             const char* expected) {
    uasset_string text{};
    if (uasset_property_value_get_name_text(value, index, &text, nullptr) != UASSET_OK) {
        return false;
    }
    return text_equals(text, expected);
}

inline bool string_equals(const uasset_property_value* value, std::uint32_t index,
                          const char* expected) {
    uasset_string text{};
    if (uasset_property_value_get_string(value, index, &text, nullptr) != UASSET_OK) {
        return false;
    }
    return text_equals(text, expected);
}

inline bool wire_equals(const uasset_property_value* value, std::uint32_t index,
                        const std::vector<std::uint8_t>& expected) {
    uasset_value_wire_view view{};
    if (uasset_property_value_get_wire(value, index, &view, nullptr) != UASSET_OK) {
        return false;
    }
    return view.size == expected.size() &&
           (expected.empty() || std::memcmp(view.data, expected.data(), expected.size()) == 0);
}

} // namespace property_value_vectors

#endif
