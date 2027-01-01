// SPDX-License-Identifier: MPL-2.0

#include "property/container_value_wire.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

#include "core/versioning.h"
#include "format/serialization_archive.h"
#include "package/package.h"
#include "property/name_property_codec.h"
#include "property/numeric_scalar_codec.h"

namespace libuasset::container_detail {
namespace {

using property_detail::GNamePropertyWireBytes;
using property_detail::name_property_index_exists;
using property_detail::write_validated_bare_name_property;

constexpr const char* GNameLeafContextMessage =
    "FName container leaf requires a matching package context";
constexpr const char* GNameLeafTruncatedMessage = "Truncated FName container leaf";
constexpr const char* GNameLeafOutsideTableMessage = "Nested FName is outside the package table";

} // namespace

bool is_container_value_kind(ContainerValueKind kind) noexcept {
    return kind == ContainerValueKind::array || kind == ContainerValueKind::set ||
           kind == ContainerValueKind::map || kind == ContainerValueKind::optional;
}

bool is_unary_container_kind(ContainerValueKind kind) noexcept {
    return kind == ContainerValueKind::array || kind == ContainerValueKind::optional;
}

bool has_legacy_inner_tag(const TypeSpec& type) noexcept {
    return (type.flags & GStepFlagLegacyInnerTag) != 0U;
}

bool is_override_record(const TypeSpec& type) noexcept {
    return (type.flags & GStepFlagOverrideRecord) != 0U;
}

bool is_byte_enum(const TypeSpec& type) noexcept {
    return (type.flags & GStepFlagByteEnum) != 0U;
}

bool override_record_supported(std::int32_t ue5, const TypeSpec& type,
                               bool& include_shadowed) noexcept {
    if (ue5 < ue5_version::kPropertyTagExtension) {
        return false;
    }
    include_shadowed = override_shadowed_available(ue5, type);
    return true;
}

bool override_shadowed_available(std::int32_t ue5, const TypeSpec& type) noexcept {
    return ue5 >= ue5_version::kOsSubObjectShadowSerialization &&
           (type.flags & GStepFlagOverrideOmitShadowed) == 0U;
}

bool legacy_array_struct_requires_inner_tag(std::int32_t ue4, std::int32_t ue5,
                                            const TypeSpec& type) noexcept {
    return ue5 < ue5_version::kPropertyTagCompleteTypeName &&
           ue4 >= ue4_version::kInnerArrayTagInfo && !type.children.empty() &&
           type.children[0].kind == ContainerValueKind::structure;
}

bool legacy_inner_tag_version_mismatch(std::int32_t ue4, std::int32_t ue5) noexcept {
    return ue5 >= ue5_version::kPropertyTagCompleteTypeName ||
           ue4 < ue4_version::kInnerArrayTagInfo;
}

std::int32_t legacy_option_property_version(const Package& package) noexcept {
    const std::optional<std::int32_t> version =
        package.summary.custom_versions.version(kLegacyFOptionPropertyCustomVersionKey);
    return version.value_or(custom_version::kLegacyFOptionPropertyBeforeCustomVersionWasAdded);
}

bool legacy_option_property_non_nullable(std::int32_t version, const TypeSpec& inner) noexcept {
    if (version >= custom_version::kLegacyFOptionPropertyRemoveIsValueNonNullablePointerHack) {
        return false;
    }
    if (inner.type_name == "ClassProperty") {
        return false;
    }
    if (inner.type_name == "ObjectProperty") {
        return true;
    }
    return false;
}

std::string format_legacy_option_text_slot(bool present, std::string_view inner_json) {
    if (!present) {
        return "[false]";
    }
    std::string result;
    result.reserve(inner_json.size() + 8U);
    result += "[true,";
    result += inner_json;
    result.push_back(']');
    return result;
}

bool container_count_fits(std::int32_t count, const Limits& limits,
                          std::size_t nodes_used) noexcept {
    if (count < 0 || static_cast<std::uint64_t>(count) > limits.max_container_elements) {
        return false;
    }
    return nodes_used <= limits.max_nodes &&
           static_cast<std::uint64_t>(count) <= limits.max_nodes - nodes_used;
}

bool encode_count_fits(std::size_t count, const Limits& limits) noexcept {
    return count <= limits.max_container_elements &&
           count <= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
}

Status encode_container_numeric(const NumericType& numeric, bool swapped, const NumericValue& value,
                                std::array<std::uint8_t, GContainerNumericMaxWidth>& out) {
    return encode_numeric_scalar(numeric, swapped, value,
                                 std::span<std::uint8_t>(out).first(numeric.width));
}

ValueResult<NumericValue> decode_container_numeric(const NumericType& numeric, bool swapped,
                                                   std::span<const std::uint8_t> wire) {
    return decode_numeric_scalar(numeric, swapped, wire);
}

Status validate_container_name_leaf(const Context& context, NameRef ref) {
    if (context.package == nullptr) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "A package is required for name validation"));
    }
    if (context.package->byte_swapped != context.swapped) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Package byte order does not match output order"));
    }
    if (!name_property_index_exists(*context.package, ref.index)) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Name or enum index is outside the package table"));
    }
    return {};
}

Status write_container_name_leaf(SaveArchive& archive, const Context& context, NameRef ref) {
    const Status checked = validate_container_name_leaf(context, ref);
    if (!checked) {
        return checked;
    }
    std::array<std::uint8_t, GNamePropertyWireBytes> bytes{};
    write_validated_bare_name_property(*context.package, {ref.index, ref.number}, bytes);
    return archive.bytes(bytes);
}

ContainerNameLeafRead read_container_name_leaf(LoadArchive& archive, const Context& context) {
    ContainerNameLeafRead read_result;
    if (context.package == nullptr || context.package->byte_swapped != context.swapped) {
        read_result.message = GNameLeafContextMessage;
        read_result.offset = archive.position();
        return read_result;
    }
    NameRef ref{};
    if (!archive.name_ref(ref)) {
        read_result.message = GNameLeafTruncatedMessage;
        read_result.offset = archive.position();
        return read_result;
    }
    const Status validated =
        context.package->names.validate_reference(ref, context.package->limits);
    if (!validated) {
        read_result.message = GNameLeafOutsideTableMessage;
        read_result.offset = archive.position();
        return read_result;
    }
    read_result.name = ref;
    read_result.offset = archive.position();
    return read_result;
}

SerializationContext make_archive_context(const Context& context) {
    if (context.package == nullptr) {
        return SerializationContext(PackageFileVersion{});
    }
    return SerializationContext(context.package->summary.versions,
                                context.package->summary.custom_versions, context.package->limits);
}

} // namespace libuasset::container_detail
