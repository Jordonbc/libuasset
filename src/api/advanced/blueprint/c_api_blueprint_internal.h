// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_objects_decode.h"
#include "blueprint/blueprint_reflected.h"
#include "blueprint/blueprint_value_node.h"
#include "blueprint/blueprint_variable.h"
#include "core/error.h"
#include "package/package.h"
#include "property/object_property_frame.h"

/** Owned C ABI Blueprint object snapshot. */
struct uasset_blueprint_object {
    /** Decoded object model. */
    libuasset::blueprint_objects::DecodedObject data;
};

/** Owned C ABI FBPVariableDescription snapshot. */
struct uasset_blueprint_variable {
    /** Decoded variable fields. */
    libuasset::blueprint_variable::DecodedVariable data;
};

namespace libuasset::c_api_blueprint_detail {

/** Copies a decoded variable into an owned public snapshot. */
inline uasset_blueprint_variable*
clone_variable(const libuasset::blueprint_variable::DecodedVariable& source) {
    std::unique_ptr<uasset_blueprint_variable> copy = std::make_unique<uasset_blueprint_variable>();
    copy->data = source;
    return copy.release();
}

/** Finds a matched reflected tag by public Blueprint field identity. */
inline const blueprint_reflected::ReflectedTag*
find_public_tag(const blueprint_reflected::ReflectedObject& object, std::uint32_t field_id) {
    const std::optional<blueprint_reflected::ReflectedField> field = field_from_public(field_id);
    if (!field.has_value()) {
        return nullptr;
    }
    return blueprint_reflected::find_tag(object, *field);
}

/** Finds a matched reflected tag by public Blueprint field identity. */
inline const blueprint_reflected::ReflectedTag*
find_field_tag(const libuasset::blueprint_objects::DecodedObject& object, std::uint32_t field_id) {
    return find_public_tag(object.reflected, field_id);
}

/** Returns the decoded value document of a matched tag, or nullptr when unavailable. */
inline const DecodedPropertyValue*
decoded_document(const blueprint_reflected::ReflectedTag* record) {
    if (record == nullptr || record->state != blueprint_reflected::ReflectedTagState::decoded ||
        record->document.nodes.empty()) {
        return nullptr;
    }
    return &record->document;
}

/** Extracts a decoded optional scalar reference value from a matched tag. */
inline std::int32_t optional_ref(const blueprint_reflected::ReflectedTag* record, bool& present) {
    const DecodedPropertyValue* document = decoded_document(record);
    present = false;
    if (document == nullptr) {
        return 0;
    }
    const ValueResult<std::int32_t> value =
        blueprint_value::node_to_package_index(*document, 0U);
    if (!value) {
        return 0;
    }
    present = true;
    return *value;
}

/** Extracts a decoded optional signed integer value from a matched tag. */
inline std::int64_t optional_i64(const blueprint_reflected::ReflectedTag* record, bool& present) {
    const DecodedPropertyValue* document = decoded_document(record);
    present = false;
    if (document == nullptr) {
        return 0;
    }
    const ValueResult<std::int64_t> value = blueprint_value::node_to_i64(*document, 0U);
    if (!value) {
        return 0;
    }
    present = true;
    return *value;
}

/** Extracts a decoded optional unsigned integer value from a matched tag. */
inline std::uint64_t optional_u64(const blueprint_reflected::ReflectedTag* record, bool& present) {
    const DecodedPropertyValue* document = decoded_document(record);
    present = false;
    if (document == nullptr) {
        return 0U;
    }
    const ValueResult<std::uint64_t> value = blueprint_value::node_to_u64(*document, 0U);
    if (!value) {
        return 0U;
    }
    present = true;
    return *value;
}

/** Extracts a decoded optional boolean value from a matched tag. */
inline bool optional_bool(const blueprint_reflected::ReflectedTag* record, bool& present) {
    const DecodedPropertyValue* document = decoded_document(record);
    present = false;
    if (document == nullptr) {
        return false;
    }
    const ValueResult<bool> value = blueprint_value::node_to_bool(*document, 0U);
    if (!value) {
        return false;
    }
    present = true;
    return *value;
}

/** Extracts a decoded optional GUID value from a matched tag. */
inline Guid optional_guid(const blueprint_reflected::ReflectedTag* record, bool& present) {
    const DecodedPropertyValue* document = decoded_document(record);
    present = false;
    if (document == nullptr) {
        return {};
    }
    const ValueResult<Guid> value = blueprint_value::node_to_guid(*document, 0U);
    if (!value) {
        return {};
    }
    present = true;
    return *value;
}

/** Counts decoded array elements for a matched tag. */
inline std::uint32_t decoded_array_count(const blueprint_reflected::ReflectedTag* record) {
    const DecodedPropertyValue* document = decoded_document(record);
    if (document == nullptr || document->nodes.empty() ||
        document->nodes[0].kind != UASSET_VALUE_ARRAY) {
        return 0U;
    }
    return static_cast<std::uint32_t>(blueprint_value::child_nodes(*document, 0U).size());
}

/** Converts the private property frame read into the private reflected frame. */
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

/** Discovers one export's private reflected frame, preserving property discovery errors. */
inline ValueResult<blueprint_reflected::ReflectedFrame>
read_reflected_frame(const Package& package, std::uint32_t export_index) {
    ValueResult<ObjectPropertyFrameRead> read = read_export_property_frame(package, export_index);
    if (!read) {
        return std::unexpected(read.error());
    }
    return reflected_frame_from(*read);
}

} // namespace libuasset::c_api_blueprint_detail
