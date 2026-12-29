// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/reference_values.h>

#include <cstdint>
#include <span>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/reference_value_codec.h"
#include "property/typed_property_access.h"

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "reference-value";
constexpr std::size_t GGuidWordCount = 4U;

uasset_status report(uasset_error* error, uasset_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection);
}

Guid guid_from_words(const uint32_t words[GGuidWordCount]) noexcept {
    return Guid{words[0], words[1], words[2], words[3]};
}

} // namespace

uasset_status uasset_package_get_reference_property_value(uasset_package* package,
                                                          const uasset_tagged_stream_range* range,
                                                          uint32_t ordinal,
                                                          uasset_reference_property_value* out,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out == nullptr)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Package, range and output are required");
            const ValueResult<property_detail::DecodedReferenceProperty> decoded =
                property_detail::read_reference_property_value(
                    package->package, translate_tagged_range(*range), ordinal);
            if (!decoded)
                return set_error(error, decoded.error());
            uasset_reference_property_value result{};
            result.struct_size = sizeof(result);
            result.property_kind = decoded->property_kind;
            result.tag_generation =
                decoded->modern_tag ? UASSET_REFERENCE_TAG_MODERN : UASSET_REFERENCE_TAG_LEGACY;
            result.package_index = decoded->package_index;
            result.table_index = decoded->table_index;
            if (decoded->null_reference)
                result.reference_kind = UASSET_REFERENCE_NULL;
            else if (decoded->local_export)
                result.reference_kind = UASSET_REFERENCE_EXPORT;
            else if (decoded->imported_reference)
                result.reference_kind = UASSET_REFERENCE_IMPORT;
            else {
                result.reference_kind = UASSET_REFERENCE_INVALID;
                result.table_index = -1;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected reference value error");
}

uasset_status uasset_package_decode_lazy_guid_annotation(const uasset_package* package,
                                                         const uint8_t* data, size_t size,
                                                         uasset_lazy_guid_annotation* out,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out == nullptr)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Package, input and output are required");
            std::size_t consumed = 0U;
            const ValueResult<property_detail::DecodedLazyGuidAnnotation> decoded =
                property_detail::decode_lazy_guid_annotation(
                    package->package, std::span<const std::uint8_t>(data, size), consumed);
            if (!decoded)
                return set_error(error, decoded.error());
            uasset_lazy_guid_annotation result{};
            result.struct_size = sizeof(result);
            if (decoded->has_guid) {
                result.has_guid = 1U;
                result.guid_words[0] = decoded->guid.a;
                result.guid_words[1] = decoded->guid.b;
                result.guid_words[2] = decoded->guid.c;
                result.guid_words[3] = decoded->guid.d;
            }
            result.consumed = consumed;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected lazy GUID annotation error");
}

uasset_status uasset_package_encode_reference_value(const uasset_package* package,
                                                    int32_t package_index, uint8_t* out,
                                                    size_t size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Package, output and four output bytes are required");
            const Status encoded = property_detail::encode_reference_value(
                package->package, package_index, std::span<std::uint8_t>(out, size));
            if (!encoded)
                return set_error(error, encoded.error());
            return UASSET_OK;
        },
        GSection, "Unexpected reference value encode error");
}

uasset_status uasset_package_encode_lazy_guid_annotation(const uasset_package* package,
                                                         uint8_t has_guid,
                                                         const uint32_t guid_words[4], uint8_t* out,
                                                         size_t size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr || has_guid > 1U ||
                (has_guid != 0U && guid_words == nullptr))
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Package, GUID words and valid presence flag are required");
            const Guid guid = has_guid != 0U ? guid_from_words(guid_words) : Guid{};
            const Status encoded = property_detail::encode_lazy_guid_annotation(
                package->package, has_guid != 0U, guid, std::span<std::uint8_t>(out, size));
            if (!encoded)
                return set_error(error, encoded.error());
            return UASSET_OK;
        },
        GSection, "Unexpected lazy GUID annotation encode error");
}

uasset_status uasset_package_set_reference_property_value(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    uint32_t expected_property_kind, int32_t package_index, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || expected_property_kind == 0U ||
                expected_property_kind > UASSET_REFERENCE_PROPERTY_LAZY)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Package, range and a supported reference kind are required");
            const Status written = property_detail::write_reference_property_value(
                package->package, translate_tagged_range(*range), ordinal, expected_property_kind,
                package_index, false);
            if (!written)
                return set_error(error, written.error());
            return UASSET_OK;
        },
        GSection, "Unexpected reference property edit failure");
}

uasset_status uasset_package_set_lazy_reference_property_value_with_guid_proof(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    int32_t package_index, const uint32_t target_guid_words[4], uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || target_guid_words == nullptr)
                return report(error, UASSET_ERROR_INVALID_ARGUMENT,
                              "Package, range and target GUID proof are required");
            const Status written = property_detail::write_lazy_reference_property_value(
                package->package, translate_tagged_range(*range), ordinal, package_index,
                guid_from_words(target_guid_words));
            if (!written)
                return set_error(error, written.error());
            return UASSET_OK;
        },
        GSection, "Unexpected lazy reference retarget failure");
}
