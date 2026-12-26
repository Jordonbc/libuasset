#include <libuasset/advanced/property/object_reference_property.h>

#include <algorithm>

#include "api/common/c_api_tagged_internal.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {
constexpr const char* GSection = "object-reference-property";
constexpr size_t GReferenceSize = sizeof(int32_t);
// Pin the documented stock package variant; accepting a future library target
// version should not silently broaden this codec.
constexpr int32_t GSupportedLegacy = -9;
constexpr int32_t GSupportedUE4 = 522;
constexpr int32_t GSupportedUE5 = 1018;
constexpr int32_t GSupportedLicensee = 0;

/** One exact typed package-index field and its enclosing export bytes. */
struct Field {
    uint32_t kind;
    size_t offset;
    std::span<const uint8_t> payload;
};

/** Match the wire tag identity before inspecting the value bytes. */
ValueResult<Field> locate(const Package& package, const uasset_tagged_stream_range& range,
                          uint32_t ordinal) {
    const PackageFileVersion& version = package.summary.versions;
    if (version.legacy_file_version != GSupportedLegacy || version.ue4 != GSupportedUE4 ||
        version.ue5 != GSupportedUE5 || version.licensee != GSupportedLicensee)
        return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                          "Object-reference property requires stock UE5.9",
                                          GSection));
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    if (parsed->stream.root_control_mask != 0)
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Unsupported object-reference root framing", GSection));
    for (const TaggedPropertyTag& other : parsed->stream.properties) {
        if (other.has_unknown_flags)
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Unknown tag framing in object-reference stream",
                                              GSection));
    }
    if (ordinal >= parsed->stream.properties.size() ||
        parsed->stream.properties[ordinal].terminator)
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid object-reference property ordinal", GSection));

    const TaggedPropertyTag& tag = parsed->stream.properties[ordinal];
    if (!tag.modern || !tag.has_value_bytes || tag.skipped_serialize ||
        tag.has_binary_or_native_serialize || tag.bool_true || tag.has_extensions ||
        tag.array_index < 0 || tag.type_tree.size() != 1)
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Expected a plain modern object-reference tag",
                                          GSection));
    const TypeNameNode& root = tag.type_tree.front();
    if (root.name.number != 0 || !root.children.empty())
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Object-reference tag has unsupported type parameters",
                                          GSection));

    uint32_t kind = 0;
    if (root.name_text == "ObjectProperty")
        kind = UASSET_OBJECT_REF_PROPERTY_HARD;
    else if (root.name_text == "WeakObjectProperty")
        kind = UASSET_OBJECT_REF_PROPERTY_WEAK;
    else if (root.name_text == "LazyObjectProperty")
        kind = UASSET_OBJECT_REF_PROPERTY_LAZY;
    else
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported package-index reference",
                                          GSection));
    if (tag.value_size != GReferenceSize)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Object-reference value must be exactly four bytes",
                                          GSection, tag.value_offset));
    return Field{kind, static_cast<size_t>(range.offset + tag.value_offset), parsed->payload};
}

/** Read one raw field and classify only against the existing package tables. */
uasset_status read_value(uasset_package* package, const Field& field,
                         uasset_object_ref_property_value& value, uasset_error* error) {
    BinaryReader reader(field.payload.subspan(field.offset, GReferenceSize),
                        package->package.byte_swapped);
    const Status read = reader.read_i32(value.package_index);
    if (!read)
        return set_error(error, read.error());
    value.property_kind = field.kind;
    const uasset_status status = uasset_package_classify_reference(
        package, value.package_index, &value.reference_kind, &value.table_index, error);
    if (status != UASSET_OK)
        return status;
    if (value.reference_kind == UASSET_REFERENCE_INVALID)
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Stored object-reference index is outside the package tables",
                            GSection);
    return UASSET_OK;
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
            const ValueResult<Field> field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            uasset_object_ref_property_value value{};
            const uasset_status status = read_value(package, *field, value, error);
            if (status == UASSET_OK)
                *out = value;
            return status;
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
            const ValueResult<Field> field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            if (expected_property_kind != field->kind)
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Requested reference kind does not match its tag", GSection);
            uasset_object_ref_property_value original{};
            const uasset_status checked = read_value(package, *field, original, error);
            if (checked != UASSET_OK)
                return checked;
            if (package_index == original.package_index)
                return UASSET_OK;
            if (field->kind == UASSET_OBJECT_REF_PROPERTY_LAZY && package_index != 0)
                return tagged_error(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "A lazy reference can only be cleared; retargeting needs GUID proof", GSection);
            uasset_reference_kind replacement_kind = UASSET_REFERENCE_INVALID;
            int32_t replacement_index = -1;
            const uasset_status known = uasset_package_classify_reference(
                package, package_index, &replacement_kind, &replacement_index, error);
            if (known != UASSET_OK)
                return known;
            if (replacement_kind == UASSET_REFERENCE_INVALID)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Replacement index is outside the same package tables",
                                    GSection);
            BinaryWriter writer(package->package.byte_swapped);
            writer.write_i32(package_index);
            std::vector<uint8_t> replacement(field->payload.begin(), field->payload.end());
            std::copy_n(writer.bytes().begin(), GReferenceSize,
                        replacement.begin() + static_cast<ptrdiff_t>(field->offset));
            const ExportEntry& e = package->package.exports.entries()[range->export_index];
            const Status status = package->package.set_export_payload(
                range->export_index, replacement, e.script_serialization_start_offset,
                e.script_serialization_end_offset);
            return status ? UASSET_OK : set_error(error, status.error());
        },
        GSection);
}
