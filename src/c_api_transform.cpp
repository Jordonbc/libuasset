#include "libuasset/libuasset_transform.h"

#include <array>
#include <string_view>

#include "c_api_tagged_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr std::string_view GSection = "tagged-transform";
constexpr std::string_view GStructRoot = "StructProperty";
constexpr std::string_view GStockPackage = "/Script/CoreUObject";

/** Exact expected reflected member names and their stock native codecs. */
struct FieldSpec {
    std::string_view name;
    uint32_t member;
    std::string_view stock_type;
    std::string_view float_type;
    lu_float_struct_kind stock_kind;
    lu_float_struct_kind float_kind;
    lu_float_struct_value lu_tagged_transform_value::* slot;
};

constexpr FieldSpec GFields[] = {
    {"Rotation", LU_TRANSFORM_ROTATION, "Quat", "Quat4f", LU_FLOAT_STRUCT_QUAT,
     LU_FLOAT_STRUCT_QUAT4F, &lu_tagged_transform_value::rotation},
    {"Translation", LU_TRANSFORM_TRANSLATION, "Vector", "Vector3f", LU_FLOAT_STRUCT_VECTOR,
     LU_FLOAT_STRUCT_VECTOR3F, &lu_tagged_transform_value::translation},
    {"Scale3D", LU_TRANSFORM_SCALE3D, "Vector", "Vector3f", LU_FLOAT_STRUCT_VECTOR,
     LU_FLOAT_STRUCT_VECTOR3F, &lu_tagged_transform_value::scale3d}};

/** Exact validated export span and format for an existing member. */
struct Member {
    std::size_t offset = 0;
    std::size_t size = 0;
    lu_float_struct_format format{};
};

/** Validated, decoded transform, with absolute byte locations for updates. */
struct LocatedTransform {
    std::span<const uint8_t> payload;
    lu_tagged_transform_value decoded{};
    std::array<Member, std::size(GFields)> members{};
};

/** Convert a domain failure to a bounded public diagnostic. */
lu_status fail(lu_error* error, lu_status status, const char* message) noexcept {
    return tagged_error(error, status, message, GSection.data());
}

/** Preserve useful framing offsets while treating a truncated value region as
 * a malformed property, not as a request to reinterpret the outer package. */
lu_status report_framing_error(lu_error* error, const Error& source) {
    if (source.category != ErrorCategory::malformed_structure)
        return set_error(error, source);
    Error framing = source;
    framing.category = ErrorCategory::malformed_property;
    return set_error(error, framing);
}

/** Extract a stock CoreUObject reflected struct identity without basename
 * matching or accepting custom GUID/namespace aliases. */
std::string_view stock_type(const TaggedPropertyTag& tag) noexcept {
    if (!tag.modern || tag.type_tree.size() != 1)
        return {};
    const TypeNameNode& root = tag.type_tree.front();
    if (root.name.number != 0 || root.name_text != GStructRoot || root.children.size() != 1)
        return {};
    const TypeNameNode& type = root.children.front();
    if (type.name.number != 0 || type.children.size() != 1)
        return {};
    const TypeNameNode& owner = type.children.front();
    if (owner.name.number != 0 || owner.name_text != GStockPackage || !owner.children.empty())
        return {};
    return type.name_text;
}

/** All headers in a parsed stream must use understood framing flags before
 * fields later in that stream can be safely selected by offset. */
bool trusted_framing(const TaggedPropertyStream& stream) noexcept {
    for (const TaggedPropertyTag& tag : stream.properties) {
        if (tag.has_unknown_flags)
            return false;
    }
    return true;
}

/** Reject flags which change semantics beyond the verified stock layouts. */
bool unsupported_semantics(const TaggedPropertyTag& tag) noexcept {
    return tag.bool_true || tag.has_overridable_information || tag.has_external_objects;
}

/** Decode all recognized members before trusting any one member's offsets. */
lu_status read_members(const Package& package, const ParsedTaggedExport& nested, std::size_t start,
                       bool float_variant, LocatedTransform& result, lu_error* error) {
    uint32_t seen = 0;
    for (const TaggedPropertyTag& tag : nested.stream.properties) {
        if (tag.terminator)
            break;
        for (std::size_t index = 0; index < std::size(GFields); ++index) {
            const FieldSpec& field = GFields[index];
            if (tag.name.number != 0 || tag.name_text != field.name)
                continue;
            if ((seen & field.member) != 0U || tag.array_index != 0)
                return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Duplicate or array-indexed transform member");
            seen |= field.member;
            if (unsupported_semantics(tag) ||
                stock_type(tag) != (float_variant ? field.float_type : field.stock_type))
                return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Unsupported transform member flags or struct identity");
            if (tag.skipped_serialize)
                break;
            if (!tag.has_binary_or_native_serialize || !tag.has_value_bytes)
                return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Transform member does not contain a native struct value");

            Member& member = result.members[index];
            member.offset = start + static_cast<std::size_t>(tag.value_offset);
            member.size = static_cast<std::size_t>(tag.value_size);
            member.format = {
                static_cast<uint32_t>(float_variant ? field.float_kind : field.stock_kind),
                package.summary.versions.ue4, package.summary.versions.ue5,
                static_cast<uint32_t>(package.byte_swapped)};
            const lu_status decoded =
                lu_float_struct_decode(&member.format, nested.payload.data() + member.offset,
                                       member.size, &(result.decoded.*(field.slot)), error);
            if (decoded != LU_OK)
                return decoded;
            result.decoded.present |= field.member;
            break;
        }
    }
    return LU_OK;
}

/** Parse only the caller-supplied outer range and the selected nested tag. */
lu_status locate_transform(const Package& package, const lu_tagged_stream_range& outer,
                           uint32_t property_index, LocatedTransform& result, lu_error* error) {
    if (!package.summary.versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName))
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "Tagged transform requires complete-type property tags");

    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, outer);
    if (!parsed)
        return report_framing_error(error, parsed.error());
    if (!trusted_framing(parsed->stream))
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION, "Unknown outer property tag flags");
    const std::vector<TaggedPropertyTag>& properties = parsed->stream.properties;
    if (property_index >= properties.size() || properties[property_index].terminator)
        return fail(error, LU_ERROR_INVALID_ARGUMENT, "Transform property index is out of range");
    const TaggedPropertyTag& tag = properties[property_index];
    const std::string_view type = stock_type(tag);
    const bool float_variant = type == "Transform3f";
    if ((!float_variant && type != "Transform") || !tag.has_value_bytes ||
        tag.has_binary_or_native_serialize || unsupported_semantics(tag))
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "Selected property is not a supported stock nested tagged transform");

    const lu_tagged_stream_range range{outer.offset + tag.value_offset, tag.value_size,
                                       outer.export_index, 0};
    const ValueResult<ParsedTaggedExport> nested = parse_tagged_export(package, range);
    if (!nested)
        return report_framing_error(error, nested.error());
    if (!trusted_framing(nested->stream))
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION, "Unknown nested property tag flags");
    result.payload = nested->payload;
    result.decoded.kind = float_variant ? LU_TAGGED_TRANSFORM3F : LU_TAGGED_TRANSFORM;
    return read_members(package, *nested, static_cast<std::size_t>(range.offset), float_variant,
                        result, error);
}

} // namespace

lu_status lu_package_get_tagged_transform(lu_package* package, const lu_tagged_stream_range* outer,
                                          uint32_t property_index, lu_tagged_transform_value* out,
                                          lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !outer || !out)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, stream or output");
            LocatedTransform result;
            const lu_status status =
                locate_transform(package->package, *outer, property_index, result, error);
            if (status == LU_OK)
                *out = result.decoded;
            return status;
        },
        GSection.data(), "Unexpected tagged transform decode failure");
}

lu_status lu_package_set_tagged_transform_member(lu_package* package,
                                                 const lu_tagged_stream_range* outer,
                                                 uint32_t property_index, uint32_t member,
                                                 const lu_float_struct_value* value,
                                                 lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !outer || !value)
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, stream or value");
            std::size_t index = 0;
            while (index < std::size(GFields) && GFields[index].member != member)
                ++index;
            if (index == std::size(GFields))
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Select one transform member");

            LocatedTransform result;
            const lu_status status =
                locate_transform(package->package, *outer, property_index, result, error);
            if (status != LU_OK)
                return status;
            if ((result.decoded.present & member) == 0)
                return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Cannot replace an omitted or skipped transform member");

            const Member& field = result.members[index];
            std::vector<uint8_t> replacement(result.payload.begin(), result.payload.end());
            const lu_status encoded = lu_float_struct_encode(
                &field.format, value, replacement.data() + field.offset, field.size, error);
            if (encoded != LU_OK)
                return encoded;
            const ExportEntry& entry = package->package.exports.entries()[outer->export_index];
            const Status applied = package->package.set_export_payload(
                outer->export_index, replacement, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset);
            return applied ? LU_OK : set_error(error, applied.error());
        },
        GSection.data(), "Unexpected tagged transform edit failure");
}
