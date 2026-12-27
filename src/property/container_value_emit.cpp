// SPDX-License-Identifier: MPL-2.0

#include "property/container_value_encode.h"

#include <string>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package_tables.h"
#include "property/name_property_codec.h"

namespace libuasset::container_detail {
namespace {

using property_detail::name_property_index_exists;

/** Checks whether a legacy tag name reference exists in the context package. */
Status require_tag_name(const Context& context, NameRef ref) {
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
                                               "Legacy tag name is outside the package table"));
    }
    return {};
}

/** Resolves a legacy tag type name reference to text. */
Status resolve_tag_name(const Context& context, NameRef ref, std::string& out) {
    const ValueResult<std::string> text =
        context.package->names.resolve_utf8({ref.index, ref.number});
    if (!text) {
        return std::unexpected(container_error(ErrorCategory::malformed_property,
                                               "Legacy tag name reference does not resolve"));
    }
    out = *text;
    return {};
}

} // namespace

ValueResult<std::vector<std::uint8_t>>
build_legacy_tag(const TypeSpec& inner_type, const Value* inner_value, const TypeSpec& tag_owner,
                 const Context& context, std::size_t value_size) {
    if (context.package == nullptr) {
        return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                               "Legacy inner tags require a package context"));
    }
    if (!tag_owner.legacy_tag_present) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Legacy inner tag emission needs tag metadata"));
    }
    const NameRef property_name = tag_owner.legacy_property_name;
    const NameRef type_name = tag_owner.legacy_type_name;
    Status status = require_tag_name(context, property_name);
    if (!status)
        return std::unexpected(status.error());
    status = require_tag_name(context, type_name);
    if (!status)
        return std::unexpected(status.error());
    std::string resolved_type;
    status = resolve_tag_name(context, type_name, resolved_type);
    if (!status)
        return std::unexpected(status.error());
    if (resolved_type != inner_type.type_name) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Legacy inner tag type does not match schema"));
    }
    BinaryWriter writer(context.swapped);
    writer.write_name_ref(property_name);
    writer.write_name_ref(type_name);
    writer.write_i32(static_cast<std::int32_t>(value_size));
    writer.write_i32(0);
    const std::int32_t ue4 = context.package->summary.versions.ue4;
    const std::int32_t ue5 = context.package->summary.versions.ue5;
    auto write_extra_name = [&](NameRef value) -> Status {
        const Status checked = require_tag_name(context, value);
        if (!checked)
            return checked;
        writer.write_name_ref(value);
        return {};
    };
    switch (inner_type.kind) {
    case ContainerValueKind::structure: {
        const Status checked = write_extra_name(tag_owner.legacy_struct_name);
        if (!checked)
            return std::unexpected(checked.error());
        if (ue4 >= ue4_version::kStructGuidInPropertyTag) {
            writer.write_guid(tag_owner.legacy_has_struct_guid ? tag_owner.legacy_struct_guid
                                                               : Guid{});
        }
        break;
    }
    case ContainerValueKind::boolean:
        if (inner_value == nullptr) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Legacy bool inner tag requires a value"));
        }
        if (inner_value->boolean > 1U) {
            return std::unexpected(container_error(ErrorCategory::malformed_property,
                                                   "Legacy bool inner tag BoolVal must be 0 or 1"));
        }
        writer.write_u8(inner_value->boolean);
        break;
    case ContainerValueKind::byte:
    case ContainerValueKind::enum_value: {
        const Status checked = write_extra_name(tag_owner.legacy_enum_name);
        if (!checked)
            return std::unexpected(checked.error());
        break;
    }
    case ContainerValueKind::array:
        if (ue4 >= ue4_version::kArrayPropertyInnerTags) {
            const Status checked = write_extra_name(tag_owner.legacy_inner_type_name);
            if (!checked)
                return std::unexpected(checked.error());
        }
        break;
    case ContainerValueKind::set:
        if (ue4 >= ue4_version::kSetMapTagSupport) {
            const Status checked = write_extra_name(tag_owner.legacy_inner_type_name);
            if (!checked)
                return std::unexpected(checked.error());
        }
        break;
    case ContainerValueKind::map:
        if (ue4 >= ue4_version::kSetMapTagSupport) {
            Status checked = write_extra_name(tag_owner.legacy_inner_type_name);
            if (!checked)
                return std::unexpected(checked.error());
            checked = write_extra_name(tag_owner.legacy_value_type_name);
            if (!checked)
                return std::unexpected(checked.error());
        }
        break;
    case ContainerValueKind::optional: {
        const Status checked = write_extra_name(tag_owner.legacy_inner_type_name);
        if (!checked)
            return std::unexpected(checked.error());
        break;
    }
    default:
        break;
    }
    if (ue4 >= ue4_version::kPropertyGuidInTag) {
        writer.write_u8(tag_owner.legacy_has_property_guid ? 1U : 0U);
        if (tag_owner.legacy_has_property_guid) {
            writer.write_guid(tag_owner.legacy_property_guid);
        }
    }
    if (ue5 >= ue5_version::kPropertyTagExtension) {
        writer.write_u8(0U);
    }
    return writer.take_bytes();
}

} // namespace libuasset::container_detail
