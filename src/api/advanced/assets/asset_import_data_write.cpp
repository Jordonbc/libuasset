#include <libuasset/advanced/assets/material_asset_readers.h>

#include <cstddef>
#include <cstdint>
#include <span>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/asset_payload_write.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::asset_write_detail;

namespace {

constexpr const char* GSection = "asset-import-data-write";

/** Validates one complete serialized JSON FString wire span in package order. */
uasset_status validate_json_fstring_wire(const Package& package, const std::uint8_t* data,
                                     std::size_t size, uasset_error* error) {
    if (data == nullptr || size == 0U) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "A present AssetImportData JSON FString wire is required", GSection);
    }
    BinaryReader reader(std::span<const std::uint8_t>(data, size), package.byte_swapped);
    const ValueResult<FString> parsed = reader.read_fstring(package.limits);
    if (!parsed) {
        return set_error(error, parsed.error());
    }
    if (!reader.at_end()) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "AssetImportData JSON FString wire has trailing bytes", GSection);
    }
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_encode_asset_import_data_payload(const uasset_package* package,
                                                      const uasset_asset_import_data_payload_desc* desc,
                                                      std::uint8_t** out_data,
                                                      std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, AssetImportData description and outputs are required",
                                    GSection);
            }
            if (desc->struct_size != sizeof(uasset_asset_import_data_payload_desc)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid AssetImportData payload descriptor size", GSection);
            }
            if (desc->has_json_blob_gate > 1U || desc->is_class_default_object > 1U ||
                desc->has_lazy_guid > 1U || desc->reserved != 0U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "AssetImportData flags must be 0 or 1 with zero padding",
                                    GSection);
            }
            const uasset_status marker = validate_lazy_marker_fields(
                desc->is_class_default_object, desc->has_lazy_guid, desc->lazy_guid_words, error);
            if (marker != UASSET_OK) {
                return marker;
            }
            const std::uint8_t* prefix = nullptr;
            std::size_t prefix_size = 0U;
            if (desc->has_json_blob_gate != 0U) {
                const uasset_status valid = validate_json_fstring_wire(
                    package->package, desc->json_string_wire, desc->json_string_wire_size, error);
                if (valid != UASSET_OK) {
                    return valid;
                }
                prefix = desc->json_string_wire;
                prefix_size = desc->json_string_wire_size;
            } else if (desc->json_string_wire != nullptr || desc->json_string_wire_size != 0U) {
                return tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "AssetImportData JSON bytes cannot be supplied when the gate is clear",
                    GSection);
            }
            const bool include_marker = desc->is_class_default_object == 0U;
            return compose_asset_object_payload(
                package, desc->stream, include_marker, desc->has_lazy_guid != 0U,
                desc->lazy_guid_words, prefix, prefix_size, nullptr, 0U, out_data, out_size, error);
        },
        GSection, "Unexpected AssetImportData payload encode error");
}

uasset_status uasset_package_encode_asset_user_data_payload(const uasset_package* package,
                                                    const uasset_data_asset_payload_desc* desc,
                                                    std::uint8_t** out_data, std::size_t* out_size,
                                                    uasset_error* error) {
    return uasset_package_encode_data_asset_payload(package, desc, out_data, out_size, error);
}
