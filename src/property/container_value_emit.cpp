#include "property/container_value_encode.h"

#include <string>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package_tables.h"
#include "property/name_property_codec.h"

namespace libuasset::container_detail {
namespace {

using c_api_detail::name_property_index_exists;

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
build_legacy_tag(const TypeSpec& inner_type, const Value* inner_value,
                 const uasset_typed_container_legacy_tag* tag_desc, const Context& context,
                 std::size_t value_size) {
    if (context.package == nullptr) {
        return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                               "Legacy inner tags require a package context"));
    }
    if (tag_desc == nullptr) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Legacy inner tag emission needs tag metadata"));
    }
    const NameRef property_name{tag_desc->property_name.index, tag_desc->property_name.number};
    const NameRef type_name{tag_desc->type_name.index, tag_desc->type_name.number};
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
    case UASSET_TYPED_CONTAINER_STRUCT: {
        const NameRef struct_name{tag_desc->struct_name.index, tag_desc->struct_name.number};
        const Status checked = write_extra_name(struct_name);
        if (!checked)
            return std::unexpected(checked.error());
        if (ue4 >= ue4_version::kStructGuidInPropertyTag) {
            Guid guid{};
            if (tag_desc->has_struct_guid != 0U) {
                guid.a = tag_desc->struct_guid_words[0];
                guid.b = tag_desc->struct_guid_words[1];
                guid.c = tag_desc->struct_guid_words[2];
                guid.d = tag_desc->struct_guid_words[3];
            }
            writer.write_guid(guid);
        }
        break;
    }
    case UASSET_TYPED_CONTAINER_BOOL:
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
    case UASSET_TYPED_CONTAINER_BYTE:
    case UASSET_TYPED_CONTAINER_ENUM: {
        const Status checked =
            write_extra_name({tag_desc->enum_name.index, tag_desc->enum_name.number});
        if (!checked)
            return std::unexpected(checked.error());
        break;
    }
    case UASSET_TYPED_CONTAINER_ARRAY:
        if (ue4 >= ue4_version::kArrayPropertyInnerTags) {
            const Status checked = write_extra_name(
                {tag_desc->inner_type_name.index, tag_desc->inner_type_name.number});
            if (!checked)
                return std::unexpected(checked.error());
        }
        break;
    case UASSET_TYPED_CONTAINER_SET:
        if (ue4 >= ue4_version::kSetMapTagSupport) {
            const Status checked = write_extra_name(
                {tag_desc->inner_type_name.index, tag_desc->inner_type_name.number});
            if (!checked)
                return std::unexpected(checked.error());
        }
        break;
    case UASSET_TYPED_CONTAINER_MAP:
        if (ue4 >= ue4_version::kSetMapTagSupport) {
            Status checked = write_extra_name(
                {tag_desc->inner_type_name.index, tag_desc->inner_type_name.number});
            if (!checked)
                return std::unexpected(checked.error());
            checked = write_extra_name(
                {tag_desc->value_type_name.index, tag_desc->value_type_name.number});
            if (!checked)
                return std::unexpected(checked.error());
        }
        break;
    case UASSET_TYPED_CONTAINER_OPTIONAL: {
        const Status checked =
            write_extra_name({tag_desc->inner_type_name.index, tag_desc->inner_type_name.number});
        if (!checked)
            return std::unexpected(checked.error());
        break;
    }
    default:
        break;
    }
    if (ue4 >= ue4_version::kPropertyGuidInTag) {
        writer.write_u8(tag_desc->has_property_guid != 0U ? 1U : 0U);
        if (tag_desc->has_property_guid != 0U) {
            Guid guid{tag_desc->property_guid_words[0], tag_desc->property_guid_words[1],
                      tag_desc->property_guid_words[2], tag_desc->property_guid_words[3]};
            writer.write_guid(guid);
        }
    }
    if (ue5 >= ue5_version::kPropertyTagExtension) {
        writer.write_u8(0U);
    }
    return writer.take_bytes();
}

} // namespace libuasset::container_detail
