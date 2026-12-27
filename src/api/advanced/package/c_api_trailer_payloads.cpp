// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/trailer.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/compressed_buffer.h"
#include "package/package.h"

namespace {

using libuasset::TrailerLookupEntry;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "trailer-payloads";
constexpr std::uint8_t GAccessLocal = 0U;
constexpr std::uint8_t GAccessReferenced = 1U;
constexpr std::uint8_t GAccessVirtualized = 2U;
constexpr std::int64_t GIndexNone = -1;
constexpr std::uint64_t GSizeNone = std::numeric_limits<std::uint64_t>::max();

/** Fills public entry metadata from an internal lookup entry. */
uasset_trailer_payload_entry_info to_public_entry(const TrailerLookupEntry& entry) {
    uasset_trailer_payload_entry_info result;
    std::memset(&result, 0, sizeof(result));
    result.struct_size = sizeof(result);
    result.access_mode = entry.access_mode;
    std::memcpy(result.identifier, entry.identifier.data(), sizeof(result.identifier));
    result.offset_in_file = entry.offset_in_file;
    result.compressed_size = entry.compressed_size;
    result.raw_size = entry.raw_size;
    result.flags = entry.flags;
    result.filter_flags = entry.filter_flags;
    result.is_local = entry.access_mode == GAccessLocal ? 1U : 0U;
    result.is_referenced = entry.access_mode == GAccessReferenced ? 1U : 0U;
    result.is_virtualized = entry.access_mode == GAccessVirtualized ? 1U : 0U;
    result.requires_external_source = entry.access_mode == GAccessLocal ? 0U : 1U;
    return result;
}

} // namespace

uasset_status uasset_package_get_trailer_payload_entry(const uasset_package* package,
                                                       uint32_t entry_index,
                                                       uasset_trailer_payload_entry_info* out,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            const libuasset::PackageTrailerInfo& trailer = package->package.trailer;
            if (!trailer.present || entry_index >= trailer.entries.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Trailer entry index is out of range or trailer is absent",
                                    GSection);
            }
            *out = to_public_entry(trailer.entries[entry_index]);
            return UASSET_OK;
        },
        GSection, "Unexpected trailer entry lookup failure");
}

uasset_status uasset_package_find_trailer_payload_by_id(const uasset_package* package,
                                                        const uint8_t* identifier,
                                                        uint8_t* out_found, uint32_t* out_index,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || identifier == nullptr || out_found == nullptr ||
                out_index == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, identifier and outputs are required", GSection);
            }
            const libuasset::PackageTrailerInfo& trailer = package->package.trailer;
            for (std::size_t index = 0U; index < trailer.entries.size(); ++index) {
                if (std::memcmp(trailer.entries[index].identifier.data(), identifier,
                                sizeof(TrailerLookupEntry::identifier)) == 0) {
                    *out_found = 1U;
                    *out_index = static_cast<uint32_t>(index);
                    return UASSET_OK;
                }
            }
            *out_found = 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected trailer identifier lookup failure");
}

uasset_status
uasset_package_validate_trailer_payloads(const uasset_package* package, uint32_t* out_entry_count,
                                         uint32_t* out_local_count, uint32_t* out_referenced_count,
                                         uint32_t* out_virtualized_count, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_entry_count == nullptr || out_local_count == nullptr ||
                out_referenced_count == nullptr || out_virtualized_count == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and all counters are required", GSection);
            }
            const libuasset::Package& source = package->package;
            const libuasset::PackageTrailerInfo& trailer = source.trailer;
            if (!trailer.present) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Package has no trailer",
                                    GSection);
            }
            std::vector<std::pair<std::uint64_t, std::uint64_t>> local_ranges;
            std::uint32_t local_count = 0U;
            std::uint32_t referenced_count = 0U;
            std::uint32_t virtualized_count = 0U;
            for (std::size_t index = 0U; index < trailer.entries.size(); ++index) {
                const TrailerLookupEntry& entry = trailer.entries[index];
                if (entry.access_mode == GAccessLocal) {
                    ++local_count;
                    if (entry.offset_in_file < 0) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                            "Local trailer payload offset is negative", GSection);
                    }
                    const std::uint64_t offset = static_cast<std::uint64_t>(entry.offset_in_file);
                    if (offset > trailer.payloads_data_length ||
                        entry.compressed_size > trailer.payloads_data_length - offset) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                            "Local trailer payload exceeds payload data region",
                                            GSection);
                    }
                    local_ranges.emplace_back(offset, offset + entry.compressed_size);
                    const std::span<const std::uint8_t> payload =
                        trailer.local_payload_view(source.original_bytes, entry);
                    if (payload.empty()) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                            "Local trailer payload range is invalid", GSection);
                    }
                    std::size_t consumed = 0U;
                    ValueResult<libuasset::CompressedBufferHeader> decoded =
                        libuasset::decode_compressed_buffer(payload, consumed);
                    if (!decoded) {
                        return set_error(error, decoded.error());
                    }
                    if (decoded->total_compressed_size != entry.compressed_size ||
                        decoded->total_raw_size != entry.raw_size) {
                        return tagged_error(
                            error, UASSET_ERROR_MALFORMED_STRUCTURE,
                            "Local trailer entry sizes disagree with its compressed buffer",
                            GSection);
                    }
                } else if (entry.access_mode == GAccessReferenced) {
                    ++referenced_count;
                    if (entry.offset_in_file < 0) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                            "Referenced trailer payload offset is negative",
                                            GSection);
                    }
                } else if (entry.access_mode == GAccessVirtualized) {
                    ++virtualized_count;
                    if (entry.offset_in_file != GIndexNone || entry.compressed_size != GSizeNone) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                            "Virtualized trailer entry lacks INDEX_NONE sentinels",
                                            GSection);
                    }
                } else {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "Trailer entry access mode is invalid", GSection);
                }
            }
            std::sort(local_ranges.begin(), local_ranges.end());
            for (std::size_t index = 1U; index < local_ranges.size(); ++index) {
                if (local_ranges[index].first < local_ranges[index - 1U].second) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "Local trailer payload ranges overlap", GSection);
                }
            }
            *out_entry_count = static_cast<uint32_t>(trailer.entries.size());
            *out_local_count = local_count;
            *out_referenced_count = referenced_count;
            *out_virtualized_count = virtualized_count;
            return UASSET_OK;
        },
        GSection, "Unexpected trailer payload validation failure");
}
