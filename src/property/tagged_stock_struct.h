// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <string_view>

#include "property/properties.h"

namespace libuasset::property_detail {

/** Extract a stock CoreUObject reflected struct identity without basename
 * matching or accepting custom GUID/namespace aliases. */
inline std::string_view stock_struct_identity(const TaggedPropertyTag& tag) noexcept {
    if (!tag.modern || tag.type_tree.size() != 1)
        return {};
    const TypeNameNode& root = tag.type_tree.front();
    if (root.name.number != 0 || root.name_text != "StructProperty" || root.children.size() != 1)
        return {};
    const TypeNameNode& type = root.children.front();
    if (type.name.number != 0 || type.children.size() != 1)
        return {};
    const TypeNameNode& owner = type.children.front();
    if (owner.name.number != 0 || owner.name_text != "/Script/CoreUObject" ||
        !owner.children.empty())
        return {};
    return type.name_text;
}

/** Resolve a stock CoreUObject reflected struct identity from either the
 * modern complete type tree or the legacy StructProperty StructName extra. */
inline bool stock_struct_named(const NameTable& names, const TaggedPropertyTag& tag,
                               std::string_view expected) {
    if (tag.modern)
        return stock_struct_identity(tag) == expected;
    if (tag.root_type_name != "StructProperty" || !tag.has_legacy_struct_name)
        return false;
    if (tag.has_legacy_struct_guid &&
        (tag.legacy_struct_guid.a != 0U || tag.legacy_struct_guid.b != 0U ||
         tag.legacy_struct_guid.c != 0U || tag.legacy_struct_guid.d != 0U))
        return false;
    const ValueResult<std::string> resolved = names.resolve_utf8(tag.legacy_struct_name);
    return resolved && *resolved == expected;
}

/** Do not trust later offsets in a stream containing an unknown framing flag.
 */
inline bool understood_struct_framing(const TaggedPropertyStream& stream) noexcept {
    for (const TaggedPropertyTag& tag : stream.properties) {
        if (tag.has_unknown_flags)
            return false;
    }
    return true;
}

/** Struct flags with semantics outside stock same-size native edits. */
inline bool unsupported_stock_struct_semantics(const TaggedPropertyTag& tag) noexcept {
    return tag.bool_true || tag.has_overridable_information || tag.has_external_objects;
}

} // namespace libuasset::property_detail
