#include <libuasset/advanced/property/reference_values.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "package/package_tables.h"

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "reference-value";
constexpr std::size_t GReferenceWidth = 4U;
constexpr std::size_t GGuidWordCount = 4U;
constexpr std::size_t GGuidByteCount = 16U;

bool guid_words_match(const std::uint32_t left[GGuidWordCount],
                      const std::uint32_t right[GGuidWordCount]) noexcept {
    for (std::size_t index = 0U; index < GGuidWordCount; ++index) {
        if (left[index] != right[index])
            return false;
    }
    return true;
}

std::uint32_t reference_kind_for_name(std::string_view name) noexcept {
    if (name == "ObjectProperty")
        return UASSET_REFERENCE_PROPERTY_OBJECT;
    if (name == "ClassProperty")
        return UASSET_REFERENCE_PROPERTY_CLASS;
    if (name == "InterfaceProperty")
        return UASSET_REFERENCE_PROPERTY_INTERFACE;
    if (name == "WeakObjectProperty")
        return UASSET_REFERENCE_PROPERTY_WEAK;
    if (name == "LazyObjectProperty")
        return UASSET_REFERENCE_PROPERTY_LAZY;
    return 0U;
}

uasset_status malformed(uasset_error* error, const char* message) noexcept {
    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY, message, GSection);
}

uasset_status unsupported(uasset_error* error, const char* message) noexcept {
    return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION, message, GSection);
}

/** Match one plain four-byte reference tag in either tag generation. */
uasset_status locate_reference(const Package& package, const uasset_tagged_stream_range& range,
                               std::uint32_t ordinal, TaggedPropertyTag& tag_out,
                               std::span<const std::uint8_t>& value_out, uasset_error* error,
                               std::span<const std::uint8_t>* payload_out = nullptr) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return set_error(error, parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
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
    if (absolute > parsed->payload.size() || GReferenceWidth > parsed->payload.size() - absolute)
        return malformed(error, "Reference value exceeds the parsed payload");
    value_out = parsed->payload.subspan(static_cast<std::size_t>(absolute), GReferenceWidth);
    if (payload_out != nullptr)
        *payload_out = parsed->payload;
    return UASSET_OK;
}
} // namespace

uasset_status uasset_package_get_reference_property_value(uasset_package* package,
                                                          const uasset_tagged_stream_range* range,
                                                          uint32_t ordinal,
                                                          uasset_reference_property_value* out,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || out == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, range and output are required", GSection);
            TaggedPropertyTag tag{};
            std::span<const std::uint8_t> value;
            const uasset_status located =
                locate_reference(package->package, *range, ordinal, tag, value, error);
            if (located != UASSET_OK)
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
            uasset_reference_property_value result{};
            result.struct_size = sizeof(result);
            result.property_kind = reference_kind_for_name(tag.root_type_name);
            result.tag_generation =
                tag.modern ? UASSET_REFERENCE_TAG_MODERN : UASSET_REFERENCE_TAG_LEGACY;
            result.package_index = index;
            result.table_index = classified.valid && classified.resolved_index >= 0
                                     ? static_cast<std::int32_t>(classified.resolved_index)
                                     : -1;
            switch (classified.kind) {
            case PackageIndexKind::null_reference:
                result.reference_kind = UASSET_REFERENCE_NULL;
                break;
            case PackageIndexKind::local_export:
                result.reference_kind = UASSET_REFERENCE_EXPORT;
                break;
            case PackageIndexKind::imported_reference:
                result.reference_kind = UASSET_REFERENCE_IMPORT;
                break;
            default:
                result.reference_kind = UASSET_REFERENCE_INVALID;
                result.table_index = -1;
                break;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected reference value error");
}

uasset_status uasset_package_decode_lazy_guid_annotation(const uasset_package* package,
                                                         const uint8_t* data, size_t size,
                                                         uasset_lazy_guid_annotation* out,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input and output are required", GSection);
            BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                package->package.byte_swapped);
            bool present = false;
            if (!reader.read_bool32(present))
                return malformed(error, "Missing or invalid 32-bit lazy GUID presence marker");
            uasset_lazy_guid_annotation result{};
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
            return UASSET_OK;
        },
        GSection, "Unexpected lazy GUID annotation error");
}

uasset_status uasset_package_encode_reference_value(const uasset_package* package,
                                                    int32_t package_index, uint8_t* out,
                                                    size_t size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr || size != GReferenceWidth) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, output and four output bytes are required", GSection);
            }
            const PackageIndexClassification classified = classify_package_index(
                package_index, static_cast<std::int32_t>(package->package.exports.entries().size()),
                static_cast<std::int32_t>(package->package.imports.entries().size()));
            if (!classified.valid) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Reference package index is outside the package tables",
                                    GSection);
            }
            BinaryWriter writer(package->package.byte_swapped);
            writer.write_i32(package_index);
            std::memcpy(out, writer.bytes().data(), GReferenceWidth);
            return UASSET_OK;
        },
        GSection, "Unexpected reference value encode error");
}

uasset_status uasset_package_encode_lazy_guid_annotation(const uasset_package* package,
                                                         uint8_t has_guid,
                                                         const uint32_t guid_words[4], uint8_t* out,
                                                         size_t size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr || has_guid > 1U ||
                (has_guid != 0U && guid_words == nullptr)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, GUID words and valid presence flag are required",
                                    GSection);
            }
            const std::size_t expected =
                has_guid != 0U ? GReferenceWidth + GGuidByteCount : GReferenceWidth;
            if (size != expected) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Lazy GUID annotation output size does not match presence",
                                    GSection);
            }
            Guid guid{};
            if (has_guid != 0U) {
                guid = Guid{guid_words[0], guid_words[1], guid_words[2], guid_words[3]};
                if (guid.is_zero()) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Present lazy GUID annotation must be nonzero", GSection);
                }
            }
            BinaryWriter writer(package->package.byte_swapped);
            writer.write_bool32(has_guid != 0U);
            if (has_guid != 0U)
                writer.write_guid(guid);
            std::memcpy(out, writer.bytes().data(), expected);
            return UASSET_OK;
        },
        GSection, "Unexpected lazy GUID annotation encode error");
}

uasset_status set_reference_property_value_impl(uasset_package* package,
                                                const uasset_tagged_stream_range* range,
                                                uint32_t ordinal, uint32_t expected_property_kind,
                                                int32_t package_index, bool allow_lazy_retarget,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || expected_property_kind == 0U ||
                expected_property_kind > UASSET_REFERENCE_PROPERTY_LAZY) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, range and a supported reference kind are required",
                                    GSection);
            }
            TaggedPropertyTag tag{};
            std::span<const std::uint8_t> value;
            std::span<const std::uint8_t> payload;
            const uasset_status located =
                locate_reference(package->package, *range, ordinal, tag, value, error, &payload);
            if (located != UASSET_OK)
                return located;
            const std::uint32_t stored_kind = reference_kind_for_name(tag.root_type_name);
            if (stored_kind != expected_property_kind) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Requested reference kind does not match the stored tag",
                                    GSection);
            }
            BinaryReader reader(value, package->package.byte_swapped);
            int32_t original = 0;
            if (!reader.read_i32(original)) {
                return malformed(error, "Truncated reference package index");
            }
            const PackageIndexClassification original_class = classify_package_index(
                original, static_cast<std::int32_t>(package->package.exports.entries().size()),
                static_cast<std::int32_t>(package->package.imports.entries().size()));
            if (!original_class.valid) {
                return malformed(error, "Stored reference index is outside the package tables");
            }
            if (package_index == original)
                return UASSET_OK;
            if (stored_kind == UASSET_REFERENCE_PROPERTY_LAZY && package_index != 0 &&
                !allow_lazy_retarget) {
                return tagged_error(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Lazy reference retarget requires a caller-validated GUID annotation",
                    GSection);
            }
            const PackageIndexClassification replacement = classify_package_index(
                package_index, static_cast<std::int32_t>(package->package.exports.entries().size()),
                static_cast<std::int32_t>(package->package.imports.entries().size()));
            if (!replacement.valid) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Replacement index is outside the same package tables",
                                    GSection);
            }
            std::vector<uint8_t> next(payload.begin(), payload.end());
            const std::size_t offset = static_cast<std::size_t>(range->offset);
            if (offset > next.size() || tag.value_offset > next.size() - offset ||
                GReferenceWidth > next.size() - offset - tag.value_offset) {
                return malformed(error, "Reference value lies outside the export payload");
            }
            BinaryWriter writer(package->package.byte_swapped);
            writer.write_i32(package_index);
            const std::size_t value_offset = offset + static_cast<std::size_t>(tag.value_offset);
            std::copy_n(writer.bytes().begin(), GReferenceWidth,
                        next.begin() + static_cast<std::ptrdiff_t>(value_offset));
            const ExportEntry& entry = package->package.exports.entries()[range->export_index];
            const Status applied = package->package.set_export_payload(
                range->export_index, next, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset);
            return applied ? UASSET_OK : set_error(error, applied.error());
        },
        GSection, "Unexpected reference property edit failure");
}
uasset_status uasset_package_set_reference_property_value(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    uint32_t expected_property_kind, int32_t package_index, uasset_error* error) {
    return set_reference_property_value_impl(package, range, ordinal, expected_property_kind,
                                             package_index, false, error);
}

uasset_status uasset_package_set_lazy_reference_property_value_with_guid_proof(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    int32_t package_index, const uint32_t target_guid_words[4], uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || range == nullptr || target_guid_words == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, range and target GUID proof are required", GSection);
            }
            const bool guid_present = package_index != 0;
            if (!guid_present) {
                for (std::size_t index = 0U; index < GGuidWordCount; ++index) {
                    if (target_guid_words[index] != 0U) {
                        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                            "Null lazy reference retarget requires zero GUID words",
                                            GSection);
                    }
                }
                return set_reference_property_value_impl(
                    package, range, ordinal, UASSET_REFERENCE_PROPERTY_LAZY, 0, true, error);
            }
            const Package& source = package->package;
            const std::size_t export_count = source.exports.entries().size();
            const std::int64_t export_index = static_cast<std::int64_t>(package_index) - 1;
            if (export_index < 0 || static_cast<std::size_t>(export_index) >= export_count) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Lazy retarget must point to an existing local export",
                                    GSection);
            }
            const ExportEntry& target =
                source.exports.entries()[static_cast<std::size_t>(export_index)];
            if (!target.has_script_offsets || target.script_serialization_start_offset != 0 ||
                target.script_serialization_end_offset <= 0) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Lazy retarget requires an authoritative target script frame",
                                    GSection);
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(static_cast<std::uint32_t>(export_index), payload) ||
                static_cast<std::uint64_t>(target.script_serialization_end_offset) >
                    payload.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Target export payload does not contain its script boundary",
                                    GSection);
            }
            uasset_lazy_guid_annotation annotation{};
            const uasset_status decoded = uasset_package_decode_lazy_guid_annotation(
                package,
                payload.data() + static_cast<std::size_t>(target.script_serialization_end_offset),
                payload.size() - static_cast<std::size_t>(target.script_serialization_end_offset),
                &annotation, error);
            if (decoded != UASSET_OK)
                return decoded;
            if (annotation.has_guid == 0U ||
                !guid_words_match(annotation.guid_words, target_guid_words)) {
                return tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Target object does not carry the caller-validated lazy GUID annotation",
                    GSection);
            }
            return set_reference_property_value_impl(package, range, ordinal,
                                                     UASSET_REFERENCE_PROPERTY_LAZY, package_index,
                                                     true, error);
        },
        GSection, "Unexpected lazy reference retarget failure");
}
