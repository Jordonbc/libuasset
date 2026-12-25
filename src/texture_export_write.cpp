#include "libuasset/libuasset_texture_readers.h"

#include <cstddef>
#include <cstdint>
#include <vector>

#include "asset_payload_write.h"
#include "binary_io.h"
#include "c_api_internal.h"
#include "c_api_tagged_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::asset_write_detail;

namespace {

constexpr const char* GSection = "texture-export-write";
constexpr std::size_t GStripFlagsBytes = 2U;

lu_status invalid(lu_error* error, const char* message) {
    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, message, GSection);
}

} // namespace

lu_status lu_package_encode_texture_export_payload(const lu_package* package,
                                                   const lu_texture_export_write_desc* desc,
                                                   std::uint8_t** out_data, std::size_t* out_size,
                                                   lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return invalid(error, "Package, texture description and outputs are required");
            }
            if (desc->struct_size != sizeof(lu_texture_export_write_desc) ||
                desc->is_texture2d > 1U || desc->exposed_to_cooked_path > 1U ||
                desc->is_class_default_object > 1U || desc->has_lazy_guid > 1U ||
                desc->reserved[0] != 0U || desc->reserved[1] != 0U) {
                return invalid(error, "Invalid texture payload descriptor size, flags or padding");
            }
            if (desc->exposed_to_cooked_path != 0U) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_COOKED,
                                    "Cooked texture path is outside uncooked serialization scope",
                                    GSection);
            }
            if (desc->opaque_tail_size != 0U && desc->opaque_tail == nullptr) {
                return invalid(error, "Texture opaque tail bytes are missing");
            }
            const lu_status marker = validate_lazy_marker_fields(
                desc->is_class_default_object, desc->has_lazy_guid, desc->lazy_guid_words, error);
            if (marker != LU_OK)
                return marker;
            BinaryWriter tail_writer(package->package.byte_swapped);
            tail_writer.write_u8(desc->global_strip_flags);
            tail_writer.write_u8(desc->class_strip_flags);
            if (desc->is_texture2d != 0U)
                tail_writer.write_bool32(false);
            if (desc->opaque_tail_size != 0U) {
                tail_writer.write_bytes(
                    std::span<const std::uint8_t>(desc->opaque_tail, desc->opaque_tail_size));
            }
            const bool include_marker = desc->is_class_default_object == 0U;
            return compose_asset_object_payload(
                package, desc->stream, include_marker, desc->has_lazy_guid != 0U,
                desc->lazy_guid_words, nullptr, 0U, tail_writer.bytes().data(),
                tail_writer.bytes().size(), out_data, out_size, error);
        },
        GSection, "Unexpected texture export payload encode error");
}