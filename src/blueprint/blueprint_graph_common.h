// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "blueprint/blueprint_reflected.h"
#include "package/package.h"
#include "package/package_lookup.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "property/object_property_frame.h"
#include "property/property_values.h"

namespace libuasset::blueprint_graph_common {

/** Copies the private property frame metadata shared with reflected parsing. */
inline blueprint_reflected::ReflectedFrame
reflected_frame_from(const ObjectPropertyFrameRead& read) {
    blueprint_reflected::ReflectedFrame frame;
    frame.stream_offset = read.stream_offset;
    frame.stream_length = read.stream_length;
    frame.native_tail_offset = read.native_tail_offset;
    frame.lazy_guid_words[0] = read.lazy_guid.a;
    frame.lazy_guid_words[1] = read.lazy_guid.b;
    frame.lazy_guid_words[2] = read.lazy_guid.c;
    frame.lazy_guid_words[3] = read.lazy_guid.d;
    frame.is_class_default_object = read.is_class_default_object;
    frame.has_lazy_guid_marker = read.has_lazy_guid_marker;
    frame.has_lazy_guid = read.has_lazy_guid;
    frame.class_stream = read.class_stream;
    return frame;
}

/** Returns true for decoded value kinds that represent object references. */
inline bool is_reference_kind(std::uint32_t kind) {
    return kind == GValueKindObjectRef || kind == GValueKindClassRef ||
           kind == GValueKindInterfaceRef || kind == GValueKindWeakObjectRef ||
           kind == GValueKindLazyObjectRef;
}

/** Checks a reflected tag type tree for an ArrayProperty(ObjectProperty) type. */
inline bool array_type_is_object_array(const Package& package,
                                       const blueprint_reflected::ReflectedTag& tag) {
    if (!tag.tag.type_tree.empty()) {
        for (const TypeNameNode& child : tag.tag.type_tree[0].children) {
            if (package_ascii_name_equal(child.name_text, "ObjectProperty")) {
                return true;
            }
        }
        return false;
    }
    if (tag.tag.has_legacy_inner_type) {
        const ValueResult<std::string> inner =
            package.names.resolve_utf8(tag.tag.legacy_inner_type);
        if (inner && package_ascii_name_equal(*inner, "ObjectProperty")) {
            return true;
        }
    }
    return false;
}

/** Resolves a raw package reference to a local export index when possible. */
inline std::optional<std::uint32_t> local_export_index(const Package& package, std::int32_t raw) {
    const PackageIndexClassification classified = classify_package_index_for(package, raw);
    if (!classified.valid || classified.kind != PackageIndexKind::local_export ||
        classified.resolved_index < 0) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(classified.resolved_index);
}

} // namespace libuasset::blueprint_graph_common
