#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_tables.h"
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/values.h>

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "level-fields";
constexpr unsigned GShift8 = 8U;

/** Owns property frame + list and provides named value decoding. */
class PropertyAccessor {
  public:
    PropertyAccessor(const libuasset::Package& package, std::uint32_t export_index)
        : package_(package) {
        source_package_ = nullptr;
        frame_.struct_size = sizeof(frame_);
        export_index_ = export_index;
    }

    ~PropertyAccessor() {
        uasset_tagged_property_list_release(list_);
    }
    PropertyAccessor(const PropertyAccessor&) = delete;
    PropertyAccessor& operator=(const PropertyAccessor&) = delete;

    uasset_status open(const uasset_package* public_package, uasset_error* error) {
        source_package_ = public_package;
        const uasset_status status = uasset_package_read_export_properties(
            const_cast<uasset_package*>(public_package), export_index_, &frame_, &list_, error);
        if (status != UASSET_OK) {
            return status;
        }
        if (list_ == nullptr) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Export property list is unavailable", GSection);
        }
        return UASSET_OK;
    }

    std::optional<std::uint32_t> find(const std::string& name) const {
        const std::uint32_t count = uasset_tagged_property_list_count(list_);
        for (std::uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
            uasset_tagged_property_info info;
            std::memset(&info, 0, sizeof(info));
            if (uasset_tagged_property_list_get(list_, ordinal, &info, nullptr) != UASSET_OK) {
                continue;
            }
            const ValueResult<std::string> resolved =
                libuasset::resolve_name_ref(package_, {info.name.index, info.name.number});
            if (resolved && *resolved == name) {
                return ordinal;
            }
        }
        return std::nullopt;
    }

    uasset_status decode(const std::string& name, uasset_property_value** out, bool& found,
                         uasset_error* error) const {
        found = false;
        *out = nullptr;
        const std::optional<std::uint32_t> ordinal = find(name);
        if (!ordinal) {
            return UASSET_OK;
        }
        const uasset_status status = uasset_package_decode_property_value(
            source_package_, &frame_.stream, *ordinal, out, error);
        if (status != UASSET_OK) {
            return status;
        }
        found = true;
        return UASSET_OK;
    }

    const libuasset::Package& package() const noexcept {
        return package_;
    }

  private:
    const libuasset::Package& package_;
    const uasset_package* source_package_ = nullptr;
    std::uint32_t export_index_ = 0U;
    uasset_object_property_frame frame_{};
    uasset_tagged_property_list* list_ = nullptr;
};

/** Node info at an explicit value node index. */
libuasset::Status node_info(const uasset_property_value* value, std::uint32_t index,
                            uasset_value_node_info& out) {
    std::memset(&out, 0, sizeof(out));
    const uasset_status status = uasset_property_value_get_node(value, index, &out, nullptr);
    if (status != UASSET_OK) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                                     "Property value node is unavailable",
                                                     GSection));
    }
    return {};
}

/** Extracts a bool value from a root node. */
[[maybe_unused]] libuasset::Status node_bool(const uasset_property_value* value,
                                             const uasset_value_node_info& info, bool& out) {
    (void)value;
    if (info.kind == UASSET_VALUE_BOOL) {
        out = info.boolean != 0U;
        return {};
    }
    return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                                 "Property value is not a boolean", GSection));
}

/** Extracts a numeric/double value from a node. */
libuasset::Status node_number(const uasset_property_value* value,
                              const uasset_value_node_info& info, double& out) {
    (void)value;
    if (info.kind < UASSET_VALUE_INT8 || info.kind > UASSET_VALUE_DOUBLE) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                                     "Property value is not numeric", GSection));
    }
    switch (info.numeric.kind) {
    case UASSET_NUMERIC_INT8:
        out = static_cast<double>(info.numeric.value.i8);
        return {};
    case UASSET_NUMERIC_INT16:
        out = static_cast<double>(info.numeric.value.i16);
        return {};
    case UASSET_NUMERIC_INT32:
        out = static_cast<double>(info.numeric.value.i32);
        return {};
    case UASSET_NUMERIC_INT64:
        out = static_cast<double>(info.numeric.value.i64);
        return {};
    case UASSET_NUMERIC_UINT16:
        out = static_cast<double>(info.numeric.value.u16);
        return {};
    case UASSET_NUMERIC_UINT32:
        out = static_cast<double>(info.numeric.value.u32);
        return {};
    case UASSET_NUMERIC_UINT64:
        out = static_cast<double>(info.numeric.value.u64);
        return {};
    case UASSET_NUMERIC_FLOAT:
        out = static_cast<double>(info.numeric.value.f32);
        return {};
    case UASSET_NUMERIC_DOUBLE:
        out = info.numeric.value.f64;
        return {};
    default:
        break;
    }
    return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                                 "Numeric kind is invalid", GSection));
}

/**
 * Extracts int64 from a node using checked conversions.
 *
 * Integer values are range-checked without floating-point conversion;
 * floating values must be finite and exact integers within int64 bounds.
 */
[[maybe_unused]] libuasset::Status node_int(const uasset_property_value* value,
                                            const uasset_value_node_info& info, std::int64_t& out) {
    constexpr double kInt64MinAsDouble = -9223372036854775808.0;
    constexpr double kInt64MaxExclusiveAsDouble = 9223372036854775808.0;
    (void)value;
    if (info.kind < UASSET_VALUE_INT8 || info.kind > UASSET_VALUE_DOUBLE) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                                     "Property value is not numeric", GSection));
    }
    switch (info.numeric.kind) {
    case UASSET_NUMERIC_INT8:
        out = static_cast<std::int64_t>(info.numeric.value.i8);
        return {};
    case UASSET_NUMERIC_INT16:
        out = static_cast<std::int64_t>(info.numeric.value.i16);
        return {};
    case UASSET_NUMERIC_INT32:
        out = static_cast<std::int64_t>(info.numeric.value.i32);
        return {};
    case UASSET_NUMERIC_INT64:
        out = info.numeric.value.i64;
        return {};
    case UASSET_NUMERIC_UINT16:
        out = static_cast<std::int64_t>(info.numeric.value.u16);
        return {};
    case UASSET_NUMERIC_UINT32:
        out = static_cast<std::int64_t>(info.numeric.value.u32);
        return {};
    case UASSET_NUMERIC_UINT64:
        if (info.numeric.value.u64 >
            static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            return std::unexpected(
                libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                      "Unsigned integer value exceeds int64 range", GSection));
        }
        out = static_cast<std::int64_t>(info.numeric.value.u64);
        return {};
    case UASSET_NUMERIC_FLOAT:
    case UASSET_NUMERIC_DOUBLE: {
        const double number = info.numeric.kind == UASSET_NUMERIC_FLOAT
                                  ? static_cast<double>(info.numeric.value.f32)
                                  : info.numeric.value.f64;
        if (!std::isfinite(number) || number < kInt64MinAsDouble ||
            number >= kInt64MaxExclusiveAsDouble || std::trunc(number) != number) {
            return std::unexpected(libuasset::make_error(
                libuasset::ErrorCategory::malformed_property,
                "Floating-point value is not an exact in-range int64", GSection));
        }
        out = static_cast<std::int64_t>(number);
        return {};
    }
    default:
        break;
    }
    return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                                 "Numeric kind is invalid", GSection));
}

/** Extracts FName reference from Name/Enum node. */
[[maybe_unused]] bool node_name_ref(const uasset_value_node_info& info,
                                    libuasset::NameRef& out) noexcept {
    if (info.has_name_ref == 0U) {
        return false;
    }
    out = {info.name_ref.index, info.name_ref.number};
    return true;
}

/** Resolves a name text into owned UTF-8. */
[[maybe_unused]] std::string resolved_name_text(const libuasset::Package& package,
                                                libuasset::NameRef name) {
    const ValueResult<std::string> text = libuasset::resolve_name_ref(package, name);
    return text ? *text : std::string();
}

/** Extracts an object/class reference package index. */
[[maybe_unused]] libuasset::Status node_object_ref(const uasset_value_node_info& info,
                                                   std::int32_t& out) {
    if (info.has_package_index == 0U) {
        return std::unexpected(
            libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                  "Property value does not carry an object reference", GSection));
    }
    out = info.package_index;
    return {};
}

/** Decodes a vector property from wire bytes or X/Y/Z children. */
[[maybe_unused]] libuasset::Status node_vector(const libuasset::Package& package,
                                               const uasset_property_value* value,
                                               const uasset_value_node_info& info, double out[3]) {
    uasset_value_wire_view wire;
    std::memset(&wire, 0, sizeof(wire));
    if (uasset_property_value_get_wire(value, 0U, &wire, nullptr) == UASSET_OK &&
        wire.data != nullptr) {
        const bool wide =
            package.summary.versions.ue5_at_least(libuasset::ue5_version::kLargeWorldCoordinates);
        const std::size_t needed = wide ? 24U : 12U;
        if (wire.size == needed) {
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(wire.data, wire.size),
                                           package.byte_swapped);
            for (std::size_t index = 0U; index < 3U; ++index) {
                if (wide) {
                    libuasset::Status status = reader.read_f64(out[index]);
                    if (!status) {
                        return status;
                    }
                } else {
                    float number = 0.0F;
                    libuasset::Status status = reader.read_f32(number);
                    if (!status) {
                        return status;
                    }
                    out[index] = static_cast<double>(number);
                }
            }
            return {};
        }
    }
    // Fallback: named X/Y/Z fields on a tagged struct node.
    double values[3] = {0.0, 0.0, 0.0};
    bool found[3] = {false, false, false};
    const char* names[3] = {"X", "Y", "Z"};
    std::uint32_t child = info.first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info child_info;
        libuasset::Status status = node_info(value, child, child_info);
        if (!status) {
            return status;
        }
        uasset_string label{nullptr, 0U};
        if (uasset_property_value_get_property_name(value, child, &label, nullptr) == UASSET_OK) {
            for (std::size_t index = 0U; index < 3U; ++index) {
                if (label.data != nullptr && std::strcmp(label.data, names[index]) == 0) {
                    status = node_number(value, child_info, values[index]);
                    found[index] = status.has_value();
                }
            }
            uasset_string_release(&label);
        }
        child = child_info.next_sibling;
    }
    if (info.kind == UASSET_VALUE_STRUCT && (found[0] || found[1] || found[2])) {
        out[0] = values[0];
        out[1] = values[1];
        out[2] = values[2];
        return {};
    }
    return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::unsupported_operation,
                                                 "Vector struct layout is not decodable",
                                                 GSection));
}

/** Decodes FQuat/FVector child wire bytes. */
[[maybe_unused]] bool decode_component_wire(const uasset_package* package,
                                            const uasset_property_value* value,
                                            const std::string& field, double* out,
                                            std::size_t count) {
    const std::uint32_t total = uasset_property_value_node_count(value);
    for (std::uint32_t index = 0U; index < total; ++index) {
        uasset_value_node_info info;
        if (uasset_property_value_get_node(value, index, &info, nullptr) != UASSET_OK) {
            continue;
        }
        if (info.kind != UASSET_VALUE_STRUCT && info.kind != UASSET_VALUE_NONE) {
            continue;
        }
        uasset_string label{nullptr, 0U};
        if (uasset_property_value_get_property_name(value, index, &label, nullptr) != UASSET_OK) {
            continue;
        }
        const bool match = label.data != nullptr && field == label.data;
        uasset_string_release(&label);
        if (!match) {
            continue;
        }
        uasset_value_wire_view wire;
        std::memset(&wire, 0, sizeof(wire));
        if (uasset_property_value_get_wire(value, index, &wire, nullptr) != UASSET_OK ||
            wire.data == nullptr) {
            return false;
        }
        const std::size_t wide_size = count * 8U;
        const std::size_t narrow_size = count * 4U;
        const bool wide = wire.size == wide_size;
        if (!wide && wire.size != narrow_size) {
            return false;
        }
        libuasset::BinaryReader reader(std::span<const std::uint8_t>(wire.data, wire.size),
                                       package->package.byte_swapped);
        for (std::size_t i = 0U; i < count; ++i) {
            if (wide) {
                if (!reader.read_f64(out[i])) {
                    return false;
                }
            } else {
                float number = 0.0F;
                if (!reader.read_f32(number)) {
                    return false;
                }
                out[i] = static_cast<double>(number);
            }
        }
        return true;
    }
    return false;
}

/** Iterates children and extracts name refs/object refs. */
template <typename Callback>
libuasset::Status for_each_child(const uasset_property_value* value,
                                 const uasset_value_node_info& info, Callback callback) {
    std::uint32_t child = info.first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info child_info;
        libuasset::Status status = node_info(value, child, child_info);
        if (!status) {
            return status;
        }
        status = callback(child, child_info);
        if (!status) {
            return status;
        }
        child = child_info.next_sibling;
    }
    return {};
}

} // namespace
