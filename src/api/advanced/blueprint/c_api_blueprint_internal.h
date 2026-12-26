#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_objects_decode.h"
#include "blueprint/blueprint_variable.h"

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

/** Finds a matched reflected tag by Blueprint field identity. */
inline const blueprint_reflected::ReflectedTag*
find_field_tag(const libuasset::blueprint_objects::DecodedObject& object, std::uint32_t field_id) {
    return blueprint_reflected::find_tag(object.reflected, field_id);
}

} // namespace libuasset::c_api_blueprint_detail
