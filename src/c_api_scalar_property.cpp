#include "libuasset/libuasset_scalar_property.h"

#include <array>
#include <cstring>
#include <memory>

#include "c_api_tagged_internal.h"
#include "libuasset/libuasset_bool.h"
#include "libuasset/libuasset_name_property.h"
#include "libuasset/libuasset_object_properties.h"
#include "numeric_types.h"

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr char kSection[] = "export-scalar";
// The widest supported stored tag is a modern plain node (8 + 12 + 4 + 1),
// plus optional array index (4), GUID (16), both declared extensions (10),
// and at most eight value bytes. Legacy plain tags are smaller.
constexpr std::size_t kMaxScalarWireBytes = 64U;

struct ScalarBinding {
    lu_tagged_stream_range range{};
    lu_scalar_property_info info{};
    std::uint8_t previous_size = 0;
    std::array<std::uint8_t, kMaxScalarWireBytes> previous{};
};

bool same_name(lu_name_ref a, lu_name_ref b) noexcept {
    return a.index == b.index && a.number == b.number;
}

// Classification never selects a codec from Size, a display basename or a
// failed fallback parse. The selected codec validates the complete stored
// type shape, flags, width and value using the existing version-aware path.
ValueResult<lu_scalar_property_kind> classify_scalar(const Package& package,
                                                    const lu_tagged_property_info& tag) {
    if (tag.root_type.number != 0 || tag.skipped_serialize || tag.binary_or_native_serialize ||
        tag.has_unknown_flags) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                           "Tag is not a supported stored scalar", kSection));
    }
    const auto type = resolve_name_ref(package, NameRef{tag.root_type.index, tag.root_type.number});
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
                                       kSection));
}

lu_status read_scalar(lu_package* package, std::uint32_t export_index, std::uint32_t ordinal,
                     ScalarBinding& binding, lu_error* error) {
    lu_object_property_frame frame{};
    lu_tagged_property_list* raw = nullptr;
    const auto framed = lu_package_read_export_properties(package, export_index, &frame, &raw, error);
    if (framed != LU_OK) {
        return framed;
    }
    const std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)> list(
        raw, lu_tagged_property_list_release);
    lu_tagged_property_info tag{};
    if (const auto rc = lu_tagged_property_list_get(list.get(), ordinal, &tag, error); rc != LU_OK) {
        return rc;
    }
    const auto family = classify_scalar(package->package, tag);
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
        rc = lu_package_get_numeric_property(package, &frame.stream, ordinal, &result.value.value.numeric,
                                             error);
        break;
    case LU_SCALAR_PROPERTY_BOOL:
        result.value.value.boolean = 0;
        rc = lu_package_get_bool_property(package, &frame.stream, ordinal, &result.value.value.boolean,
                                          error);
        break;
    case LU_SCALAR_PROPERTY_NAME:
        result.value.value.name = {};
        rc = lu_package_get_name_property(package, &frame.stream, ordinal, &result.value.value.name,
                                          error);
        break;
    default:
        return tagged_error(error, LU_ERROR_INTERNAL, "Unknown scalar dispatch family", kSection);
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
                            "Decoded scalar does not have a bounded tag span", kSection);
    }
    const std::uint64_t tag_end = tag.tag_offset + tag.tag_size;
    if ((*family == LU_SCALAR_PROPERTY_BOOL && tag.has_value_bytes) ||
        (*family != LU_SCALAR_PROPERTY_BOOL &&
         (!tag.has_value_bytes || tag.value_offset != tag_end || tag.value_size == 0 ||
          tag.value_size > size - tag_end))) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Decoded scalar does not have a bounded value span", kSection);
    }
    if (tag.tag_size > binding.previous.size() ||
        tag.value_size > binding.previous.size() - tag.tag_size) {
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Decoded scalar exceeds the supported fixed wire span", kSection);
    }
    binding.previous_size = static_cast<std::uint8_t>(tag.tag_size + tag.value_size);
    std::memcpy(binding.previous.data(), payload + static_cast<std::size_t>(tag.tag_offset),
                binding.previous_size);
    binding.range = frame.stream;
    std::memcpy(&binding.info, &result, sizeof(result));
    return LU_OK;
}

bool same_stored_scalar(const ScalarBinding& original, const ScalarBinding& now) noexcept {
    const auto& a = original.info.tag;
    const auto& b = now.info.tag;
    return original.info.value.kind == now.info.value.kind &&
           same_name(a.name, b.name) && same_name(a.root_type, b.root_type) &&
           a.tag_offset == b.tag_offset && a.tag_size == b.tag_size &&
           a.value_offset == b.value_offset && a.value_size == b.value_size &&
           a.array_index == b.array_index && a.has_array_index == b.has_array_index &&
           a.modern == b.modern && a.flags == b.flags &&
           original.previous_size == now.previous_size && original.previous == now.previous;
}
} // namespace

struct lu_scalar_property_snapshot {
    libuasset::c_api_detail::PackageEditOwnerToken owner;
    ScalarBinding binding;
};

lu_status lu_package_read_export_scalar(lu_package* package, uint32_t export_index, uint32_t ordinal,
                                        lu_scalar_property_snapshot** out, lu_error* error) {
    return guard_tagged_operation(error, [&]() -> lu_status {
        if (!package || !out) {
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Missing package or scalar output",
                                kSection);
        }
        auto result = std::make_unique<lu_scalar_property_snapshot>();
        const auto status = read_scalar(package, export_index, ordinal, result->binding, error);
        if (status != LU_OK) {
            return status;
        }
        result->owner = capture_package_edit_owner(*package);
        *out = result.release();
        return LU_OK;
    }, kSection);
}

lu_status lu_scalar_property_snapshot_get_info(const lu_scalar_property_snapshot* snapshot,
                                                lu_scalar_property_info* out, lu_error* error) {
    if (!snapshot || !out) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Missing scalar snapshot or output",
                            kSection);
    }
    if (error) {
        lu_error_clear(error);
    }
    std::memcpy(out, &snapshot->binding.info, sizeof(*out));
    return LU_OK;
}

lu_status lu_package_set_export_scalar(lu_package* package, const lu_scalar_property_snapshot* snapshot,
                                       const lu_scalar_property_value* replacement, lu_error* error) {
    return guard_tagged_operation(error, [&]() -> lu_status {
        if (!package || !snapshot || !replacement || replacement->struct_size != sizeof(*replacement)) {
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                "Missing or invalid scalar snapshot or replacement", kSection);
        }
        if (!matches_package_edit_owner(*package, snapshot->owner)) {
            return tagged_error(error, LU_ERROR_PRESERVATION,
                                "Scalar snapshot does not belong to this live package", kSection);
        }
        const auto& original = snapshot->binding.info;
        ScalarBinding current;
        const auto rc = read_scalar(package, original.export_index, original.ordinal, current, error);
        if (rc != LU_OK) {
            return rc;
        }
        if (!same_stored_scalar(snapshot->binding, current)) {
            return tagged_error(error, LU_ERROR_PRESERVATION,
                                "Stored scalar changed; rediscover it before editing", kSection);
        }
        if (replacement->kind != current.info.value.kind) {
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                "Replacement scalar kind does not match the stored tag", kSection);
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
            return tagged_error(error, LU_ERROR_INTERNAL, "Unknown scalar dispatch family", kSection);
        }
    }, kSection);
}

void lu_scalar_property_snapshot_release(lu_scalar_property_snapshot* snapshot) {
    delete snapshot;
}
