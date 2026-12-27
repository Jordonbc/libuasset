// SPDX-License-Identifier: MPL-2.0

#include "assets/material_record_codec.h"

#include <span>
#include <vector>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "property/properties.h"

namespace libuasset::asset_write_detail {

ValueResult<std::vector<std::uint8_t>>
encode_material_cached_stream(const Package& package, const MaterialCachedStreamInput& input,
                              const char* section) {
    if (!input.has_saved_cached_data_gate) {
        if (input.saved_cached_data || input.cached_struct_stream != nullptr ||
            input.cached_struct_stream_size != 0U) {
            return std::unexpected(make_error(
                ErrorCategory::invalid_argument,
                "Cached-data bool or stream supplied while gate is clear", section));
        }
        return std::vector<std::uint8_t>{};
    }
    if (!input.saved_cached_data) {
        if (input.cached_struct_stream != nullptr || input.cached_struct_stream_size != 0U) {
            return std::unexpected(make_error(
                ErrorCategory::invalid_argument,
                "Cached stream supplied while saved-cached-data bool is zero", section));
        }
        BinaryWriter writer(package.byte_swapped);
        writer.write_bool32(false);
        return writer.take_bytes();
    }
    if (input.cached_struct_stream == nullptr || input.cached_struct_stream_size == 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Saved cached-data bool requires a tagged struct stream",
                                          section));
    }
    const std::span<const std::uint8_t> bytes(input.cached_struct_stream,
                                              input.cached_struct_stream_size);
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    const ValueResult<TaggedPropertyStream> parsed = parse_tagged_property_stream(
        bytes, false, versions, package.names, package.limits, diagnostics, package.byte_swapped,
        false);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->consumed_size != bytes.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Cached material stream has trailing bytes", section));
    }
    BinaryWriter writer(package.byte_swapped);
    writer.write_bool32(true);
    writer.write_bytes(bytes);
    return writer.take_bytes();
}

} // namespace libuasset::asset_write_detail
