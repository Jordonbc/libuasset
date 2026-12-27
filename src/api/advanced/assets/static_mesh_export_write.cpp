// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/static_mesh_reader.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "api/advanced/assets/c_api_asset_payload_write_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/asset_wire_codecs.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "static-mesh-export-write";
constexpr std::size_t GReservedCount = 3U;

/** Validates the StaticMesh descriptor fields and composes its native tail. */
uasset_status encode_static_mesh(const uasset_package* package,
                                 const uasset_static_mesh_export_write_desc& desc,
                                 std::uint8_t** out_data, std::size_t* out_size,
                                 uasset_error* error) {
    bool reserved_zero = true;
    for (std::size_t index = 0U; index < GReservedCount; ++index) {
        if (desc.reserved[index] != 0U)
            reserved_zero = false;
    }
    if (desc.struct_size != sizeof(uasset_static_mesh_export_write_desc) || !reserved_zero ||
        desc.has_nav_collision_ref > 1U || desc.is_class_default_object > 1U ||
        desc.has_lazy_guid > 1U) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid StaticMesh payload descriptor size, flags or padding",
                            GSection);
    }
    if (desc.has_nav_collision_ref == 0U && desc.nav_collision_ref != 0) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "NavCollision reference supplied while the gate is clear", GSection);
    }
    if (desc.opaque_tail_size != 0U && desc.opaque_tail == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "StaticMesh opaque tail bytes are missing", GSection);
    }
    const uasset_status marker = validate_lazy_marker_fields(
        desc.is_class_default_object, desc.has_lazy_guid, desc.lazy_guid_words, error);
    if (marker != UASSET_OK)
        return marker;
    asset_wire::StaticMeshNativeWriteDesc translated;
    translated.global_strip_flags = desc.global_strip_flags;
    translated.class_strip_flags = desc.class_strip_flags;
    translated.body_setup_ref = desc.body_setup_ref;
    translated.has_nav_collision_ref = desc.has_nav_collision_ref != 0U;
    translated.nav_collision_ref = desc.nav_collision_ref;
    for (std::size_t word = 0U; word < 4U; ++word) {
        translated.lighting_guid_words[word] = desc.lighting_guid_words[word];
    }
    if (desc.opaque_tail_size != 0U) {
        translated.opaque_tail =
            std::span<const std::uint8_t>(desc.opaque_tail, desc.opaque_tail_size);
    }
    const ValueResult<std::vector<std::uint8_t>> tail = asset_wire::encode_static_mesh_native_tail(
        package->package.byte_swapped, translated, GSection);
    if (!tail)
        return set_error(error, tail.error());
    const bool include_marker = desc.is_class_default_object == 0U;
    return compose_asset_object_payload(package, desc.stream, include_marker,
                                        desc.has_lazy_guid != 0U, desc.lazy_guid_words, nullptr, 0U,
                                        tail->data(), tail->size(), out_data, out_size, error);
}

} // namespace

uasset_status uasset_package_encode_static_mesh_export_payload(
    const uasset_package* package, const uasset_static_mesh_export_write_desc* desc,
    std::uint8_t** out_data, std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, StaticMesh description and outputs are required",
                                    GSection);
            }
            return encode_static_mesh(package, *desc, out_data, out_size, error);
        },
        GSection, "Unexpected StaticMesh export payload encode error");
}
