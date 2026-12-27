// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <new>
#include <stdexcept>

#include "api/common/c_api_internal.h"
#include "property/properties.h"
#include "property/typed_property_access.h"
#include <libuasset/advanced/property/fixed_containers.h>
#include <libuasset/advanced/property/tagged.h>

namespace libuasset {
enum class ContainerLeafMode;
}

namespace libuasset::c_api_detail {

struct ParsedTaggedExport {
    std::span<const uint8_t> payload;
    TaggedPropertyStream stream;
};

/** Translates the public tagged range into the private parser range at the C boundary. */
inline libuasset::PropertyStreamRange
translate_tagged_range(const uasset_tagged_stream_range& range) noexcept {
    libuasset::PropertyStreamRange translated{};
    translated.offset = range.offset;
    translated.length = range.length;
    translated.export_index = range.export_index;
    translated.class_stream = range.class_stream;
    return translated;
}

/** Shared range/framing validation for discovery and typed property access. */
ValueResult<ParsedTaggedExport> parse_tagged_export(const Package& package,
                                                    const uasset_tagged_stream_range& range);

/** Build a snapshot from an already validated and terminated parse. Call
 * inside guard_tagged_operation, and commit caller outputs only on success. */
uasset_status snapshot_tagged_properties(const TaggedPropertyStream& stream, std::uint64_t base,
                                         uasset_tagged_property_list** out_list,
                                         uasset_error* error);

/** Report an error without allocating when returning through the C ABI. */
uasset_status tagged_error(uasset_error* error, uasset_status code, const char* description,
                           const char* section = "tagged-property") noexcept;

/** Converts and applies one fixed-leaf replacement through the shared container seam. */
uasset_status set_fixed_container_leaf(uasset_package* package,
                                       const uasset_tagged_stream_range* range,
                                       std::uint32_t ordinal, std::uint32_t node_index,
                                       const uasset_fixed_container_leaf* replacement,
                                       uasset_error* error, libuasset::ContainerLeafMode mode);

/** Translate any operation failure that can't cross a C boundary. */
template <typename Operation>
uasset_status
guard_tagged_operation(uasset_error* error, Operation op, const char* section = "tagged-property",
                       const char* unexpected = "Unexpected tagged property error") noexcept {
    if (error != nullptr)
        uasset_error_clear(error);
    try {
        return op();
    } catch (const std::bad_alloc&) {
        return tagged_error(error, UASSET_ERROR_INTERNAL, "Allocation failed", section);
    } catch (const std::length_error&) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Tagged stream exceeds supported bounds", section);
    } catch (...) {
        return tagged_error(error, UASSET_ERROR_INTERNAL, unexpected, section);
    }
}

} // namespace libuasset::c_api_detail
