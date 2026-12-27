// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_objects_decode.h"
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
