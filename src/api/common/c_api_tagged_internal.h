#pragma once

#include <new>
#include <stdexcept>

#include "api/common/c_api_internal.h"
#include "property/properties.h"
#include <libuasset/advanced/property/tagged.h>

namespace libuasset::c_api_detail {

struct ParsedTaggedExport {
    std::span<const uint8_t> payload;
    TaggedPropertyStream stream;
};

/** Shared range/framing validation for discovery and typed property access. */
ValueResult<ParsedTaggedExport> parse_tagged_export(const Package& package,
                                                    const lu_tagged_stream_range& range);

/** Build a snapshot from an already validated and terminated parse. Call
 * inside guard_tagged_operation, and commit caller outputs only on success. */
lu_status snapshot_tagged_properties(const TaggedPropertyStream& stream, std::uint64_t base,
                                     lu_tagged_property_list** out_list, lu_error* error);

/** Report an error without allocating when returning through the C ABI. */
lu_status tagged_error(lu_error* error, lu_status code, const char* description,
                       const char* section = "tagged-property") noexcept;

/** Translate any operation failure that can't cross a C boundary. */
template <typename Operation>
lu_status
guard_tagged_operation(lu_error* error, Operation op, const char* section = "tagged-property",
                       const char* unexpected = "Unexpected tagged property error") noexcept {
    if (error != nullptr)
        lu_error_clear(error);
    try {
        return op();
    } catch (const std::bad_alloc&) {
        return tagged_error(error, LU_ERROR_INTERNAL, "Allocation failed", section);
    } catch (const std::length_error&) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Tagged stream exceeds supported bounds", section);
    } catch (...) {
        return tagged_error(error, LU_ERROR_INTERNAL, unexpected, section);
    }
}

} // namespace libuasset::c_api_detail
