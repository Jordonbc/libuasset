// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/compact_string.h>

#include <cstdlib>
#include <cstring>

#include "api/common/c_api_tagged_internal.h"
#include "property/compact_string_property_codec.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::property_detail;

namespace {

constexpr const char* GSection = "compact-string-property";

} // namespace

uasset_status uasset_package_get_compact_string_property(uasset_package* package,
                                                         const uasset_tagged_stream_range* range,
                                                         uint32_t ordinal, uint32_t* out_encoding,
                                                         uint8_t** out_bytes, size_t* out_size,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out_encoding || !out_bytes || !out_size)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, range or compact string output", GSection);
            const ValueResult<CompactStringProperty> field = read_compact_string_property(
                package->package, translate_tagged_range(*range), ordinal);
            if (!field)
                return set_error(error, field.error());
            uint8_t* output = nullptr;
            if (!field->bytes.empty()) {
                output = static_cast<uint8_t*>(std::malloc(field->bytes.size()));
                if (!output)
                    return tagged_error(error, UASSET_ERROR_INTERNAL,
                                        "Compact string allocation failed", GSection);
                std::memcpy(output, field->bytes.data(), field->bytes.size());
            }
            *out_size = field->bytes.size();
            *out_encoding = field->encoding;
            *out_bytes = output;
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_package_set_compact_string_property(uasset_package* package,
                                                         const uasset_tagged_stream_range* range,
                                                         uint32_t ordinal, uint32_t encoding,
                                                         const uint8_t* bytes, size_t size,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || (!bytes && size != 0) ||
                (encoding != UASSET_COMPACT_STRING_UTF8 && encoding != UASSET_COMPACT_STRING_ANSI))
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid package, range, bytes or encoding", GSection);
            const Status changed = write_compact_string_property(
                package->package, translate_tagged_range(*range), ordinal, encoding,
                size == 0 ? std::span<const uint8_t>{} : std::span<const uint8_t>{bytes, size});
            if (!changed) {
                const Error& failure = changed.error();
                if (failure.category == ErrorCategory::invalid_argument)
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        failure.message.c_str(), GSection);
                return set_error(error, failure);
            }
            return UASSET_OK;
        },
        GSection);
}
