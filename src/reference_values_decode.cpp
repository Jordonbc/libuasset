#include "libuasset/libuasset_reference_values.h"

#include <cstdint>
#include <span>
#include <string_view>

#include "binary_io.h"
#include "c_api_tagged_internal.h"
#include "package_tables.h"

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "reference-value";
constexpr std::size_t GReferenceWidth = 4U;

std::uint32_t reference_kind_for_name(std::string_view name) noexcept {
    if (name == "ObjectProperty")
        return LU_REFERENCE_PROPERTY_OBJECT;
    if (name == "ClassProperty")
        return LU_REFERENCE_PROPERTY_CLASS;
    if (name == "InterfaceProperty")
        return LU_REFERENCE_PROPERTY_INTERFACE;
    if (name == "WeakObjectProperty")
        return LU_REFERENCE_PROPERTY_WEAK;
    if (name == "LazyObjectProperty")
        return LU_REFERENCE_PROPERTY_LAZY;
    return 0U;
}

lu_status malformed(lu_error* error, const char* message) noexcept {
    return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY, message, GSection);
}

lu_status unsupported(lu_error* error, const char* message) noexcept {
    return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION, message, GSection);
}

/** Match one plain four-byte reference tag in either tag generation. */
lu_status locate_reference(const Package& package, const lu_tagged_stream_range& range,
                           std::uint32_t ordinal, TaggedPropertyTag& tag_out,
                           std::span<const std::uint8_t>& value_out, lu_error* error) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return set_error(error, parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Reference property ordinal is out of range", GSection);
    const TaggedPropertyTag& tag = tags[ordinal];
    if (tag.has_unknown_flags || tag.has_binary_or_native_serialize || tag.skipped_serialize ||
        tag.bool_true || !tag.has_value_bytes)
        return unsupported(error, "Reference tag has unsupported flags or no value bytes");
    if (tag.array_index < 0)
        return malformed(error, "Reference tag array index is negative");
    if (tag.modern) {
        if (tag.type_tree.size() != 1U)
            return unsupported(error, "Modern reference tag lacks an exact root type");
        const TypeNameNode& root = tag.type_tree.front();
        if (root.name.number != 0 || !root.children.empty())
            return unsupported(error, "Modern reference tag has unsupported type parameters");
    } else if (tag.legacy_type.number != 0) {
        return unsupported(error, "Legacy reference tag has a numbered type");
    }
    if (tag.value_size != GReferenceWidth)
        return malformed(error, "Reference value must be exactly four bytes");
    if (reference_kind_for_name(tag.root_type_name) == 0U)
        return unsupported(error, "Tag type is not a supported reference property");
    tag_out = tag;
    const std::uint64_t absolute = range.offset + tag.value_offset;
    if (absolute > parsed->payload.size() ||
        GReferenceWidth > parsed->payload.size() - absolute)
        return malformed(error, "Reference value exceeds the parsed payload");
    value_out = parsed->payload.subspan(static_cast<std::size_t>(absolute), GReferenceWidth);
    return LU_OK;
}
} // namespace

lu_status lu_package_get_reference_property_value(lu_package* package,
                                                  const lu_tagged_stream_range* range,
                                                  uint32_t ordinal,
                                                  lu_reference_property_value* out,
                                                  lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || range == nullptr || out == nullptr)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, range and output are required", GSection);
            TaggedPropertyTag tag{};
            std::span<const std::uint8_t> value;
            const lu_status located = locate_reference(package->package, *range, ordinal, tag, value,
                                                       error);
            if (located != LU_OK)
                return located;
            BinaryReader reader(value, package->package.byte_swapped);
            std::int32_t index = 0;
            if (!reader.read_i32(index))
                return malformed(error, "Truncated reference package index");
            const PackageIndexClassification classified = classify_package_index(
                index, static_cast<std::int32_t>(package->package.exports.entries().size()),
                static_cast<std::int32_t>(package->package.imports.entries().size()));
            if (!classified.valid)
                return malformed(error, "Reference package index is outside the package tables");
            lu_reference_property_value result{};
            result.struct_size = sizeof(result);
            result.property_kind = reference_kind_for_name(tag.root_type_name);
            result.tag_generation = tag.modern ? LU_REFERENCE_TAG_MODERN : LU_REFERENCE_TAG_LEGACY;
            result.package_index = index;
            result.table_index = classified.valid && classified.resolved_index >= 0
                                     ? static_cast<std::int32_t>(classified.resolved_index)
                                     : -1;
            switch (classified.kind) {
            case PackageIndexKind::null_reference:
                result.reference_kind = LU_REFERENCE_NULL;
                break;
            case PackageIndexKind::local_export:
                result.reference_kind = LU_REFERENCE_EXPORT;
                break;
            case PackageIndexKind::imported_reference:
                result.reference_kind = LU_REFERENCE_IMPORT;
                break;
            default:
                result.reference_kind = LU_REFERENCE_INVALID;
                result.table_index = -1;
                break;
            }
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected reference value error");
}

lu_status lu_package_decode_lazy_guid_annotation(const lu_package* package, const uint8_t* data,
                                                 size_t size, lu_lazy_guid_annotation* out,
                                                 lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || data == nullptr || out == nullptr)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, input and output are required", GSection);
            BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                package->package.byte_swapped);
            bool present = false;
            if (!reader.read_bool32(present))
                return malformed(error, "Missing or invalid 32-bit lazy GUID presence marker");
            lu_lazy_guid_annotation result{};
            result.struct_size = sizeof(result);
            if (present) {
                Guid guid;
                if (!reader.read_guid(guid))
                    return malformed(error, "Truncated lazy GUID annotation");
                if (guid == Guid{})
                    return malformed(error, "Lazy GUID annotation is zero");
                result.has_guid = 1U;
                result.guid_words[0] = guid.a;
                result.guid_words[1] = guid.b;
                result.guid_words[2] = guid.c;
                result.guid_words[3] = guid.d;
            }
            result.consumed = static_cast<size_t>(reader.position());
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected lazy GUID annotation error");
}
