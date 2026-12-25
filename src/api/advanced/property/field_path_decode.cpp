#include <libuasset/advanced/property/field_path.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "package/package_tables.h"

struct lu_field_path_value {
    uint32_t flags = 0;
    int32_t owner_package_index = 0;
    lu_reference_kind owner_kind = LU_REFERENCE_NULL;
    int32_t owner_table_index = -1;
    std::vector<lu_name_ref> segments;
    std::string path;
};

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "field-path-property";
constexpr std::size_t GNameWireBytes = 8U;
constexpr std::uint32_t GMaxFieldPathCount = 0x7FFFFFFFU;

lu_status malformed(lu_error* error, const char* message) noexcept {
    return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY, message, GSection);
}

lu_status unsupported(lu_error* error, const char* message) noexcept {
    return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION, message, GSection);
}

lu_status normalize_error(lu_error* error, const Error& source) {
    if (source.category == ErrorCategory::malformed_structure) {
        return set_error(error, make_error(ErrorCategory::malformed_property, source.message,
                                           GSection, source.offset));
    }
    return set_error(error, source);
}

lu_status locate_field_path(const Package& package, const lu_tagged_stream_range& range,
                            std::uint32_t ordinal, std::span<const std::uint8_t>& value_out,
                            lu_error* error) {
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return set_error(error, parsed.error());
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "FieldPath property ordinal is out of range", GSection);
    const TaggedPropertyTag& tag = tags[ordinal];
    if (tag.has_unknown_flags || tag.has_binary_or_native_serialize || tag.skipped_serialize ||
        tag.bool_true || !tag.has_value_bytes)
        return unsupported(error, "FieldPath tag has unsupported flags or no value bytes");
    if (tag.array_index < 0)
        return malformed(error, "FieldPath tag array index is negative");
    if (tag.modern) {
        if (tag.type_tree.size() != 1U)
            return unsupported(error, "Modern FieldPath tag lacks an exact root type");
        const TypeNameNode& root = tag.type_tree.front();
        if (root.name.number != 0 || !root.children.empty())
            return unsupported(error, "Modern FieldPath tag has unsupported type parameters");
    }
    if (tag.root_type_name != "FieldPathProperty")
        return unsupported(error, "Tag is not a FieldPathProperty");
    const std::uint64_t absolute = range.offset + tag.value_offset;
    if (absolute > parsed->payload.size() || tag.value_size > parsed->payload.size() - absolute)
        return malformed(error, "FieldPath value exceeds the parsed payload");
    value_out = parsed->payload.subspan(static_cast<std::size_t>(absolute),
                                        static_cast<std::size_t>(tag.value_size));
    return LU_OK;
}

lu_status decode_field_path(const Package& package, std::span<const std::uint8_t> bytes,
                            lu_field_path_value& out, lu_error* error) {
    BinaryReader reader(bytes, package.byte_swapped);
    std::int32_t count = 0;
    if (!reader.read_i32(count))
        return malformed(error, "Truncated FieldPath segment count");
    if (count < 0)
        return malformed(error, "FieldPath segment count is negative");
    const ParseLimits& limits = package.limits;
    if (static_cast<std::uint64_t>(count) > limits.max_container_elements ||
        static_cast<std::uint64_t>(count) > reader.remaining() / GNameWireBytes)
        return malformed(error, "FieldPath segment count exceeds remaining wire bounds");
    std::vector<NameRef> references;
    references.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        NameRef reference{};
        if (!reader.read_name_ref(reference))
            return malformed(error, "Truncated FieldPath segment name");
        if (!package.names.validate_reference(reference, limits))
            return malformed(error, "FieldPath segment name is outside the name table");
        references.push_back(reference);
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const bool owner_gate = versions.field_path_owner_serialized();
    std::int32_t owner = 0;
    PackageIndexClassification owner_class{};
    lu_field_path_value result{};
    if (owner_gate) {
        if (!reader.read_i32(owner))
            return malformed(error, "Truncated FieldPath owner package index");
        owner_class = classify_package_index(
            owner, static_cast<std::int32_t>(package.exports.entries().size()),
            static_cast<std::int32_t>(package.imports.entries().size()));
        if (!owner_class.valid)
            return malformed(error, "FieldPath owner package index is outside the package tables");
        result.flags |= LU_FIELD_PATH_FLAG_OWNER_SERIALIZED;
        result.owner_package_index = owner;
        result.owner_table_index = owner_class.resolved_index >= 0
                                       ? static_cast<std::int32_t>(owner_class.resolved_index)
                                       : -1;
        switch (owner_class.kind) {
        case PackageIndexKind::null_reference:
            result.owner_kind = LU_REFERENCE_NULL;
            break;
        case PackageIndexKind::local_export:
            result.owner_kind = LU_REFERENCE_EXPORT;
            break;
        case PackageIndexKind::imported_reference:
            result.owner_kind = LU_REFERENCE_IMPORT;
            break;
        default:
            result.owner_kind = LU_REFERENCE_INVALID;
            break;
        }
    }
    if (!reader.at_end())
        return malformed(error, "Trailing bytes after FieldPath value");

    bool normalized_single_none = false;
    if (references.size() == 1U && package.names.is_none(references.front())) {
        references.clear();
        normalized_single_none = true;
        result.flags |= LU_FIELD_PATH_FLAG_NORMALIZED_EMPTY;
    }
    if (owner_gate && owner == 0) {
        references.clear();
        result.flags |= LU_FIELD_PATH_FLAG_NORMALIZED_EMPTY;
    }
    result.segments.reserve(references.size());
    for (const NameRef& reference : references)
        result.segments.push_back({reference.index, reference.number});

    if (owner_gate && owner != 0 && !normalized_single_none) {
        const ValueResult<std::string> path = resolve_object_path(package, owner, {});
        if (!path)
            return normalize_error(error, path.error());
        result.path = *path;
    } else if (!references.empty()) {
        for (std::size_t index = 0; index < references.size(); ++index) {
            if (index != 0U)
                result.path.push_back('.');
            const ValueResult<std::string> part = package.names.resolve_utf8(references[index]);
            if (!part)
                return normalize_error(error, part.error());
            result.path += *part;
        }
    }
    out = std::move(result);
    return LU_OK;
}
} // namespace

lu_status lu_package_get_field_path_property(lu_package* package,
                                             const lu_tagged_stream_range* range, uint32_t ordinal,
                                             lu_field_path_value** out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || range == nullptr || out == nullptr)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, range and output are required", GSection);
            std::span<const std::uint8_t> value;
            const lu_status located =
                locate_field_path(package->package, *range, ordinal, value, error);
            if (located != LU_OK)
                return located;
            std::unique_ptr<lu_field_path_value> decoded = std::make_unique<lu_field_path_value>();
            const lu_status status = decode_field_path(package->package, value, *decoded, error);
            if (status != LU_OK)
                return status;
            *out = decoded.release();
            return LU_OK;
        },
        GSection, "Unexpected FieldPath property error");
}

lu_status lu_package_encode_field_path_value(const lu_package* package,
                                             const lu_field_path_spec* value, uint8_t** out_data,
                                             size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || value == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, field path description and outputs are required",
                                    GSection);
            }
            if (value->struct_size != 0U && value->struct_size < sizeof(lu_field_path_spec)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "lu_field_path_spec.struct_size is too small", GSection);
            }
            if ((value->segment_count != 0U && value->segments == nullptr) ||
                value->segment_count > GMaxFieldPathCount ||
                static_cast<std::uint64_t>(value->segment_count) >
                    package->package.limits.max_container_elements) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "FieldPath segment count is invalid or exceeds limits",
                                    GSection);
            }
            const Package& source = package->package;
            const VersionView versions(source.summary.versions, source.summary.custom_versions);
            const bool owner_gate = versions.field_path_owner_serialized();
            const bool has_owner = value->owner_package_index != 0;
            if (!has_owner && value->segment_count != 0U) {
                return tagged_error(
                    error, LU_ERROR_INVALID_ARGUMENT,
                    "FieldPath segments require a nonzero owner; no owner normalizes to an "
                    "empty path with segment_count zero",
                    GSection);
            }
            std::vector<NameRef> segments;
            if (has_owner) {
                const PackageIndexClassification owner = classify_package_index(
                    value->owner_package_index,
                    static_cast<std::int32_t>(source.exports.entries().size()),
                    static_cast<std::int32_t>(source.imports.entries().size()));
                if (!owner.valid) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                        "FieldPath owner is outside the package tables", GSection);
                }
                if (!owner_gate) {
                    return tagged_error(error, LU_ERROR_UNSUPPORTED_VERSION,
                                        "FieldPath owner requires the stored owner version gate",
                                        GSection);
                }
                segments.reserve(value->segment_count);
                for (std::uint32_t index = 0U; index < value->segment_count; ++index) {
                    const NameRef reference{value->segments[index].index,
                                            value->segments[index].number};
                    if (!source.names.validate_reference(reference, source.limits)) {
                        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                            "FieldPath segment name is outside the name table",
                                            GSection);
                    }
                    segments.push_back(reference);
                }
            }
            BinaryWriter writer(source.byte_swapped);
            writer.write_i32(static_cast<std::int32_t>(segments.size()));
            for (const NameRef& reference : segments)
                writer.write_name_ref(reference);
            if (owner_gate)
                writer.write_i32(value->owner_package_index);
            const std::vector<uint8_t> bytes = writer.take_bytes();
            return publish_lu_bytes(bytes, out_data, out_size, "FieldPath output allocation failed",
                                    GSection, error);
        },
        GSection, "Unexpected FieldPath encode error");
}

lu_status lu_field_path_get_view(const lu_field_path_value* value, lu_field_path_view* out,
                                 lu_error* error) {
    if (value == nullptr || out == nullptr)
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "FieldPath value and output are required", GSection);
    lu_field_path_view view{};
    view.struct_size = sizeof(view);
    view.flags = value->flags;
    view.owner_package_index = value->owner_package_index;
    view.owner_reference_kind = value->owner_kind;
    view.owner_table_index = value->owner_table_index;
    view.segment_count = static_cast<uint32_t>(value->segments.size());
    view.segments = value->segments.empty() ? nullptr : value->segments.data();
    view.path = value->path.c_str();
    view.path_length = value->path.size();
    *out = view;
    if (error != nullptr)
        lu_error_clear(error);
    return LU_OK;
}

void lu_field_path_release(lu_field_path_value* value) {
    delete value;
}

lu_status lu_package_field_path_owner_serialized(const lu_package* package, uint8_t* out_serialized,
                                                 lu_error* error) {
    if (package == nullptr || out_serialized == nullptr)
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Package and output are required",
                            GSection);
    const VersionView versions(package->package.summary.versions,
                               package->package.summary.custom_versions);
    *out_serialized = versions.field_path_owner_serialized() ? 1U : 0U;
    if (error != nullptr)
        lu_error_clear(error);
    return LU_OK;
}
