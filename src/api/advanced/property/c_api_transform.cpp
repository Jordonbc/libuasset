#include <libuasset/advanced/property/transform.h>

#include <array>
#include <string>
#include <string_view>

#include "api/common/c_api_tagged_internal.h"
#include "property/tagged_stock_struct.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::property_detail;

namespace {

constexpr std::string_view GSection = "tagged-transform";

/** Exact expected reflected member names and their stock native codecs. */
struct FieldSpec {
    std::string_view name;
    uint32_t member;
    std::string_view stock_type;
    std::string_view float_type;
    uasset_float_struct_kind stock_kind;
    uasset_float_struct_kind float_kind;
    uasset_float_struct_value uasset_tagged_transform_value::* slot;
};

constexpr FieldSpec GFields[] = {
    {"Rotation", UASSET_TRANSFORM_ROTATION, "Quat", "Quat4f", UASSET_FLOAT_STRUCT_QUAT,
     UASSET_FLOAT_STRUCT_QUAT4F, &uasset_tagged_transform_value::rotation},
    {"Translation", UASSET_TRANSFORM_TRANSLATION, "Vector", "Vector3f", UASSET_FLOAT_STRUCT_VECTOR,
     UASSET_FLOAT_STRUCT_VECTOR3F, &uasset_tagged_transform_value::translation},
    {"Scale3D", UASSET_TRANSFORM_SCALE3D, "Vector", "Vector3f", UASSET_FLOAT_STRUCT_VECTOR,
     UASSET_FLOAT_STRUCT_VECTOR3F, &uasset_tagged_transform_value::scale3d}};

/** Exact validated export span and format for an existing member. */
struct Member {
    std::size_t offset = 0;
    std::size_t size = 0;
    uasset_float_struct_format format{};
};

/** Validated, decoded transform, with absolute byte locations for updates. */
struct LocatedTransform {
    std::span<const uint8_t> payload;
    uasset_tagged_transform_value decoded{};
    std::array<Member, std::size(GFields)> members{};
};

/** Convert a domain failure to a bounded public diagnostic. */
uasset_status fail(uasset_error* error, uasset_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection.data());
}

/** Preserve useful framing offsets while treating a truncated value region as
 * a malformed property, not as a request to reinterpret the outer package. */
uasset_status report_framing_error(uasset_error* error, const Error& source) {
    if (source.category != ErrorCategory::malformed_structure)
        return set_error(error, source);
    Error framing = source;
    framing.category = ErrorCategory::malformed_property;
    return set_error(error, framing);
}

/** Decode all recognized members before trusting any one member's offsets. */
uasset_status read_members(const Package& package, const ParsedTaggedExport& nested,
                           std::size_t start, bool float_variant, LocatedTransform& result,
                           uasset_error* error) {
    uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : nested.stream.properties) {
        if (tag.terminator)
            break;
        for (std::size_t index = 0; index < std::size(GFields); ++index) {
            const FieldSpec& field = GFields[index];
            if (tag.name.number != 0 || tag.name_text != field.name)
                continue;
            if ((seen & field.member) != 0U || tag.array_index != 0)
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Duplicate or array-indexed transform member");
            seen |= field.member;
            if (unsupported_stock_struct_semantics(tag) ||
                !stock_struct_named(package.names, tag,
                                    float_variant ? field.float_type : field.stock_type))
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Unsupported transform member flags or struct identity");
            if (tag.skipped_serialize)
                break;
            if ((tag.modern && !tag.has_binary_or_native_serialize) || !tag.has_value_bytes)
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Transform member does not contain a native struct value");

            Member& member = result.members[index];
            member.offset = start + static_cast<std::size_t>(tag.value_offset);
            member.size = static_cast<std::size_t>(tag.value_size);
            member.format = {
                static_cast<uint32_t>(float_variant ? field.float_kind : field.stock_kind),
                package.summary.versions.ue4, package.summary.versions.ue5,
                static_cast<uint32_t>(package.byte_swapped)};
            const uasset_status decoded =
                uasset_float_struct_decode(&member.format, nested.payload.data() + member.offset,
                                           member.size, &(result.decoded.*(field.slot)), error);
            if (decoded != UASSET_OK)
                return decoded;
            result.decoded.present |= field.member;
            break;
        }
    }
    return UASSET_OK;
}

/** Parse only the caller-supplied outer range and the selected nested tag. */
uasset_status locate_transform(const Package& package, const uasset_tagged_stream_range& outer,
                               uint32_t property_index, LocatedTransform& result,
                               uasset_error* error) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, outer);
    if (!parsed)
        return report_framing_error(error, parsed.error());
    if (!understood_struct_framing(parsed->stream))
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION, "Unknown outer property tag flags");
    const std::vector<TaggedPropertyTag>& properties = parsed->stream.properties;
    if (property_index >= properties.size() || properties[property_index].terminator)
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Transform property index is out of range");
    const TaggedPropertyTag& tag = properties[property_index];
    std::string identity_text;
    std::string_view type = stock_struct_identity(tag);
    if (!tag.modern) {
        if (tag.root_type_name != "StructProperty" || !tag.has_legacy_struct_name)
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Selected property is not a supported stock nested tagged transform");
        const ValueResult<std::string> legacy = package.names.resolve_utf8(tag.legacy_struct_name);
        if (!legacy)
            return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Selected property is not a supported stock nested tagged transform");
        identity_text = *legacy;
        type = identity_text;
    }
    const bool float_variant = type == "Transform3f";
    if ((!float_variant && type != "Transform") || !tag.has_value_bytes ||
        tag.has_binary_or_native_serialize || unsupported_stock_struct_semantics(tag))
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Selected property is not a supported stock nested tagged transform");

    const uasset_tagged_stream_range range{outer.offset + tag.value_offset, tag.value_size,
                                           outer.export_index, 0};
    const ValueResult<ParsedTaggedExport> nested = parse_tagged_export(package, range);
    if (!nested)
        return report_framing_error(error, nested.error());
    if (!understood_struct_framing(nested->stream))
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION, "Unknown nested property tag flags");
    result.payload = nested->payload;
    result.decoded.kind = float_variant ? UASSET_TAGGED_TRANSFORM3F : UASSET_TAGGED_TRANSFORM;
    return read_members(package, *nested, static_cast<std::size_t>(range.offset), float_variant,
                        result, error);
}

} // namespace

uasset_status uasset_package_get_tagged_transform(uasset_package* package,
                                                  const uasset_tagged_stream_range* outer,
                                                  uint32_t property_index,
                                                  uasset_tagged_transform_value* out,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !out)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or output");
            LocatedTransform result;
            const uasset_status status =
                locate_transform(package->package, *outer, property_index, result, error);
            if (status == UASSET_OK)
                *out = result.decoded;
            return status;
        },
        GSection.data(), "Unexpected tagged transform decode failure");
}

uasset_status uasset_package_set_tagged_transform_member(uasset_package* package,
                                                         const uasset_tagged_stream_range* outer,
                                                         uint32_t property_index, uint32_t member,
                                                         const uasset_float_struct_value* value,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !outer || !value)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing package, stream or value");
            std::size_t index = 0;
            while (index < std::size(GFields) && GFields[index].member != member)
                ++index;
            if (index == std::size(GFields))
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Select one transform member");

            LocatedTransform result;
            const uasset_status status =
                locate_transform(package->package, *outer, property_index, result, error);
            if (status != UASSET_OK)
                return status;
            if ((result.decoded.present & member) == 0)
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Cannot replace an omitted or skipped transform member");

            const Member& field = result.members[index];
            std::vector<uint8_t> replacement(result.payload.begin(), result.payload.end());
            const uasset_status encoded = uasset_float_struct_encode(
                &field.format, value, replacement.data() + field.offset, field.size, error);
            if (encoded != UASSET_OK)
                return encoded;
            const ExportEntry& entry = package->package.exports.entries()[outer->export_index];
            const Status applied = package->package.set_export_payload(
                outer->export_index, replacement, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset);
            return applied ? UASSET_OK : set_error(error, applied.error());
        },
        GSection.data(), "Unexpected tagged transform edit failure");
}
