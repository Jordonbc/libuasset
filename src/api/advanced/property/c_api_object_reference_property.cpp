// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/object_reference_property.h>

#include "api/common/c_api_tagged_internal.h"
#include "property/reference_value_codec.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {
constexpr const char* GSection = "object-reference-property";
// Pin the documented stock package variant; accepting a future library target
// version should not silently broaden this codec.
constexpr int32_t GSupportedLegacy = -9;
constexpr int32_t GSupportedUE4 = 522;
constexpr int32_t GSupportedUE5 = 1018;
constexpr int32_t GSupportedLicensee = 0;

bool stock_version(const PackageFileVersion& version) noexcept {
    return version.legacy_file_version == GSupportedLegacy && version.ue4 == GSupportedUE4 &&
           version.ue5 == GSupportedUE5 && version.licensee == GSupportedLicensee;
}

uasset_status object_kind(uint32_t reference_kind, uint32_t& out) noexcept {
    switch (reference_kind) {
    case static_cast<uint32_t>(property_detail::ReferenceFieldKind::object):
        out = UASSET_OBJECT_REF_PROPERTY_HARD;
        return UASSET_OK;
    case static_cast<uint32_t>(property_detail::ReferenceFieldKind::weak):
        out = UASSET_OBJECT_REF_PROPERTY_WEAK;
        return UASSET_OK;
    case static_cast<uint32_t>(property_detail::ReferenceFieldKind::lazy):
        out = UASSET_OBJECT_REF_PROPERTY_LAZY;
        return UASSET_OK;
    default:
        return UASSET_ERROR_UNSUPPORTED_OPERATION;
    }
}

uasset_reference_kind
reference_kind(const property_detail::DecodedReferenceProperty& decoded) noexcept {
    if (decoded.null_reference)
        return UASSET_REFERENCE_NULL;
    if (decoded.local_export)
        return UASSET_REFERENCE_EXPORT;
    if (decoded.imported_reference)
        return UASSET_REFERENCE_IMPORT;
    return UASSET_REFERENCE_INVALID;
}
} // namespace

uasset_status uasset_package_get_object_ref_property(uasset_package* package,
                                                     const uasset_tagged_stream_range* range,
                                                     uint32_t ordinal,
                                                     uasset_object_ref_property_value* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range || !out)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Missing package, range or reference output", GSection);
            if (!stock_version(package->package.summary.versions))
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_VERSION,
                                    "Object-reference property requires stock UE5.9", GSection);
            const ValueResult<property_detail::DecodedReferenceProperty> decoded =
                property_detail::read_stock_modern_reference_property_value(
                    package->package, translate_tagged_range(*range), ordinal);
            if (!decoded)
                return set_error(error, decoded.error());
            uint32_t kind = 0U;
            if (object_kind(decoded->property_kind, kind) != UASSET_OK)
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Tag is not a supported package-index reference", GSection);
            uasset_object_ref_property_value value{};
            value.property_kind = kind;
            value.package_index = decoded->package_index;
            value.reference_kind = reference_kind(*decoded);
            value.table_index =
                value.reference_kind == UASSET_REFERENCE_INVALID ? -1 : decoded->table_index;
            *out = value;
            return UASSET_OK;
        },
        GSection);
}

uasset_status uasset_package_set_object_ref_property(uasset_package* package,
                                                     const uasset_tagged_stream_range* range,
                                                     uint32_t ordinal,
                                                     uint32_t expected_property_kind,
                                                     int32_t package_index, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !range ||
                (expected_property_kind != UASSET_OBJECT_REF_PROPERTY_HARD &&
                 expected_property_kind != UASSET_OBJECT_REF_PROPERTY_WEAK &&
                 expected_property_kind != UASSET_OBJECT_REF_PROPERTY_LAZY))
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid package, range or requested reference kind", GSection);
            if (!stock_version(package->package.summary.versions))
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_VERSION,
                                    "Object-reference property requires stock UE5.9", GSection);
            const ValueResult<property_detail::DecodedReferenceProperty> original =
                property_detail::read_stock_modern_reference_property_value(
                    package->package, translate_tagged_range(*range), ordinal);
            if (!original)
                return set_error(error, original.error());
            uint32_t stored_kind = 0U;
            if (object_kind(original->property_kind, stored_kind) != UASSET_OK ||
                expected_property_kind != stored_kind)
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Requested reference kind does not match its tag", GSection);
            const bool allow_lazy_retarget = false;
            const bool lazy = original->property_kind ==
                              static_cast<uint32_t>(property_detail::ReferenceFieldKind::lazy);
            const Status written = property_detail::write_reference_property_value(
                package->package, translate_tagged_range(*range), ordinal, original->property_kind,
                package_index, allow_lazy_retarget);
            if (!written) {
                const Error& failure = written.error();
                if (failure.category == ErrorCategory::unsupported_operation && lazy)
                    return tagged_error(
                        error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "A lazy reference can only be cleared; retargeting needs GUID proof",
                        GSection);
                if (failure.category == ErrorCategory::invalid_argument)
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Replacement index is outside the same package tables",
                                        GSection);
                return set_error(error, failure);
            }
            return UASSET_OK;
        },
        GSection);
}
