#include <libuasset/advanced/property/scalar_property.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>

#include "api/common/c_api_tagged_internal.h"
#include "core/numeric_types.h"
#include <libuasset/advanced/property/bool.h>
#include <libuasset/advanced/property/name_property.h>
#include <libuasset/advanced/property/object_properties.h>

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr char GSection[] = "export-scalar";
/** Maximum encoded length of a proved scalar tag and value.
 *
 * The widest supported tag is a modern plain node (8 + 12 + 4 + 1),
 * plus optional array index (4), GUID (16), both declared extensions (10),
 * and at most eight value bytes. Legacy plain tags are smaller.
 */
constexpr std::size_t GMaxScalarWireBytes = 64U;

/** Owned scalar identity and exact bytes from one authoritative frame. */
struct ScalarBinding {
    lu_tagged_stream_range range{};
    lu_scalar_property_info info{};
    std::uint8_t previous_size = 0;
    std::array<std::uint8_t, GMaxScalarWireBytes> previous{};
};

/** Compare raw FName index and number without formatting. */
bool same_name(lu_name_ref a, lu_name_ref b) noexcept {
    return a.index == b.index && a.number == b.number;
}

/** Select a scalar codec by exact stored type, never by Size or a fallback.
 *
 * The existing version-aware codec validates the complete stored type shape,
 * flags, width and value before returning a typed result.
 */
ValueResult<lu_scalar_property_kind> classify_scalar(const Package& package,
                                                     const lu_tagged_property_info& tag) {
    if (tag.root_type.number != 0 || tag.skipped_serialize || tag.binary_or_native_serialize ||
        tag.has_unknown_flags) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported stored scalar", GSection));
    }
    const ValueResult<std::string> type =
        resolve_name_ref(package, NameRef{tag.root_type.index, tag.root_type.number});
    if (!type) {
        return std::unexpected(type.error());
    }
    if (numeric_type(*type)) {
        return LU_SCALAR_PROPERTY_NUMERIC;
    }
    if (*type == "BoolProperty") {
        return LU_SCALAR_PROPERTY_BOOL;
    }
    if (*type == "NameProperty") {
        return LU_SCALAR_PROPERTY_NAME;
    }
    return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                      "No automatic scalar codec for the stored tag type",
                                      GSection));
}

/** Decode one proved scalar and capture the original encoded tag and value. */
lu_status read_scalar(lu_package* package, std::uint32_t export_index, std::uint32_t ordinal,
                      ScalarBinding& binding, lu_error* error) {
    lu_object_property_frame frame{};
    lu_tagged_property_list* raw = nullptr;
    const lu_status framed =
        lu_package_read_export_properties(package, export_index, &frame, &raw, error);
    if (framed != LU_OK) {
        return framed;
    }
    const std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)> list(
        raw, lu_tagged_property_list_release);
    lu_tagged_property_info tag{};
    if (const lu_status rc = lu_tagged_property_list_get(list.get(), ordinal, &tag, error);
        rc != LU_OK) {
        return rc;
    }
    const ValueResult<lu_scalar_property_kind> family = classify_scalar(package->package, tag);
    if (!family) {
        return set_error(error, family.error());
    }
    lu_scalar_property_info result{};
    result.struct_size = sizeof(result);
    result.export_index = export_index;
    result.ordinal = ordinal;
    result.tag = tag;
    result.value.struct_size = sizeof(result.value);
    result.value.kind = *family;

    lu_status rc;
    switch (*family) {
    case LU_SCALAR_PROPERTY_NUMERIC:
        result.value.value.numeric = {};
        rc = lu_package_get_numeric_property(package, &frame.stream, ordinal,
                                             &result.value.value.numeric, error);
        break;
    case LU_SCALAR_PROPERTY_BOOL:
        result.value.value.boolean = 0;
        rc = lu_package_get_bool_property(package, &frame.stream, ordinal,
                                          &result.value.value.boolean, error);
        break;
    case LU_SCALAR_PROPERTY_NAME:
        result.value.value.name = {};
        rc = lu_package_get_name_property(package, &frame.stream, ordinal, &result.value.value.name,
                                          error);
        break;
    default:
        return tagged_error(error, LU_ERROR_INTERNAL, "Unknown scalar dispatch family", GSection);
    }
    if (rc != LU_OK) {
        return rc;
    }

    // Bind the complete authoritative header, including any property GUID
    // and extensions, plus the inline or immediately following value. No
    // semantic comparison (float equality, formatted FNames, etc.) is used.
    const std::uint8_t* payload = nullptr;
    std::size_t size = 0;
    rc = lu_package_get_export_payload(package, export_index, &payload, &size, error);
    if (rc != LU_OK) {
        return rc;
    }
    if (!payload || tag.tag_size == 0 || tag.tag_offset > size ||
        tag.tag_size > size - tag.tag_offset) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Decoded scalar does not have a bounded tag span", GSection);
    }
    const std::uint64_t tag_end = tag.tag_offset + tag.tag_size;
    if ((*family == LU_SCALAR_PROPERTY_BOOL && tag.has_value_bytes) ||
        (*family != LU_SCALAR_PROPERTY_BOOL &&
         (!tag.has_value_bytes || tag.value_offset != tag_end || tag.value_size == 0 ||
          tag.value_size > size - tag_end))) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Decoded scalar does not have a bounded value span", GSection);
    }
    if (tag.tag_size > binding.previous.size() ||
        tag.value_size > binding.previous.size() - tag.tag_size) {
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Decoded scalar exceeds the supported fixed wire span", GSection);
    }
    binding.previous_size = static_cast<std::uint8_t>(tag.tag_size + tag.value_size);
    std::memcpy(binding.previous.data(), payload + static_cast<std::size_t>(tag.tag_offset),
                binding.previous_size);
    binding.range = frame.stream;
    std::memcpy(&binding.info, &result, sizeof(result));
    return LU_OK;
}

/** Confirm the same scalar still occupies the original position. */
bool same_stored_scalar(const ScalarBinding& original, const ScalarBinding& now) noexcept {
    const lu_tagged_property_info& a = original.info.tag;
    const lu_tagged_property_info& b = now.info.tag;
    return original.info.value.kind == now.info.value.kind && same_name(a.name, b.name) &&
           same_name(a.root_type, b.root_type) && a.tag_offset == b.tag_offset &&
           a.tag_size == b.tag_size && a.value_offset == b.value_offset &&
           a.value_size == b.value_size && a.array_index == b.array_index &&
           a.has_array_index == b.has_array_index && a.modern == b.modern && a.flags == b.flags &&
           original.previous_size == now.previous_size && original.previous == now.previous;
}
} // namespace

/** Opaque C snapshot of the typed result and its originating owner. */
struct lu_scalar_property_snapshot {
    libuasset::c_api_detail::PackageEditOwnerToken owner;
    ScalarBinding binding;
};

lu_status lu_package_read_export_scalar(lu_package* package, uint32_t export_index,
                                        uint32_t ordinal, lu_scalar_property_snapshot** out,
                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !out) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing package or scalar output", GSection);
            }
            std::unique_ptr<lu_scalar_property_snapshot> result =
                std::make_unique<lu_scalar_property_snapshot>();
            const lu_status status =
                read_scalar(package, export_index, ordinal, result->binding, error);
            if (status != LU_OK) {
                return status;
            }
            result->owner = capture_package_edit_owner(*package);
            *out = result.release();
            return LU_OK;
        },
        GSection);
}

lu_status lu_scalar_property_snapshot_get_info(const lu_scalar_property_snapshot* snapshot,
                                               lu_scalar_property_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!snapshot || !out) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing scalar snapshot or output", GSection);
            }
            std::memcpy(out, &snapshot->binding.info, sizeof(*out));
            return LU_OK;
        },
        GSection);
}

lu_status lu_package_set_export_scalar(lu_package* package,
                                       const lu_scalar_property_snapshot* snapshot,
                                       const lu_scalar_property_value* replacement,
                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !snapshot || !replacement ||
                replacement->struct_size != sizeof(*replacement)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing or invalid scalar snapshot or replacement", GSection);
            }
            if (!matches_package_edit_owner(*package, snapshot->owner)) {
                return tagged_error(error, LU_ERROR_PRESERVATION,
                                    "Scalar snapshot does not belong to this live package",
                                    GSection);
            }
            const lu_scalar_property_info& original = snapshot->binding.info;
            ScalarBinding current;
            const lu_status rc =
                read_scalar(package, original.export_index, original.ordinal, current, error);
            if (rc != LU_OK) {
                return rc;
            }
            if (!same_stored_scalar(snapshot->binding, current)) {
                return tagged_error(error, LU_ERROR_PRESERVATION,
                                    "Stored scalar changed; rediscover it before editing",
                                    GSection);
            }
            if (replacement->kind != current.info.value.kind) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Replacement scalar kind does not match the stored tag",
                                    GSection);
            }
            switch (current.info.value.kind) {
            case LU_SCALAR_PROPERTY_NUMERIC:
                return lu_package_set_numeric_property(package, &current.range, original.ordinal,
                                                       &replacement->value.numeric, error);
            case LU_SCALAR_PROPERTY_BOOL:
                return lu_package_set_bool_property(package, &current.range, original.ordinal,
                                                    replacement->value.boolean, error);
            case LU_SCALAR_PROPERTY_NAME:
                return lu_package_set_name_property(package, &current.range, original.ordinal,
                                                    replacement->value.name, error);
            default:
                return tagged_error(error, LU_ERROR_INTERNAL, "Unknown scalar dispatch family",
                                    GSection);
            }
        },
        GSection);
}

void lu_scalar_property_snapshot_release(lu_scalar_property_snapshot* snapshot) {
    delete snapshot;
}
