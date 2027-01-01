// SPDX-License-Identifier: MPL-2.0

#include "property/delegate_codec.h"

#include <limits>
#include <utility>

#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "package/package.h"
#include "package/package_lookup.h"
#include "property/property_values_detail.h"
#include "schema/immutable_struct_decode.h"
#include "schema/immutable_struct_schema.h"
#include "schema/schema_node_view.h"
#include "schema/struct_schema_resolution.h"

namespace libuasset::delegate_detail {
namespace {

constexpr std::int32_t GPayloadMarkerVersion = 262;
constexpr std::int32_t GCompactPayloadVersion = 263;
constexpr std::size_t GMinDelegateBytes = 12U;
constexpr std::size_t GPayloadMarkerBytes = 4U;
constexpr std::string_view GPayloadSuffix = "[bHasPayload]";
constexpr const char* GPackageIndexOutsideMessage =
    "Delegate object package index is outside the package tables";
constexpr const char* GFunctionNameOutsideMessage =
    "Delegate function FName is outside the name table";

Error context_error(const DelegateErrorContext& context, ErrorCategory category,
                    std::string message) {
    if (context.offset.has_value())
        return make_error(category, std::move(message), context.section, *context.offset);
    return make_error(category, std::move(message), context.section);
}

Error malformed(const DelegateErrorContext& context, const char* message) {
    return context_error(context, ErrorCategory::malformed_property, message);
}

SerializationContext archive_context(const Package& package) {
    return SerializationContext(package.summary.versions, package.summary.custom_versions,
                                package.limits);
}

/** Shared validated FScriptDelegate header fields and classifications. */
struct DelegateHeader {
    std::int32_t package_index = 0;
    NameRef function{};
    PackageIndexClassification classification;
    bool has_function = false;
    bool is_unbound = false;
    bool is_compactable = false;
};

/** Classifies one stored package index and function name pair. */
DelegateHeader classify_delegate_header(const Package& package, std::int32_t package_index,
                                        const NameRef& function) {
    DelegateHeader header;
    header.package_index = package_index;
    header.function = function;
    header.classification = classify_package_index_for(package, package_index);
    header.has_function = !package.names.is_none(function);
    header.is_unbound = package_index == 0 && !header.has_function;
    header.is_compactable = package_index == 0 || !header.has_function;
    return header;
}

/** True when the function FName string carries the compact payload suffix. */
bool has_payload_suffix(const Package& package, const NameRef& function, bool& entry_missing) {
    entry_missing = false;
    const NameEntry* entry = package.names.get(function.index);
    if (entry == nullptr) {
        entry_missing = true;
        return false;
    }
    const std::string base = entry->name.to_utf8();
    return base.size() >= GPayloadSuffix.size() &&
           base.compare(base.size() - GPayloadSuffix.size(), GPayloadSuffix.size(),
                        GPayloadSuffix) == 0;
}

/** Reads and validates the shared object-index/function-name record header. */
ValueResult<DelegateHeader> read_delegate_header(const Package& package, LoadArchive& archive,
                                                 const DelegateErrorContext& context) {
    std::int32_t object_index = 0;
    if (!archive.i32(object_index)) {
        return std::unexpected(
            malformed(context, "Truncated FScriptDelegate object package index"));
    }
    DelegateHeader header = classify_delegate_header(package, object_index, {});
    if (!header.classification.valid) {
        return std::unexpected(malformed(context, GPackageIndexOutsideMessage));
    }
    NameRef function{};
    if (!archive.name_ref(function)) {
        return std::unexpected(malformed(context, "Truncated FScriptDelegate function FName"));
    }
    if (!package.names.validate_reference(function, package.limits)) {
        return std::unexpected(malformed(context, GFunctionNameOutsideMessage));
    }
    return classify_delegate_header(package, object_index, function);
}

/** Writes the shared object-index/function-name record header. */
Status write_delegate_header(SaveArchive& archive, std::int32_t package_index,
                             const NameRef& function) {
    const Status index_status = archive.i32(package_index);
    if (!index_status) {
        return index_status;
    }
    return archive.name_ref(function);
}

Status decode_payload(const DelegateErrorContext& context, DelegatePayloadDecoder* payload_decoder,
                      BinaryReader& reader, std::uint64_t record_start,
                      DecodedDelegateRecord& result) {
    if (payload_decoder == nullptr) {
        return std::unexpected(
            context_error(context, ErrorCategory::schema_unresolved,
                          "Delegate payload bytes require the delegate signature schema"));
    }
    const std::uint64_t payload_position = reader.position();
    const std::uint64_t available = reader.remaining();
    std::uint32_t schema_kind = 0U;
    std::uint64_t scalar = 0U;
    std::optional<std::string> text;
    std::uint64_t consumed = 0U;
    const Status decoded =
        payload_decoder->decode(reader, record_start, schema_kind, scalar, text, consumed);
    if (!decoded)
        return std::unexpected(decoded.error());
    if (consumed > available) {
        return std::unexpected(
            malformed(context, "Delegate payload decoder returned an invalid byte extent"));
    }
    if (consumed != 0U) {
        const ValueResult<std::span<const std::uint8_t>> skipped =
            reader.read_span(static_cast<std::size_t>(consumed));
        if (!skipped)
            return std::unexpected(skipped.error());
    }
    result.has_payload = 1U;
    result.zero_length_payload = consumed == 0U ? 1U : 0U;
    result.payload_schema_kind = schema_kind;
    result.payload_scalar = scalar;
    result.payload_offset = payload_position - record_start;
    result.payload_size = consumed;
    result.payload_text = std::move(text);
    return {};
}

Status decode_record_into(const Package& package, LoadArchive& archive, const VersionView& versions,
                          DelegatePayloadDecoder* payload_decoder,
                          const DelegateErrorContext& context, DecodedDelegateRecord& result) {
    const std::uint64_t record_start = archive.position();
    const ValueResult<DelegateHeader> header = read_delegate_header(package, archive, context);
    if (!header) {
        return std::unexpected(header.error());
    }
    result.package_index = header->package_index;
    result.classification = header->classification;
    result.function = header->function;
    result.has_function_name = header->has_function ? 1U : 0U;
    result.is_unbound = header->is_unbound ? 1U : 0U;
    result.is_compactable = header->is_compactable ? 1U : 0U;

    const std::int32_t payload_version = versions.delegate_payload_version();
    if (payload_version == GPayloadMarkerVersion) {
        bool has_payload = false;
        if (!archive.bool32(has_payload)) {
            return std::unexpected(
                malformed(context, "Missing or invalid v262 delegate payload marker"));
        }
        result.has_payload_marker = 1U;
        result.payload_marker = has_payload ? 1U : 0U;
        if (has_payload) {
            const Status decoded =
                decode_payload(context, payload_decoder, archive.reader(), record_start, result);
            if (!decoded)
                return std::unexpected(decoded.error());
        }
    } else if (payload_version >= GCompactPayloadVersion) {
        bool entry_missing = false;
        const bool suffix = has_payload_suffix(package, header->function, entry_missing);
        if (entry_missing) {
            return std::unexpected(malformed(context, "Delegate function FName entry is missing"));
        }
        if (suffix) {
            result.compact_payload_suffix = 1U;
            const Status decoded =
                decode_payload(context, payload_decoder, archive.reader(), record_start, result);
            if (!decoded)
                return std::unexpected(decoded.error());
        }
    }
    result.wire_size = static_cast<std::size_t>(archive.position() - record_start);
    return {};
}

} // namespace

ValueResult<DecodedDelegateRecord>
decode_delegate_record(const Package& package, BinaryReader& reader, const VersionView& versions,
                       DelegatePayloadDecoder* payload_decoder, const DelegateErrorContext& error) {
    LoadArchive archive(reader, archive_context(package));
    DecodedDelegateRecord result{};
    const Status decoded =
        decode_record_into(package, archive, versions, payload_decoder, error, result);
    if (!decoded)
        return std::unexpected(decoded.error());
    return result;
}

ValueResult<DecodedDelegateExtent> decode_delegate_single(const Package& package,
                                                          std::span<const std::uint8_t> bytes,
                                                          const VersionView& versions,
                                                          DelegatePayloadDecoder* payload_decoder,
                                                          const DelegateDecodeOptions& options) {
    BinaryReader reader(bytes, package.byte_swapped);
    LoadArchive archive(reader, archive_context(package));
    DecodedDelegateExtent extent;
    const Status decoded = decode_record_into(package, archive, versions, payload_decoder,
                                              options.error, extent.record);
    if (!decoded)
        return std::unexpected(decoded.error());
    if (options.require_end && !reader.at_end()) {
        return std::unexpected(
            malformed(options.error, "Trailing bytes after FScriptDelegate record"));
    }
    extent.wire_size = static_cast<std::size_t>(reader.position());
    return extent;
}

ValueResult<std::vector<DecodedMulticastEntry>>
decode_multicast_delegate(const Package& package, std::span<const std::uint8_t> bytes,
                          const VersionView& versions, DelegatePayloadDecoder* payload_decoder,
                          const MulticastDecodeOptions& options) {
    BinaryReader reader(bytes, package.byte_swapped);
    LoadArchive archive(reader, archive_context(package));
    std::int32_t count = 0;
    if (!archive.i32(count)) {
        return std::unexpected(
            malformed(options.error, "Truncated multicast delegate invocation count"));
    }
    if (count < 0) {
        return std::unexpected(
            malformed(options.error, "Multicast delegate invocation count is negative"));
    }
    const std::size_t minimum_record = versions.delegate_payload_version() == GPayloadMarkerVersion
                                           ? GMinDelegateBytes + GPayloadMarkerBytes
                                           : GMinDelegateBytes;
    if (static_cast<std::uint64_t>(count) > package.limits.max_container_elements ||
        static_cast<std::uint64_t>(count) > archive.remaining() / minimum_record) {
        return std::unexpected(
            malformed(options.error, "Multicast delegate count exceeds remaining wire bounds"));
    }
    std::vector<DecodedMulticastEntry> entries;
    entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        DecodedMulticastEntry record;
        record.wire_offset = static_cast<std::size_t>(archive.position());
        const Status decoded = decode_record_into(package, archive, versions, payload_decoder,
                                                  options.error, record.record);
        if (!decoded)
            return std::unexpected(decoded.error());
        entries.push_back(std::move(record));
    }
    if (options.require_end && !reader.at_end()) {
        return std::unexpected(
            malformed(options.error, "Trailing bytes after multicast delegate records"));
    }
    if (options.compact_entries) {
        std::size_t kept = 0U;
        for (std::size_t index = 0U; index < entries.size(); ++index) {
            if (entries[index].record.is_compactable != 0U)
                continue;
            if (kept != index)
                entries[kept] = std::move(entries[index]);
            ++kept;
        }
        entries.resize(kept);
    }
    return entries;
}

Status validate_delegate_spec(const Package& package, const DelegateEncodeSpec& value,
                              const DelegateErrorContext& error) {
    if ((!value.payload.empty() && value.payload.data() == nullptr) ||
        value.payload.size() > GDelegateMaxPayloadBytes ||
        (!value.payload_present && !value.payload.empty())) {
        return std::unexpected(context_error(error, ErrorCategory::invalid_argument,
                                             "Invalid delegate function or payload description"));
    }
    const DelegateHeader header =
        classify_delegate_header(package, value.package_index, value.function);
    if (!header.classification.valid) {
        return std::unexpected(
            context_error(error, ErrorCategory::invalid_argument, GPackageIndexOutsideMessage));
    }
    if (!package.names.validate_reference(value.function, package.limits)) {
        return std::unexpected(
            context_error(error, ErrorCategory::invalid_argument, GFunctionNameOutsideMessage));
    }
    if (value.has_function_name == !header.has_function) {
        return std::unexpected(
            context_error(error, ErrorCategory::invalid_argument,
                          "Delegate function name flag disagrees with its stored FName"));
    }
    if (value.payload_present && header.is_compactable) {
        return std::unexpected(
            context_error(error, ErrorCategory::invalid_argument,
                          "An unbound or None-function delegate cannot carry payload bytes"));
    }
    return {};
}

Status encode_delegate_record(const Package& package, const DelegateEncodeSpec& value,
                              const VersionView& versions, BinaryWriter& writer,
                              const DelegateErrorContext& error) {
    SaveArchive archive(writer, archive_context(package));
    const Status header = write_delegate_header(archive, value.package_index, value.function);
    if (!header) {
        return header;
    }
    const std::int32_t payload_version = versions.delegate_payload_version();
    if (payload_version == GPayloadMarkerVersion) {
        const Status marker = archive.bool32(value.payload_present);
        if (!marker) {
            return marker;
        }
        if (value.payload_present && !value.payload.empty()) {
            const Status payload = archive.bytes(value.payload);
            if (!payload) {
                return payload;
            }
        }
        return {};
    }
    if (payload_version >= GCompactPayloadVersion) {
        bool entry_missing = false;
        const bool suffix = has_payload_suffix(package, value.function, entry_missing);
        if (entry_missing) {
            return std::unexpected(context_error(error, ErrorCategory::malformed_property,
                                                 "Delegate function FName entry is missing"));
        }
        if (suffix != value.payload_present) {
            return std::unexpected(context_error(
                error, ErrorCategory::invalid_argument,
                "Compact delegate payload presence disagrees with the function name suffix"));
        }
        if (value.payload_present && !value.payload.empty()) {
            const Status payload = archive.bytes(value.payload);
            if (!payload) {
                return payload;
            }
        }
        return {};
    }
    if (value.payload_present || !value.payload.empty()) {
        return std::unexpected(context_error(
            error, ErrorCategory::unsupported_version,
            "Delegate payload bytes require FortniteMain delegate version 262 or later"));
    }
    return {};
}

Status encode_multicast_delegate(const Package& package,
                                 std::span<const DelegateEncodeSpec> entries,
                                 const VersionView& versions, BinaryWriter& writer,
                                 const DelegateErrorContext& error) {
    std::int32_t emitted = 0;
    std::vector<const DelegateEncodeSpec*> kept;
    kept.reserve(entries.size());
    for (const DelegateEncodeSpec& entry : entries) {
        const Status valid = validate_delegate_spec(package, entry, error);
        if (!valid)
            return std::unexpected(valid.error());
        const DelegateHeader header =
            classify_delegate_header(package, entry.package_index, entry.function);
        if (header.is_compactable)
            continue;
        kept.push_back(&entry);
        ++emitted;
    }
    {
        SaveArchive archive(writer, archive_context(package));
        const Status count = archive.i32(emitted);
        if (!count) {
            return count;
        }
    }
    for (const DelegateEncodeSpec* entry : kept) {
        const Status encoded = encode_delegate_record(package, *entry, versions, writer, error);
        if (!encoded)
            return std::unexpected(encoded.error());
    }
    return {};
}

namespace {

constexpr const char* GPayloadSection = "delegate-payload";
constexpr std::size_t GPayloadDescriptorDepthLimit = 16U;
constexpr std::uint64_t GPayloadMinimumDescriptorBytes = 32U;

Error payload_error(ErrorCategory category, const char* message, std::uint64_t offset) {
    return make_error(category, message, GPayloadSection, offset);
}

Status read_payload_name_ref(BinaryReader& reader, const Package& package, NameRef& out) {
    if (!reader.read_name_ref(out)) {
        return std::unexpected(payload_error(ErrorCategory::malformed_property,
                                             "Truncated delegate payload descriptor",
                                             reader.position()));
    }
    if (!package.names.validate_reference(out, package.limits)) {
        return std::unexpected(payload_error(ErrorCategory::malformed_property,
                                             "Delegate payload descriptor FName is outside the "
                                             "name table",
                                             reader.position()));
    }
    return {};
}

Status read_payload_descriptor_list(BinaryReader& reader, const Package& package, std::size_t depth,
                                    std::vector<DelegatePayloadFieldDescriptor>& out) {
    if (depth > GPayloadDescriptorDepthLimit) {
        return std::unexpected(payload_error(ErrorCategory::malformed_property,
                                             "Delegate payload descriptor nesting exceeds limit",
                                             reader.position()));
    }
    std::int32_t count = 0;
    if (!reader.read_i32(count)) {
        return std::unexpected(payload_error(ErrorCategory::malformed_property,
                                             "Truncated delegate payload descriptor count",
                                             reader.position()));
    }
    if (count < 0 || static_cast<std::uint64_t>(count) > package.limits.max_container_elements ||
        static_cast<std::uint64_t>(count) > reader.remaining() / GPayloadMinimumDescriptorBytes) {
        return std::unexpected(payload_error(ErrorCategory::malformed_property,
                                             "Delegate payload descriptor count is invalid",
                                             reader.position()));
    }
    out.resize(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        DelegatePayloadFieldDescriptor& field = out[static_cast<std::size_t>(index)];
        Status status = read_payload_name_ref(reader, package, field.field_name);
        if (status)
            status = read_payload_name_ref(reader, package, field.property_type_name);
        if (status)
            status = read_payload_name_ref(reader, package, field.extended_type_name);
        if (!status)
            return status;
        status = read_payload_descriptor_list(reader, package, depth + 1U, field.inner_fields);
        if (!status)
            return status;
    }
    return {};
}

bool is_payload_leaf_type(std::string_view name) {
    static constexpr std::string_view GLeafTypes[] = {"BoolProperty",
                                                      "Int8Property",
                                                      "Int16Property",
                                                      "IntProperty",
                                                      "Int64Property",
                                                      "UInt16Property",
                                                      "UInt32Property",
                                                      "UInt64Property",
                                                      "FloatProperty",
                                                      "DoubleProperty",
                                                      "NameProperty",
                                                      "StrProperty",
                                                      "Utf8StrProperty",
                                                      "AnsiStrProperty",
                                                      "TextProperty",
                                                      "FieldPathProperty",
                                                      "DelegateProperty",
                                                      "MulticastInlineDelegateProperty",
                                                      "MulticastSparseDelegateProperty",
                                                      "ObjectProperty",
                                                      "ClassProperty",
                                                      "InterfaceProperty",
                                                      "WeakObjectProperty",
                                                      "LazyObjectProperty",
                                                      "SoftObjectProperty",
                                                      "SoftClassProperty",
                                                      "AssetObjectProperty"};
    for (const std::string_view leaf : GLeafTypes) {
        if (name == leaf)
            return true;
    }
    return false;
}

Status resolve_payload_name(const Package& package, const NameRef& reference, std::string& out) {
    const ValueResult<std::string> text = package.names.resolve_utf8(reference);
    if (!text) {
        return std::unexpected(payload_error(ErrorCategory::malformed_property,
                                             "Delegate payload descriptor name cannot resolve",
                                             reference.index));
    }
    out = *text;
    return {};
}

bool is_core_struct_path(std::string_view extended, std::string_view& short_name,
                         std::string_view& owner) {
    short_name = extended;
    owner = {};
    const std::size_t dot = extended.rfind('.');
    if (dot == std::string_view::npos)
        return true;
    owner = extended.substr(0U, dot);
    short_name = extended.substr(dot + 1U);
    return owner == "/Script/CoreUObject" || owner == "CoreUObject";
}

bool payload_struct_path(const PropertyTypeSpec& type, std::string& path) {
    if (type.name != "StructProperty" || type.children.empty() || type.children[0].name.empty())
        return false;
    const PropertyTypeSpec& node = type.children[0];
    if (!node.children.empty() && !node.children[0].name.empty()) {
        path = node.children[0].name + "." + node.name;
    } else {
        path = node.name;
    }
    return true;
}

Status reject_unsupported_nested_structs(const PropertyTypeSpec& type) {
    for (const PropertyTypeSpec& child : type.children) {
        if (child.name == "StructProperty") {
            std::string path;
            if (!payload_struct_path(child, path)) {
                return std::unexpected(payload_error(
                    ErrorCategory::schema_unresolved,
                    "Delegate payload schema StructProperty lacks a struct path", 0U));
            }
            std::string_view leaf;
            std::string_view owner;
            if (!is_core_struct_path(path, leaf, owner)) {
                return std::unexpected(payload_error(
                    ErrorCategory::schema_unresolved,
                    "Delegate payload schema container of non-CoreUObject struct is unsupported",
                    0U));
            }
        }
        const Status nested = reject_unsupported_nested_structs(child);
        if (!nested)
            return nested;
    }
    return {};
}

Status resolve_payload_struct_fields(const Package& package, std::string_view path, NameRef ref,
                                     std::size_t depth,
                                     std::vector<immutable_struct::FieldSchema>& out);

Status attach_nested_payload_struct_fields(const Package& package,
                                           std::vector<immutable_struct::FieldSchema>& fields,
                                           std::size_t depth) {
    for (immutable_struct::FieldSchema& field : fields) {
        if (field.type.name != "StructProperty") {
            const Status supported = reject_unsupported_nested_structs(field.type);
            if (!supported)
                return supported;
            continue;
        }
        std::string path;
        if (!payload_struct_path(field.type, path)) {
            return std::unexpected(
                payload_error(ErrorCategory::schema_unresolved,
                              "Delegate payload nested StructProperty lacks a struct path", 0U));
        }
        std::string_view leaf;
        std::string_view owner;
        if (is_core_struct_path(path, leaf, owner))
            continue;
        const Status nested =
            resolve_payload_struct_fields(package, path, {}, depth + 1U, field.nested);
        if (!nested)
            return nested;
    }
    return {};
}

Status resolve_payload_struct_fields(const Package& package, std::string_view path, NameRef ref,
                                     std::size_t depth,
                                     std::vector<immutable_struct::FieldSchema>& out) {
    if (depth > GPayloadDescriptorDepthLimit) {
        return std::unexpected(payload_error(ErrorCategory::schema_unresolved,
                                             "Delegate payload struct schema nesting exceeds limit",
                                             ref.index));
    }
    const ValueResult<std::optional<std::uint32_t>> export_index =
        find_export_index_by_path(package, path);
    if (!export_index || !export_index->has_value()) {
        return std::unexpected(payload_error(
            ErrorCategory::schema_unresolved,
            "Delegate payload struct field requires a resolvable UScriptStruct schema", ref.index));
    }
    const std::uint32_t index = **export_index;
    if (index >= static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(payload_error(ErrorCategory::schema_unresolved,
                                             "Delegate payload struct export index is out of range",
                                             ref.index));
    }
    StructSchemaResolution resolution =
        resolve_local_script_struct_schema(package, static_cast<std::int32_t>(index) + 1);
    if (resolution.status != StructSchemaResolutionStatus::resolved) {
        return std::unexpected(
            payload_error(ErrorCategory::schema_unresolved,
                          "Delegate payload struct field schema cannot be resolved", ref.index));
    }
    const schema_detail::SchemaNodeView view{resolution.schema.nodes};
    std::vector<immutable_struct::FieldSchema> fields;
    const Status built = immutable_struct::build_fields_from_schema(package, view, 0U, fields);
    if (!built) {
        return std::unexpected(payload_error(built.error().category == ErrorCategory::none
                                                 ? ErrorCategory::schema_unresolved
                                                 : built.error().category,
                                             built.error().message.c_str(), ref.index));
    }
    const Status nested = attach_nested_payload_struct_fields(package, fields, depth);
    if (!nested)
        return nested;
    out = std::move(fields);
    return {};
}

Status build_payload_struct_type(const Package& package, std::string_view extended, NameRef ref,
                                 bool allow_non_core_struct, PropertyTypeSpec& out) {
    if (extended.empty() || package.names.is_none(ref)) {
        return std::unexpected(payload_error(
            ErrorCategory::schema_unresolved,
            "Delegate payload StructProperty requires an ExtendedTypeName struct path", ref.index));
    }
    std::string_view short_name;
    std::string_view owner_name;
    const bool core_struct = is_core_struct_path(extended, short_name, owner_name);
    if (short_name.empty()) {
        return std::unexpected(payload_error(ErrorCategory::malformed_property,
                                             "Delegate payload struct path has no struct name",
                                             ref.index));
    }
    if (!core_struct && !allow_non_core_struct) {
        // shortcut: schema-backed non-core structs are decoded only as direct top-level
        // payload fields; upgrade if container element decoding gains schema context.
        return std::unexpected(payload_error(
            ErrorCategory::schema_unresolved,
            "Delegate payload struct field inside a container requires a resolvable UScriptStruct "
            "schema",
            ref.index));
    }
    out.name = "StructProperty";
    PropertyTypeSpec struct_node;
    struct_node.name = std::string(short_name);
    PropertyTypeSpec owner;
    owner.name = core_struct ? std::string("/Script/CoreUObject") : std::string(owner_name);
    struct_node.children.push_back(std::move(owner));
    out.children.push_back(std::move(struct_node));
    return {};
}

Status build_payload_type_spec(const Package& package, const DelegatePayloadFieldDescriptor& field,
                               std::size_t depth, PropertyTypeSpec& out,
                               bool allow_non_core_struct = false) {
    if (depth > GPayloadDescriptorDepthLimit) {
        return std::unexpected(payload_error(ErrorCategory::malformed_property,
                                             "Delegate payload type nesting exceeds limit",
                                             field.field_name.index));
    }
    std::string type_name;
    Status status = resolve_payload_name(package, field.property_type_name, type_name);
    if (!status)
        return status;
    std::string extended_name;
    const bool extended_none = package.names.is_none(field.extended_type_name);
    if (!extended_none) {
        status = resolve_payload_name(package, field.extended_type_name, extended_name);
        if (!status)
            return status;
    }
    const bool container = type_name == "ArrayProperty" || type_name == "SetProperty" ||
                           type_name == "MapProperty" || type_name == "OptionalProperty";
    if (container) {
        const std::size_t expected = type_name == "MapProperty" ? 2U : 1U;
        if (field.inner_fields.size() != expected) {
            return std::unexpected(payload_error(
                ErrorCategory::malformed_property,
                "Delegate payload container descriptor has the wrong inner field count",
                field.field_name.index));
        }
        out.name = type_name;
        out.children.resize(expected);
        for (std::size_t index = 0U; index < expected; ++index) {
            if (!package.names.is_none(field.inner_fields[index].field_name)) {
                return std::unexpected(
                    payload_error(ErrorCategory::malformed_property,
                                  "Delegate payload container inner field name must be None",
                                  field.inner_fields[index].field_name.index));
            }
            status = build_payload_type_spec(package, field.inner_fields[index], depth + 1U,
                                             out.children[index], false);
            if (!status)
                return status;
        }
        return {};
    }
    if (!field.inner_fields.empty()) {
        return std::unexpected(
            payload_error(ErrorCategory::malformed_property,
                          "Delegate payload scalar field descriptor must not carry inner fields",
                          field.field_name.index));
    }
    if (type_name == "StructProperty") {
        out = PropertyTypeSpec{};
        return build_payload_struct_type(package, extended_name, field.extended_type_name,
                                         allow_non_core_struct, out);
    }
    if (type_name == "EnumProperty") {
        if (extended_none) {
            return std::unexpected(payload_error(
                ErrorCategory::schema_unresolved,
                "Delegate payload EnumProperty requires an ExtendedTypeName enum path",
                field.extended_type_name.index));
        }
        out.name = "EnumProperty";
        PropertyTypeSpec enum_path;
        enum_path.name = extended_name;
        PropertyTypeSpec underlying;
        // Descriptor carries only the enum path; persistent EnumProperty values are
        // always 8-byte FNames regardless of underlying numeric width.
        underlying.name = "ByteProperty";
        out.children.push_back(std::move(enum_path));
        out.children.push_back(std::move(underlying));
        return {};
    }
    if (type_name == "ByteProperty") {
        out.name = "ByteProperty";
        if (!extended_none) {
            PropertyTypeSpec enum_path;
            enum_path.name = extended_name;
            out.children.push_back(std::move(enum_path));
        }
        return {};
    }
    if (!is_payload_leaf_type(type_name)) {
        return std::unexpected(
            payload_error(ErrorCategory::schema_unresolved,
                          "Delegate payload descriptor has an unknown property type name",
                          field.property_type_name.index));
    }
    out.name = type_name;
    return {};
}

struct PayloadFieldType {
    PropertyTypeSpec type;
    bool schema_struct = false;
    std::vector<immutable_struct::FieldSchema> struct_fields;
};

Status build_payload_field_type(const Package& package, const DelegatePayloadFieldDescriptor& field,
                                PayloadFieldType& out) {
    Status status = build_payload_type_spec(package, field, 0U, out.type, true);
    if (!status)
        return status;
    if (out.type.name != "StructProperty")
        return {};
    std::string path;
    if (!payload_struct_path(out.type, path)) {
        return std::unexpected(payload_error(ErrorCategory::schema_unresolved,
                                             "Delegate payload StructProperty lacks a struct path",
                                             field.extended_type_name.index));
    }
    std::string_view leaf;
    std::string_view owner;
    if (is_core_struct_path(path, leaf, owner))
        return {};
    status = resolve_payload_struct_fields(package, path, field.extended_type_name, 0U,
                                           out.struct_fields);
    if (!status)
        return status;
    out.schema_struct = true;
    return {};
}

ValueResult<std::uint32_t> decode_schema_struct_field(value_detail::DecodeState& state,
                                                      BinaryReader& reader,
                                                      const PayloadFieldType& field,
                                                      std::uint32_t parent, std::uint32_t role,
                                                      std::size_t depth) {
    std::string struct_name;
    if (!value_detail::struct_type_name(field.type, struct_name)) {
        return std::unexpected(
            payload_error(ErrorCategory::schema_unresolved,
                          "Delegate payload StructProperty lacks a struct type identity", 0U));
    }
    const std::uint64_t start = reader.position();
    const ValueResult<std::uint32_t> node =
        state.create_node(parent, GValueKindStruct, role, GValueFlagBinaryOrNative);
    if (!node)
        return std::unexpected(node.error());
    Status status = state.set_text(state.doc.nodes[*node].name_text, struct_name);
    if (status)
        status = state.set_type_text(*node, value_detail::render_property_type(field.type));
    if (status)
        status = value_detail::apply_struct_type_identity(state, *node, field.type);
    if (!status)
        return std::unexpected(status.error());
    status = immutable_struct::decode_immutable_fields(state, reader, 0U, field.struct_fields,
                                                       *node, GValueRoleField, depth + 1U);
    if (!status)
        return std::unexpected(status.error());
    state.finish_value(*node, start, reader.position() - start);
    return *node;
}

Status decode_payload_into_document(const Package& package, std::span<const std::uint8_t> bytes,
                                    DecodedPropertyValue& out, std::uint64_t& consumed) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    if (!versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName)) {
        return std::unexpected(payload_error(
            ErrorCategory::unsupported_version,
            "Delegate payload direct binary fields require complete property type names", 0U));
    }
    BinaryReader local(bytes, package.byte_swapped);
    std::vector<DelegatePayloadFieldDescriptor> fields;
    Status status = read_payload_descriptor_list(local, package, 0U, fields);
    if (!status)
        return status;
    const std::uint64_t data_offset = local.position();
    const std::span<const std::uint8_t> data_wire =
        bytes.subspan(static_cast<std::size_t>(data_offset));
    BinaryReader field_reader(data_wire, package.byte_swapped);
    value_detail::DecodeState state(package, package.limits);
    state.byte_swapped = package.byte_swapped;
    state.doc.byte_swapped = package.byte_swapped;
    const ValueResult<std::uint32_t> root =
        state.create_node(GValueNoIndex, GValueKindStruct, GValueRoleRoot, 0);
    if (!root) {
        return std::unexpected(root.error());
    }
    status = state.set_type_text(*root, "DynamicDelegatePayload");
    if (!status) {
        return status;
    }
    for (const DelegatePayloadFieldDescriptor& field : fields) {
        PayloadFieldType field_type;
        status = build_payload_field_type(package, field, field_type);
        if (!status)
            return status;
        const ValueResult<std::uint32_t> node =
            field_type.schema_struct
                ? decode_schema_struct_field(state, field_reader, field_type, *root,
                                             GValueRoleField, 0U)
                : value_detail::decode_typed_value(state, field_reader, 0U, field_type.type, *root,
                                                   GValueRoleField, 0U, true, nullptr);
        if (!node) {
            return std::unexpected(node.error());
        }
        if (!package.names.is_none(field.field_name)) {
            std::string name_text;
            status = resolve_payload_name(package, field.field_name, name_text);
            if (!status)
                return status;
            status = state.set_text(state.doc.nodes[*node].property_name_text, name_text);
            if (!status)
                return status;
        }
        state.attach_child(*root, *node);
    }
    state.finish_value(*root, 0U, field_reader.position());
    state.doc.value_bytes.assign(data_wire.begin(),
                                 data_wire.begin() +
                                     static_cast<std::ptrdiff_t>(field_reader.position()));
    state.doc.diagnostics = state.diagnostics.items();
    consumed = data_offset + field_reader.position();
    out = std::move(state.doc);
    return {};
}

class BuiltinPayloadDecoder final : public DelegatePayloadDecoder {
  public:
    explicit BuiltinPayloadDecoder(const Package& package) : package_(package) {}

    Status decode(BinaryReader& reader, std::uint64_t /*record_start*/, std::uint32_t& schema_kind,
                  std::uint64_t& /*scalar*/, std::optional<std::string>& /*text*/,
                  std::uint64_t& consumed) override {
        const std::size_t available = static_cast<std::size_t>(reader.remaining());
        const std::span<const std::uint8_t> bytes(
            available == 0U ? nullptr : reader.data() + reader.position(), available);
        DecodedPropertyValue document;
        std::uint64_t used = 0U;
        const Status decoded = decode_payload_into_document(package_, bytes, document, used);
        if (!decoded)
            return decoded;
        schema_kind = document.nodes.empty()
                          ? 0U
                          : static_cast<std::uint32_t>(document.nodes.front().child_count);
        consumed = used;
        return {};
    }

  private:
    const Package& package_;
};

void append_payload_descriptors(BinaryWriter& writer,
                                std::span<const DelegatePayloadFieldDescriptor> fields) {
    writer.write_i32(static_cast<std::int32_t>(fields.size()));
    for (const DelegatePayloadFieldDescriptor& field : fields) {
        writer.write_name_ref(field.field_name);
        writer.write_name_ref(field.property_type_name);
        writer.write_name_ref(field.extended_type_name);
        append_payload_descriptors(writer, field.inner_fields);
    }
}

Status copy_encode_descriptor(const Package& package, const DelegatePayloadEncodeField& field,
                              std::size_t depth, DelegatePayloadFieldDescriptor& out) {
    if (depth > GPayloadDescriptorDepthLimit) {
        return std::unexpected(payload_error(ErrorCategory::malformed_property,
                                             "Delegate payload descriptor nesting exceeds limit",
                                             field.field_name.index));
    }
    for (const NameRef& reference :
         {field.field_name, field.property_type_name, field.extended_type_name}) {
        if (!package.names.validate_reference(reference, package.limits)) {
            return std::unexpected(payload_error(
                ErrorCategory::invalid_argument,
                "Delegate payload descriptor FName is outside the name table", reference.index));
        }
    }
    out.field_name = field.field_name;
    out.property_type_name = field.property_type_name;
    out.extended_type_name = field.extended_type_name;
    out.inner_fields.resize(field.inner_fields.size());
    for (std::size_t index = 0U; index < field.inner_fields.size(); ++index) {
        if (!field.inner_fields[index].value_wire.empty()) {
            return std::unexpected(
                payload_error(ErrorCategory::invalid_argument,
                              "Delegate payload inner descriptor must not carry value wire", 0U));
        }
        const Status copied = copy_encode_descriptor(package, field.inner_fields[index], depth + 1U,
                                                     out.inner_fields[index]);
        if (!copied)
            return copied;
    }
    PropertyTypeSpec type;
    return build_payload_type_spec(package, out, depth, type, depth == 0U);
}

} // namespace

ValueResult<DecodedPropertyValue>
decode_builtin_payload_document(const Package& package, std::span<const std::uint8_t> bytes,
                                std::uint64_t& consumed) {
    DecodedPropertyValue document;
    const Status decoded = decode_payload_into_document(package, bytes, document, consumed);
    if (!decoded)
        return std::unexpected(decoded.error());
    return document;
}

std::unique_ptr<DelegatePayloadDecoder> make_builtin_payload_decoder(const Package& package) {
    return std::make_unique<BuiltinPayloadDecoder>(package);
}

ValueResult<std::vector<std::uint8_t>>
encode_builtin_payload(const Package& package, std::span<const DelegatePayloadEncodeField> fields) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    if (!versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName)) {
        return std::unexpected(payload_error(
            ErrorCategory::unsupported_version,
            "Delegate payload direct binary fields require complete property type names", 0U));
    }
    std::vector<DelegatePayloadFieldDescriptor> descriptors(fields.size());
    for (std::size_t index = 0U; index < fields.size(); ++index) {
        const Status copied =
            copy_encode_descriptor(package, fields[index], 0U, descriptors[index]);
        if (!copied)
            return std::unexpected(copied.error());
    }
    std::size_t value_total = 0U;
    for (std::size_t index = 0U; index < fields.size(); ++index) {
        const DelegatePayloadEncodeField& field = fields[index];
        PayloadFieldType field_type;
        const Status built = build_payload_field_type(package, descriptors[index], field_type);
        if (!built)
            return std::unexpected(built.error());
        if (field.value_wire.empty()) {
            return std::unexpected(payload_error(ErrorCategory::invalid_argument,
                                                 "Delegate payload field value wire is empty", 0U));
        }
        value_detail::DecodeState state(package, package.limits);
        state.byte_swapped = package.byte_swapped;
        state.doc.byte_swapped = package.byte_swapped;
        BinaryReader reader(field.value_wire, package.byte_swapped);
        const ValueResult<std::uint32_t> node =
            field_type.schema_struct
                ? decode_schema_struct_field(state, reader, field_type, GValueNoIndex,
                                             GValueRoleRoot, 0U)
                : value_detail::decode_typed_value(state, reader, 0U, field_type.type,
                                                   GValueNoIndex, GValueRoleRoot, 0U, true,
                                                   nullptr);
        if (!node)
            return std::unexpected(node.error());
        if (!reader.at_end()) {
            return std::unexpected(payload_error(
                ErrorCategory::invalid_argument,
                "Delegate payload field value wire has trailing bytes", reader.position()));
        }
        value_total += field.value_wire.size();
    }
    if (value_total > GDelegateMaxPayloadBytes) {
        return std::unexpected(payload_error(ErrorCategory::invalid_argument,
                                             "Delegate payload exceeds the size limit", 0U));
    }
    BinaryWriter writer(package.byte_swapped);
    append_payload_descriptors(writer, descriptors);
    for (const DelegatePayloadEncodeField& field : fields) {
        writer.write_bytes(field.value_wire);
    }
    std::vector<std::uint8_t> bytes = writer.take_bytes();
    if (bytes.size() > GDelegateMaxPayloadBytes) {
        return std::unexpected(payload_error(ErrorCategory::invalid_argument,
                                             "Delegate payload exceeds the size limit", 0U));
    }
    return bytes;
}

} // namespace libuasset::delegate_detail
