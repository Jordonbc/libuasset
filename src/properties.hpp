#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "binary_io.hpp"
#include "binary_types.hpp"
#include "error.hpp"
#include "limits.hpp"
#include "package_tables.hpp"
#include "versioning.hpp"

namespace libuasset {

struct TypeNameNode {
    NameRef name;
    std::int32_t inner_count = 0;
    std::vector<TypeNameNode> children;
    std::string name_text;
};

struct TaggedPropertyTag {
    bool terminator = false;
    NameRef name;
    std::string name_text;

    bool modern = false;
    std::vector<TypeNameNode> type_tree;
    std::string root_type_name;

    NameRef legacy_type;
    NameRef legacy_inner_type;
    NameRef legacy_value_type;
    NameRef legacy_struct_name;
    NameRef legacy_enum_name;
    bool has_legacy_inner_type = false;
    bool has_legacy_value_type = false;
    bool has_legacy_struct_name = false;
    bool has_legacy_enum_name = false;
    bool has_legacy_struct_guid = false;
    Guid legacy_struct_guid;
    bool legacy_bool_value = false;
    bool has_legacy_bool_value = false;

    std::int32_t size = 0;
    std::int32_t size_field_offset = 0;
    std::uint8_t flags = 0;
    bool has_array_index = false;
    std::int32_t array_index = 0;
    bool has_property_guid = false;
    Guid property_guid;
    bool has_extensions = false;
    std::uint8_t extension_mask = 0;
    bool has_overridable_information = false;
    std::uint8_t overridden_property_operation = 0;
    bool experimental_overridable_logic = false;
    bool has_external_objects = false;
    bool experimental_external_objects = false;

    bool has_binary_or_native_serialize = false;
    bool bool_true = false;
    bool skipped_serialize = false;

    std::uint64_t tag_offset = 0;
    std::uint64_t tag_size = 0;
    std::uint64_t value_offset = 0;
    std::uint64_t value_size = 0;
    bool has_value_bytes = false;
};

struct TaggedPropertyStream {
    bool byte_swapped = false;
    bool has_root_class_control = false;
    std::uint8_t root_control_mask = 0;
    bool root_has_overridden_operation = false;
    std::uint8_t root_overridden_operation = 0;
    std::vector<TaggedPropertyTag> properties;
    std::uint64_t terminator_offset = 0;
    std::uint64_t consumed_size = 0;
    std::vector<std::uint8_t> raw;
};

ValueResult<TaggedPropertyStream> parse_tagged_property_stream(
    std::span<const std::uint8_t> bytes, bool class_stream, const VersionView& versions,
    const NameTable& names, const ParseLimits& limits, Diagnostics& diagnostics);

ValueResult<std::vector<std::uint8_t>> replace_tagged_property_value(
    const TaggedPropertyStream& stream, std::size_t property_index,
    std::span<const std::uint8_t> new_value);

} // namespace libuasset
