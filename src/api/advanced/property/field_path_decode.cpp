// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/field_path.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/field_path_codec.h"
#include "property/typed_property_access.h"

struct uasset_field_path_value {
    uint32_t flags = 0;
    int32_t owner_package_index = 0;
    uasset_reference_kind owner_kind = UASSET_REFERENCE_NULL;
    int32_t owner_table_index = -1;
    std::vector<uasset_name_ref> segments;
    std::string path;
};

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "field-path-property";

uasset_reference_kind reference_kind(PackageIndexKind kind) noexcept {
    switch (kind) {
    case PackageIndexKind::null_reference:
        return UASSET_REFERENCE_NULL;
    case PackageIndexKind::local_export:
        return UASSET_REFERENCE_EXPORT;
    case PackageIndexKind::imported_reference:
        return UASSET_REFERENCE_IMPORT;
    default:
        return UASSET_REFERENCE_INVALID;
    }
}

std::unique_ptr<uasset_field_path_value>
make_field_path(const field_path_detail::DecodedFieldPath& decoded) {
    std::unique_ptr<uasset_field_path_value> value = std::make_unique<uasset_field_path_value>();
    if (decoded.owner_serialized)
        value->flags |= UASSET_FIELD_PATH_FLAG_OWNER_SERIALIZED;
    if (decoded.normalized_empty)
        value->flags |= UASSET_FIELD_PATH_FLAG_NORMALIZED_EMPTY;
    value->owner_package_index = decoded.owner_package_index;
    value->owner_kind = reference_kind(decoded.owner_kind);
    value->owner_table_index = decoded.owner_table_index;
    value->segments.reserve(decoded.segments.size());
    for (const NameRef& reference : decoded.segments)
        value->segments.push_back({reference.index, reference.number});
    value->path = decoded.path;
    return value;
}
} // namespace

uasset_status uasset_package_get_field_path_property(uasset_package* package,
                                                     const uasset_tagged_stream_range* range,
                                                     uint32_t ordinal,
                                                     uasset_field_path_value** out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, range and output are required", GSection);
            const PropertyStreamRange selected = translate_tagged_range(*range);
            const ValueResult<std::span<const std::uint8_t>> value =
                field_path_detail::locate_field_path_value(package->package, selected, ordinal);
            if (!value)
                return set_error(error, value.error());
            const ValueResult<field_path_detail::DecodedFieldPath> decoded =
                field_path_detail::decode_field_path_value(package->package, *value);
            if (!decoded)
                return set_error(error, decoded.error());
            *out = make_field_path(*decoded).release();
            return UASSET_OK;
        },
        GSection, "Unexpected FieldPath property error");
}

uasset_status uasset_package_encode_field_path_value(const uasset_package* package,
                                                     const uasset_field_path_spec* value,
                                                     uint8_t** out_data, size_t* out_size,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || value == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, field path description and outputs are required",
                                    GSection);
            }
            if (value->struct_size != 0U && value->struct_size < sizeof(uasset_field_path_spec)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "uasset_field_path_spec.struct_size is too small", GSection);
            }
            if (value->segment_count != 0U && value->segments == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "FieldPath segment count is invalid or exceeds limits",
                                    GSection);
            }
            const Status count_status = field_path_detail::validate_field_path_segment_count(
                package->package, value->segment_count);
            if (!count_status)
                return set_error(error, count_status.error());
            std::vector<NameRef> segments;
            segments.reserve(value->segment_count);
            for (std::uint32_t index = 0U; index < value->segment_count; ++index) {
                const uasset_name_ref& segment = value->segments[index];
                segments.push_back({segment.index, segment.number});
            }
            field_path_detail::FieldPathSpec spec;
            spec.owner_package_index = value->owner_package_index;
            spec.segments = segments;
            const ValueResult<std::vector<uint8_t>> encoded =
                field_path_detail::encode_field_path_value(package->package, spec);
            if (!encoded)
                return set_error(error, encoded.error());
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "FieldPath output allocation failed", GSection, error);
        },
        GSection, "Unexpected FieldPath encode error");
}

uasset_status uasset_field_path_get_view(const uasset_field_path_value* value,
                                         uasset_field_path_view* out, uasset_error* error) {
    if (value == nullptr || out == nullptr)
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "FieldPath value and output are required", GSection);
    uasset_field_path_view view{};
    view.struct_size = sizeof(view);
    view.flags = value->flags;
    view.owner_package_index = value->owner_package_index;
    view.owner_reference_kind = value->owner_kind;
    view.owner_table_index = value->owner_table_index;
    view.segment_count = static_cast<uint32_t>(value->segments.size());
    view.segments = value->segments.empty() ? nullptr : value->segments.data();
    view.path = value->path.c_str();
    view.path_length = value->path.size();
    *out = view;
    if (error != nullptr)
        uasset_error_clear(error);
    return UASSET_OK;
}

void uasset_field_path_release(uasset_field_path_value* value) {
    delete value;
}

uasset_status uasset_package_field_path_owner_serialized(const uasset_package* package,
                                                         uint8_t* out_serialized,
                                                         uasset_error* error) {
    if (package == nullptr || out_serialized == nullptr)
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Package and output are required",
                            GSection);
    *out_serialized = field_path_detail::field_path_owner_serialized(package->package) ? 1U : 0U;
    if (error != nullptr)
        uasset_error_clear(error);
    return UASSET_OK;
}
