#include "property_values_detail.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <string_view>

#include "binary_io.h"
#include "name_property_codec.h"
#include "numeric_types.h"

namespace libuasset::value_detail {
namespace {

constexpr const char* GValueSection = "property-value";
constexpr std::uint32_t GTextPoolLimit = 4U << 20;
constexpr std::size_t GNameWireBytes = 8U;
constexpr std::size_t GCountWireBytes = 4U;
constexpr int32_t GDelegatePayloadVersion = 262;
constexpr int32_t GDelegateCompactVersion = 263;
constexpr std::string_view GDelegatePayloadSuffix = "[bHasPayload]";
constexpr std::uint32_t GOverridableFlag = 0x04U;
constexpr std::string_view GObjectProperty = "ObjectProperty";
constexpr std::string_view GClassProperty = "ClassProperty";
constexpr std::string_view GInterfaceProperty = "InterfaceProperty";
constexpr std::string_view GWeakObjectProperty = "WeakObjectProperty";
constexpr std::string_view GLazyObjectProperty = "LazyObjectProperty";
constexpr std::string_view GSoftObjectProperty = "SoftObjectProperty";
constexpr std::string_view GSoftClassProperty = "SoftClassProperty";
constexpr std::string_view GAssetObjectProperty = "AssetObjectProperty";

/** Maps a known scalar type name to its wire codec information. */
struct ScalarInfo {
    lu_numeric_kind numeric_kind;
    std::uint32_t node_kind;
    std::size_t width;
};

/** Looks up a scalar type name; returns nullptr for non-scalar types. */
const ScalarInfo* scalar_info(std::string_view name) noexcept {
    struct NameKind {
        std::string_view name;
        std::uint32_t node_kind;
    };
    static constexpr NameKind GKinds[] = {
        {"Int8Property", LU_VALUE_INT8},     {"Int16Property", LU_VALUE_INT16},
        {"IntProperty", LU_VALUE_INT32},     {"Int64Property", LU_VALUE_INT64},
        {"UInt16Property", LU_VALUE_UINT16}, {"UInt32Property", LU_VALUE_UINT32},
        {"UInt64Property", LU_VALUE_UINT64}, {"FloatProperty", LU_VALUE_FLOAT},
        {"DoubleProperty", LU_VALUE_DOUBLE}};
    static constexpr ScalarInfo GTable[] = {
        {LU_NUMERIC_INT8, LU_VALUE_INT8, sizeof(std::int8_t)},
        {LU_NUMERIC_INT16, LU_VALUE_INT16, sizeof(std::int16_t)},
        {LU_NUMERIC_INT32, LU_VALUE_INT32, sizeof(std::int32_t)},
        {LU_NUMERIC_INT64, LU_VALUE_INT64, sizeof(std::int64_t)},
        {LU_NUMERIC_UINT16, LU_VALUE_UINT16, sizeof(std::uint16_t)},
        {LU_NUMERIC_UINT32, LU_VALUE_UINT32, sizeof(std::uint32_t)},
        {LU_NUMERIC_UINT64, LU_VALUE_UINT64, sizeof(std::uint64_t)},
        {LU_NUMERIC_FLOAT, LU_VALUE_FLOAT, sizeof(float)},
        {LU_NUMERIC_DOUBLE, LU_VALUE_DOUBLE, sizeof(double)}};
    for (std::size_t index = 0; index < std::size(GKinds); ++index) {
        if (GKinds[index].name == name) {
            return &GTable[index];
        }
    }
    return nullptr;
}

/** Normalizes a structural read into a property-value diagnostic. */
Error value_error(Error error) {
    if (error.category == ErrorCategory::malformed_structure) {
        error.category = ErrorCategory::malformed_property;
    }
    return error;
}

/** Builds a precise schema-unresolved diagnostic. */
Error unresolved_error(const char* message, std::uint64_t offset) {
    return make_error(ErrorCategory::schema_unresolved, message, GValueSection, offset);
}

/** Reads and validates one bare FName reference from the reader. */
ValueResult<NameRef> read_name_ref_checked(DecodeState& state, BinaryReader& reader) {
    NameRef reference{};
    const Status read = reader.read_name_ref(reference);
    if (!read) {
        return std::unexpected(value_error(read.error()));
    }
    const Status valid = state.package.names.validate_reference(reference, state.limits);
    if (!valid) {
        return std::unexpected(value_error(valid.error()));
    }
    return reference;
}

/** Resolves and stores the spelling of a validated FName reference. */
Status assign_name_text(DecodeState& state, ValueTextSpan& slot, const NameRef& reference) {
    const ValueResult<std::string> text = state.package.names.resolve_utf8(reference);
    if (!text) {
        return std::unexpected(value_error(text.error()));
    }
    return state.set_text(slot, *text);
}

/** Reads a validated package index and stores its canonical path text. */
Status decode_package_reference(DecodeState& state, std::int32_t index, std::uint64_t offset,
                                DecodedValueNode& node, std::string& path_out) {
    const std::int32_t export_count =
        static_cast<std::int32_t>(state.package.exports.entries().size());
    const std::int32_t import_count =
        static_cast<std::int32_t>(state.package.imports.entries().size());
    const PackageIndexClassification classified =
        classify_package_index(index, export_count, import_count);
    if (!classified.valid) {
        return std::unexpected(
            state.malformed("Property package index is outside the package tables", offset));
    }
    const ValueResult<std::string> path = resolve_object_path(state.package, index, {});
    if (!path) {
        return std::unexpected(value_error(path.error()));
    }
    node.has_package_index = true;
    node.package_index = index;
    path_out = *path;
    return {};
}

/** Creates a scalar node and decodes its exact fixed-width value. */
ValueResult<std::uint32_t> decode_scalar_value(DecodeState& state, BinaryReader& reader,
                                               std::uint64_t base_offset, const ScalarInfo& info,
                                               std::uint32_t parent, std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::span<const std::uint8_t>> bytes = reader.read_span(info.width);
    if (!bytes) {
        return std::unexpected(value_error(bytes.error()));
    }
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, info.node_kind, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    const lu_status decoded = lu_numeric_decode(info.numeric_kind, state.byte_swapped,
                                                bytes->data(), bytes->size(),
                                                &state.doc.nodes[*created].numeric, nullptr);
    if (decoded != LU_OK) {
        return std::unexpected(state.malformed("Invalid scalar property bits", start));
    }
    return *created;
}

/** Decodes one plain or enum-backed ByteProperty value. */
ValueResult<std::uint32_t> decode_byte_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset,
                                             const PropertyTypeSpec& type,
                                             std::uint32_t parent, std::uint32_t role) {
    if (type.children.size() > 1U) {
        return std::unexpected(state.malformed("ByteProperty type tree has too many children",
                                                base_offset + reader.position()));
    }
    if (type.children.empty()) {
        const std::uint64_t start = base_offset + reader.position();
        std::uint8_t byte = 0U;
        const Status read = reader.read_u8(byte);
        if (!read) {
            return std::unexpected(value_error(read.error()));
        }
        const ValueResult<std::uint32_t> created =
            state.create_node(parent, LU_VALUE_UINT8, role, 0);
        if (!created) {
            return std::unexpected(created.error());
        }
        state.doc.nodes[*created].byte_value = byte;
        (void)start;
        return *created;
    }
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<NameRef> reference = read_name_ref_checked(state, reader);
    if (!reference) {
        return std::unexpected(reference.error());
    }
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, LU_VALUE_ENUM, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    DecodedValueNode& node = state.doc.nodes[*created];
    node.has_name_ref = true;
    node.name_ref = *reference;
    const Status text = assign_name_text(state, node.name_text, *reference);
    if (!text) {
        return std::unexpected(text.error());
    }
    (void)start;
    return *created;
}

/** Decodes a NameProperty value (eight-byte FName reference). */
ValueResult<std::uint32_t> decode_name_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset, std::uint32_t parent,
                                             std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<NameRef> reference = read_name_ref_checked(state, reader);
    if (!reference) {
        return std::unexpected(reference.error());
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, LU_VALUE_NAME, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    DecodedValueNode& node = state.doc.nodes[*created];
    node.has_name_ref = true;
    node.name_ref = *reference;
    const Status text = assign_name_text(state, node.name_text, *reference);
    if (!text) {
        return std::unexpected(text.error());
    }
    (void)start;
    return *created;
}

/** Decodes an EnumProperty value (always an eight-byte FName reference). */
ValueResult<std::uint32_t> decode_enum_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset,
                                             const PropertyTypeSpec& type,
                                             std::uint32_t parent, std::uint32_t role) {
    if (!type.legacy && type.children.size() != 2U) {
        return std::unexpected(state.malformed("EnumProperty type tree does not have two children",
                                                base_offset + reader.position()));
    }
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<NameRef> reference = read_name_ref_checked(state, reader);
    if (!reference) {
        return std::unexpected(reference.error());
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, LU_VALUE_ENUM, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    DecodedValueNode& node = state.doc.nodes[*created];
    node.has_name_ref = true;
    node.name_ref = *reference;
    const Status text = assign_name_text(state, node.name_text, *reference);
    if (!text) {
        return std::unexpected(text.error());
    }
    (void)start;
    return *created;
}

/** Decodes one standard FString value and records exact payload metadata. */
ValueResult<std::uint32_t> decode_fstring_value(DecodeState& state, BinaryReader& reader,
                                                std::uint64_t base_offset, std::uint32_t parent,
                                                std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<FString> parsed = reader.read_fstring(state.limits);
    if (!parsed) {
        return std::unexpected(value_error(parsed.error()));
    }
    if (state.string_bytes > GValueMaxStringBytes) {
        return std::unexpected(state.malformed("Decoded string byte budget exceeded", start));
    }
    const std::uint64_t consumed = reader.position() - (start - base_offset);
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, LU_VALUE_FSTRING, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    DecodedValueNode& node = state.doc.nodes[*created];
    node.string_form = parsed->encoded_as_zero_length  ? LU_VALUE_STRING_FORM_EMPTY
                       : parsed->is_wide()             ? LU_VALUE_STRING_FORM_UTF16
                                                       : LU_VALUE_STRING_FORM_ANSI;
    const std::uint64_t units =
        parsed->is_wide() ? parsed->utf16.size() : parsed->ansi.size();
    node.string_units = units;
    node.string_swapped = parsed->is_wide() && state.byte_swapped ? 1U : 0U;
    node.payload_offset = start + GCountWireBytes;
    node.payload_size = consumed > GCountWireBytes ? consumed - GCountWireBytes : 0U;
    if (parsed->is_wide()) {
        state.string_bytes += parsed->utf16.size() * sizeof(char16_t);
    } else {
        state.string_bytes += parsed->ansi.size();
    }
    if (state.string_bytes > GValueMaxStringBytes) {
        return std::unexpected(state.malformed("Decoded string byte budget exceeded", start));
    }
    return *created;
}

/** Decodes a compact UTF-8 or ANSI string (counted bytes without NUL). */
ValueResult<std::uint32_t> decode_compact_string_value(DecodeState& state, BinaryReader& reader,
                                                       std::uint64_t base_offset,
                                                       std::uint32_t node_kind,
                                                       std::uint32_t parent, std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    std::int32_t count = 0;
    const Status count_status = reader.read_i32(count);
    if (!count_status) {
        return std::unexpected(value_error(count_status.error()));
    }
    if (count < 0) {
        return std::unexpected(state.malformed("Compact string length is negative", start));
    }
    const std::uint64_t length = static_cast<std::uint64_t>(count);
    if (length > state.limits.max_string_characters ||
        state.string_bytes + length > GValueMaxStringBytes) {
        return std::unexpected(state.malformed("Compact string exceeds configured limits", start));
    }
    const ValueResult<std::span<const std::uint8_t>> bytes = reader.read_span(length);
    if (!bytes) {
        return std::unexpected(value_error(bytes.error()));
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, node_kind, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    DecodedValueNode& node = state.doc.nodes[*created];
    node.string_form = node_kind == LU_VALUE_UTF8_STRING ? LU_VALUE_STRING_FORM_UTF8
                                                         : LU_VALUE_STRING_FORM_ANSI_COMPACT;
    node.string_units = length;
    node.string_swapped = 0U;
    node.payload_offset = start + GCountWireBytes;
    node.payload_size = length;
    state.string_bytes += static_cast<std::size_t>(length);
    return *created;
}

/** Decodes a four-byte package index reference kind. */
ValueResult<std::uint32_t> decode_object_reference_value(DecodeState& state, BinaryReader& reader,
                                                         std::uint64_t base_offset,
                                                         std::uint32_t node_kind,
                                                         std::uint32_t parent,
                                                         std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    std::int32_t index = 0;
    const Status read = reader.read_i32(index);
    if (!read) {
        return std::unexpected(value_error(read.error()));
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, node_kind, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    std::string path;
    const Status resolved = decode_package_reference(state, index, start,
                                                      state.doc.nodes[*created], path);
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    const Status text = state.set_text(state.doc.nodes[*created].reference_path, path);
    if (!text) {
        return std::unexpected(text.error());
    }
    return *created;
}

/** Fills a soft path node from one parsed SoftObjectPath entry. */
Status fill_soft_path_node(DecodeState& state, DecodedValueNode& node, const SoftObjectPath& path,
                           int32_t table_index) {
    node.table_index = table_index;
    if (path.variant == SoftObjectPath::Variant::modern_direct) {
        node.has_soft_path_names = true;
        node.soft_package_name = path.package_name;
        node.soft_asset_name = path.asset_name;
        const bool package_none = state.package.names.is_none(path.package_name);
        const bool asset_none = state.package.names.is_none(path.asset_name);
        std::string rendered;
        if (!package_none) {
            const ValueResult<std::string> part =
                state.package.names.resolve_utf8(path.package_name);
            if (!part) {
                return std::unexpected(value_error(part.error()));
            }
            rendered = *part;
        }
        if (!asset_none) {
            const ValueResult<std::string> part =
                state.package.names.resolve_utf8(path.asset_name);
            if (!part) {
                return std::unexpected(value_error(part.error()));
            }
            if (!rendered.empty()) {
                rendered.push_back('.');
            }
            rendered += *part;
        }
        if (!path.sub_path.bytes.empty()) {
            rendered.push_back(':');
            rendered += path.sub_path.bytes;
        }
        const Status ref = state.set_text(node.reference_path, rendered);
        if (!ref) {
            return ref;
        }
        return state.set_text(node.sub_path, path.sub_path.bytes);
    }
    if (path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
        const ValueResult<std::string> base =
            state.package.names.resolve_utf8(path.legacy_asset_path);
        if (!base) {
            return std::unexpected(value_error(base.error()));
        }
        const std::string sub = path.legacy_sub_path.to_utf8();
        std::string rendered = *base;
        if (!sub.empty()) {
            rendered.push_back(':');
            rendered += sub;
        }
        const Status ref = state.set_text(node.reference_path, rendered);
        if (!ref) {
            return ref;
        }
        return state.set_text(node.sub_path, sub);
    }
    const std::string rendered = path.legacy_full_path.to_utf8();
    const Status ref = state.set_text(node.reference_path, rendered);
    if (!ref) {
        return ref;
    }
    return state.set_text(node.sub_path, rendered);
}

/** Decodes SoftObjectProperty / SoftClassProperty archive path storage. */
ValueResult<std::uint32_t> decode_soft_path_value(DecodeState& state, BinaryReader& reader,
                                                  std::uint64_t base_offset,
                                                  std::uint32_t node_kind,
                                                  std::uint32_t parent, std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    const int32_t declared = state.package.summary.soft_object_paths_count;
    const std::vector<SoftObjectPath>& entries = state.package.soft_object_paths.entries;
    const bool table_available =
        state.versions.ue5_at_least(ue5_version::kAddSoftObjectPathList);
    if (declared < 0 || static_cast<std::size_t>(declared) != entries.size() ||
        (!table_available && declared != 0)) {
        return std::unexpected(state.malformed("Soft object path table count is inconsistent",
                                                start));
    }
    SoftObjectPath path;
    int32_t table_index = -1;
    if (declared > 0) {
        std::int32_t index = 0;
        const Status read = reader.read_i32(index);
        if (!read) {
            return std::unexpected(value_error(read.error()));
        }
        if (index < 0 || index >= declared) {
            return std::unexpected(state.malformed("Soft path index is outside the table", start));
        }
        path = entries[static_cast<std::size_t>(index)];
        table_index = index;
    } else {
        const ValueResult<SoftObjectPath> inline_path =
            read_soft_object_path(reader, state.versions, state.package.names, state.limits,
                                  state.diagnostics);
        if (!inline_path) {
            return std::unexpected(value_error(inline_path.error()));
        }
        path = *inline_path;
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, node_kind, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    const Status filled = fill_soft_path_node(state, state.doc.nodes[*created], path, table_index);
    if (!filled) {
        return std::unexpected(filled.error());
    }
    return *created;
}

/** Decodes one FScriptDelegate record; payloads remain schema-dependent. */
ValueResult<std::uint32_t> decode_delegate_record(DecodeState& state, BinaryReader& reader,
                                                  std::uint64_t base_offset, std::uint32_t parent,
                                                  std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    const ValueResult<std::uint32_t> created = state.create_node(parent, LU_VALUE_DELEGATE, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    DecodedValueNode& node = state.doc.nodes[*created];
    const Status type_text = state.set_type_text(*created, "ScriptDelegate");
    if (!type_text) {
        return std::unexpected(type_text.error());
    }
    std::int32_t object_index = 0;
    const Status object_read = reader.read_i32(object_index);
    if (!object_read) {
        return std::unexpected(value_error(object_read.error()));
    }
    std::string path;
    const Status object_status =
        decode_package_reference(state, object_index, start, node, path);
    if (!object_status) {
        return std::unexpected(object_status.error());
    }
    const Status path_text = state.set_text(node.reference_path, path);
    if (!path_text) {
        return std::unexpected(path_text.error());
    }
    const ValueResult<NameRef> function = read_name_ref_checked(state, reader);
    if (!function) {
        return std::unexpected(function.error());
    }
    node.has_name_ref = true;
    node.name_ref = *function;
    const Status name_text = assign_name_text(state, node.name_text, *function);
    if (!name_text) {
        return std::unexpected(name_text.error());
    }
    const std::int32_t version = state.versions.delegate_payload_version();
    if (version == GDelegatePayloadVersion) {
        bool has_payload = false;
        const Status marker = reader.read_bool32(has_payload);
        if (!marker) {
            return std::unexpected(value_error(marker.error()));
        }
        if (has_payload) {
            return std::unexpected(unresolved_error(
                "Delegate payload bytes require the delegate signature schema",
                base_offset + reader.position()));
        }
    } else if (version >= GDelegateCompactVersion) {
        const std::span<const char> resolved_text = state.doc.text_pool.empty()
            ? std::span<const char>()
            : std::span<const char>(state.doc.text_pool.data() + node.name_text.offset,
                                    node.name_text.length);
        if (resolved_text.size() >= GDelegatePayloadSuffix.size() &&
            std::equal(GDelegatePayloadSuffix.rbegin(), GDelegatePayloadSuffix.rend(),
                       resolved_text.rbegin())) {
            return std::unexpected(unresolved_error(
                "Delegate payload bytes require the delegate signature schema",
                base_offset + reader.position()));
        }
    }
    const std::uint64_t end = base_offset + reader.position();
    node.value_offset = start;
    node.value_size = end - start;
    return *created;
}

/** Decodes DelegateProperty, MulticastInline or MulticastSparse delegate. */
ValueResult<std::uint32_t> decode_delegate_value(DecodeState& state, BinaryReader& reader,
                                                 std::uint64_t base_offset,
                                                 const PropertyTypeSpec& type,
                                                 std::uint32_t parent, std::uint32_t role,
                                                 std::size_t depth) {
    if (type.name == "DelegateProperty") {
        return decode_delegate_record(state, reader, base_offset, parent, role);
    }
    const std::uint32_t node_kind = type.name == "MulticastSparseDelegateProperty"
                                        ? LU_VALUE_MULTICAST_SPARSE_DELEGATE
                                        : LU_VALUE_MULTICAST_INLINE_DELEGATE;
    const std::uint64_t start = base_offset + reader.position();
    std::int32_t count = 0;
    const Status count_status = reader.read_i32(count);
    if (!count_status) {
        return std::unexpected(value_error(count_status.error()));
    }
    if (count < 0) {
        return std::unexpected(state.malformed("Multicast delegate count is negative", start));
    }
    if (static_cast<std::uint64_t>(count) > state.limits.max_container_elements ||
        static_cast<std::uint64_t>(count) > reader.remaining() / 12U) {
        return std::unexpected(state.malformed("Multicast delegate count exceeds remaining bytes",
                                                start));
    }
    const ValueResult<std::uint32_t> created = state.create_node(parent, node_kind, role, 0);
    if (!created) {
        return std::unexpected(created.error());
    }
    state.doc.nodes[*created].element_count = static_cast<std::uint64_t>(count);
    for (std::int32_t index = 0; index < count; ++index) {
        const ValueResult<std::uint32_t> child =
            decode_delegate_record(state, reader, base_offset, *created, LU_VALUE_ROLE_ELEMENT);
        if (!child) {
            return std::unexpected(child.error());
        }
        state.attach_child(*created, *child);
    }
    if (depth > GValueMaxDepth) {
        return std::unexpected(state.malformed("Delegate nesting exceeds the depth limit", start));
    }
    return *created;
}

/** Decodes FFieldPath segments and the version-gated owner package index. */
ValueResult<std::uint32_t> decode_field_path_value(DecodeState& state, BinaryReader& reader,
                                                   std::uint64_t base_offset,
                                                   std::uint32_t parent, std::uint32_t role) {
    const std::uint64_t start = base_offset + reader.position();
    std::int32_t count = 0;
    const Status count_status = reader.read_i32(count);
    if (!count_status) {
        return std::unexpected(value_error(count_status.error()));
    }
    if (count < 0) {
        return std::unexpected(state.malformed("FieldPath path count is negative", start));
    }
    if (static_cast<std::uint64_t>(count) > state.limits.max_container_elements ||
        static_cast<std::uint64_t>(count) > reader.remaining() / GNameWireBytes) {
        return std::unexpected(state.malformed("FieldPath count exceeds remaining bytes", start));
    }
    struct Segment {
        NameRef reference{};
        std::uint64_t offset = 0;
    };
    std::vector<Segment> segments;
    segments.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        const std::uint64_t offset = base_offset + reader.position();
        const ValueResult<NameRef> reference = read_name_ref_checked(state, reader);
        if (!reference) {
            return std::unexpected(reference.error());
        }
        segments.push_back({*reference, offset});
    }
    const bool owner_gate = state.versions.field_path_owner_serialized();
    std::int32_t owner = 0;
    if (owner_gate) {
        const Status owner_read = reader.read_i32(owner);
        if (!owner_read) {
            return std::unexpected(value_error(owner_read.error()));
        }
    }
    std::uint32_t flags =
        owner_gate ? static_cast<std::uint32_t>(LU_VALUE_FLAG_OWNER_SERIALIZED) : 0U;
    if (segments.size() == 1U && state.package.names.is_none(segments[0].reference)) {
        segments.clear();
        flags |= LU_VALUE_FLAG_NORMALIZED_EMPTY;
    }
    if (owner_gate && owner == 0) {
        segments.clear();
        flags |= LU_VALUE_FLAG_NORMALIZED_EMPTY;
    }
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, LU_VALUE_FIELD_PATH, role, flags);
    if (!created) {
        return std::unexpected(created.error());
    }
    DecodedValueNode& root = state.doc.nodes[*created];
    root.element_count = segments.size();
    if (owner_gate) {
        const std::int32_t export_count =
            static_cast<std::int32_t>(state.package.exports.entries().size());
        const std::int32_t import_count =
            static_cast<std::int32_t>(state.package.imports.entries().size());
        const PackageIndexClassification classified =
            classify_package_index(owner, export_count, import_count);
        if (!classified.valid) {
            return std::unexpected(state.malformed("FieldPath owner index is out of range",
                                                    start));
        }
        root.has_package_index = true;
        root.package_index = owner;
        if (owner != 0) {
            const ValueResult<std::string> path = resolve_object_path(state.package, owner, {});
            if (!path) {
                return std::unexpected(value_error(path.error()));
            }
            const Status text = state.set_text(root.reference_path, *path);
            if (!text) {
                return std::unexpected(text.error());
            }
        }
    } else if (!segments.empty()) {
        std::string joined;
        for (std::size_t index = 0; index < segments.size(); ++index) {
            if (index != 0U) {
                joined.push_back('.');
            }
            const ValueResult<std::string> part =
                state.package.names.resolve_utf8(segments[index].reference);
            if (!part) {
                return std::unexpected(value_error(part.error()));
            }
            joined += *part;
        }
        const Status text = state.set_text(root.reference_path, joined);
        if (!text) {
            return std::unexpected(text.error());
        }
    }
    for (const Segment& segment : segments) {
        const ValueResult<std::uint32_t> child =
            state.create_node(*created, LU_VALUE_NAME, LU_VALUE_ROLE_PATH_SEGMENT, 0);
        if (!child) {
            return std::unexpected(child.error());
        }
        DecodedValueNode& node = state.doc.nodes[*child];
        node.has_name_ref = true;
        node.name_ref = segment.reference;
        node.value_offset = segment.offset;
        node.value_size = GNameWireBytes;
        const Status type_text = state.set_type_text(*child, "FName");
        if (!type_text) {
            return std::unexpected(type_text.error());
        }
        const Status name_text = assign_name_text(state, node.name_text, segment.reference);
        if (!name_text) {
            return std::unexpected(name_text.error());
        }
        state.attach_child(*created, *child);
    }
    return *created;
}

/** Validates a leaf type has no parameter children. */
Status require_no_children(const PropertyTypeSpec& type, std::uint64_t offset) {
    if (!type.children.empty()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Property type tree has unexpected child types",
                                          GValueSection, offset));
    }
    return {};
}

} // namespace

bool is_unsupported_error(const Error& error) noexcept {
    return error.category == ErrorCategory::schema_unresolved;
}

Error normalize_value_error(Error error) { return value_error(std::move(error)); }

DecodeState::DecodeState(const Package& source, const ParseLimits& parse_limits)
    : package(source),
      versions(source.summary.versions, source.summary.custom_versions),
      limits(parse_limits),
      byte_swapped(source.byte_swapped) {}

ValueResult<ValueTextSpan> DecodeState::add_text(std::string_view text) {
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()) ||
        doc.text_pool.size() + text.size() > GTextPoolLimit) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Decoded value text budget exceeded", GValueSection));
    }
    const ValueTextSpan span{static_cast<std::uint32_t>(doc.text_pool.size()),
                             static_cast<std::uint32_t>(text.size())};
    doc.text_pool.insert(doc.text_pool.end(), text.begin(), text.end());
    return span;
}

Status DecodeState::set_text(ValueTextSpan& slot, std::string_view text) {
    const ValueResult<ValueTextSpan> added = add_text(text);
    if (!added) {
        return std::unexpected(added.error());
    }
    slot = *added;
    return {};
}

ValueResult<std::uint32_t> DecodeState::create_node(std::uint32_t parent, std::uint32_t kind,
                                                    std::uint32_t role, std::uint32_t flags) {
    if (doc.nodes.size() >= GValueMaxNodes) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Decoded value node budget exceeded", GValueSection));
    }
    if (doc.nodes.size() >= static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Decoded value node index overflow", GValueSection));
    }
    DecodedValueNode node;
    node.kind = kind;
    node.role = role;
    node.flags = flags;
    node.parent_index = parent;
    const std::uint32_t index = static_cast<std::uint32_t>(doc.nodes.size());
    doc.nodes.push_back(node);
    return index;
}

void DecodeState::attach_child(std::uint32_t parent_index, std::uint32_t child_index) {
    DecodedValueNode& parent = doc.nodes[parent_index];
    DecodedValueNode& child = doc.nodes[child_index];
    child.parent_index = parent_index;
    child.next_sibling = LU_VALUE_NO_INDEX;
    if (parent.last_child == LU_VALUE_NO_INDEX) {
        parent.first_child = child_index;
    } else {
        doc.nodes[parent.last_child].next_sibling = child_index;
    }
    parent.last_child = child_index;
    ++parent.child_count;
}

void DecodeState::rollback(std::size_t node_mark, std::size_t text_mark) noexcept {
    if (doc.nodes.size() > node_mark) {
        doc.nodes.resize(node_mark);
    }
    if (doc.text_pool.size() > text_mark) {
        doc.text_pool.resize(text_mark);
    }
}

Status DecodeState::set_type_text(std::uint32_t node_index, std::string_view text) {
    return set_text(doc.nodes[node_index].type_text, text);
}

Status DecodeState::apply_tag_metadata(std::uint32_t node_index, const TaggedPropertyTag& tag,
                                       const PropertyTypeSpec& type, bool is_root) {
    (void)is_root;
    DecodedValueNode& node = doc.nodes[node_index];
    node.has_property_name = true;
    node.property_name = tag.name;
    const ValueResult<std::string> name_text =
        package.names.resolve_utf8(tag.name);
    if (name_text) {
        const Status text = set_text(node.property_name_text, *name_text);
        if (!text) {
            return text;
        }
    } else {
        const Status text = set_text(node.property_name_text, tag.name_text);
        if (!text) {
            return text;
        }
    }
    if (tag.has_array_index) {
        if (tag.array_index < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Property array index is negative", GValueSection,
                                              tag.tag_offset));
        }
        node.has_array_index = true;
        node.array_index = tag.array_index;
    }
    if (tag.has_property_guid) {
        node.has_property_guid = true;
        const std::uint32_t words[4] = {tag.property_guid.a, tag.property_guid.b,
                                        tag.property_guid.c, tag.property_guid.d};
        for (std::size_t word = 0; word < 4U; ++word) {
            for (std::size_t byte = 0; byte < 4U; ++byte) {
                node.property_guid[word * 4U + byte] =
                    static_cast<std::uint8_t>(words[word] >> (8U * byte));
            }
        }
    }
    node.modern_tag = tag.modern ? 1U : 0U;
    node.raw_tag_flags = tag.flags;
    node.has_tag_extensions = tag.has_extensions ? 1U : 0U;
    node.extension_mask = tag.extension_mask;
    node.has_overridable_information = tag.has_overridable_information ? 1U : 0U;
    node.overridden_property_operation = tag.overridden_property_operation;
    node.experimental_overridable_logic = tag.experimental_overridable_logic ? 1U : 0U;
    node.has_external_objects = tag.has_external_objects ? 1U : 0U;
    node.experimental_external_objects = tag.experimental_external_objects ? 1U : 0U;
    if (!tag.modern) {
        node.flags |= LU_VALUE_FLAG_LEGACY_TAG;
    }
    if (tag.has_unknown_flags) {
        node.flags |= LU_VALUE_FLAG_UNKNOWN_FLAGS;
    }
    if (tag.has_binary_or_native_serialize) {
        node.flags |= LU_VALUE_FLAG_BINARY_OR_NATIVE;
    }
    if (tag.skipped_serialize) {
        node.flags |= LU_VALUE_FLAG_SKIPPED;
    }
    return set_text(node.type_text, render_property_type(type));
}

void DecodeState::finish_value(std::uint32_t node_index, std::uint64_t offset,
                               std::uint64_t size) noexcept {
    doc.nodes[node_index].value_offset = offset;
    doc.nodes[node_index].value_size = size;
}

Error DecodeState::malformed(const char* message, std::uint64_t offset) const {
    return make_error(ErrorCategory::malformed_property, message, GValueSection, offset);
}

Error DecodeState::unsupported(const char* message, std::uint64_t offset) const {
    return unresolved_error(message, offset);
}

ValueResult<PropertyTypeSpec> build_property_type_spec(const Package& package,
                                                       const TaggedPropertyTag& tag) {
    PropertyTypeSpec root;
    root.name = tag.root_type_name;
    root.legacy = !tag.modern;
    if (tag.modern) {
        std::vector<const TypeNameNode*> stack;
        std::vector<PropertyTypeSpec*> targets;
        if (tag.type_tree.empty()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Modern property tag has no type tree",
                                              GValueSection));
        }
        stack.push_back(&tag.type_tree.front());
        targets.push_back(&root);
        while (!stack.empty()) {
            const TypeNameNode* source = stack.back();
            PropertyTypeSpec* target = targets.back();
            stack.pop_back();
            targets.pop_back();
            target->name = source->name_text;
            target->children.resize(source->children.size());
            for (std::size_t index = 0; index < source->children.size(); ++index) {
                stack.push_back(&source->children[index]);
                targets.push_back(&target->children[index]);
            }
        }
        return root;
    }
    auto resolve_into = [&](const NameRef& reference, std::string& out) -> Status {
        const ValueResult<std::string> text = package.names.resolve_utf8(reference);
        if (!text) {
            return std::unexpected(value_error(text.error()));
        }
        out = *text;
        return {};
    };
    if (tag.root_type_name == "StructProperty") {
        if (tag.has_legacy_struct_name) {
            PropertyTypeSpec child;
            child.legacy = true;
            const Status resolved = resolve_into(tag.legacy_struct_name, child.name);
            if (!resolved) {
                return std::unexpected(resolved.error());
            }
            root.children.push_back(std::move(child));
        }
        root.has_legacy_struct_guid = tag.has_legacy_struct_guid;
        root.legacy_struct_guid = tag.legacy_struct_guid;
        return root;
    }
    if (tag.root_type_name == "ByteProperty") {
        if (tag.has_legacy_enum_name && !package.names.is_none(tag.legacy_enum_name)) {
            PropertyTypeSpec child;
            child.legacy = true;
            const Status resolved = resolve_into(tag.legacy_enum_name, child.name);
            if (!resolved) {
                return std::unexpected(resolved.error());
            }
            root.children.push_back(std::move(child));
        }
        return root;
    }
    if (tag.root_type_name == "EnumProperty") {
        if (tag.has_legacy_enum_name) {
            PropertyTypeSpec enum_child;
            enum_child.legacy = true;
            const Status resolved = resolve_into(tag.legacy_enum_name, enum_child.name);
            if (!resolved) {
                return std::unexpected(resolved.error());
            }
            root.children.push_back(std::move(enum_child));
        }
        PropertyTypeSpec underlying;
        underlying.name = "ByteProperty";
        underlying.legacy = true;
        root.children.push_back(std::move(underlying));
        return root;
    }
    if (tag.root_type_name == "ArrayProperty" || tag.root_type_name == "SetProperty" ||
        tag.root_type_name == "OptionalProperty") {
        if (tag.has_legacy_inner_type) {
            PropertyTypeSpec child;
            child.legacy = true;
            const Status resolved = resolve_into(tag.legacy_inner_type, child.name);
            if (!resolved) {
                return std::unexpected(resolved.error());
            }
            root.children.push_back(std::move(child));
        }
        return root;
    }
    if (tag.root_type_name == "MapProperty") {
        if (tag.has_legacy_inner_type && tag.has_legacy_value_type) {
            PropertyTypeSpec key;
            key.legacy = true;
            PropertyTypeSpec value;
            value.legacy = true;
            Status resolved = resolve_into(tag.legacy_inner_type, key.name);
            if (!resolved) {
                return std::unexpected(resolved.error());
            }
            resolved = resolve_into(tag.legacy_value_type, value.name);
            if (!resolved) {
                return std::unexpected(resolved.error());
            }
            root.children.push_back(std::move(key));
            root.children.push_back(std::move(value));
        }
        return root;
    }
    return root;
}

std::string render_property_type(const PropertyTypeSpec& type) {
    std::string rendered = type.name;
    if (!type.children.empty()) {
        rendered.push_back('(');
        for (std::size_t index = 0; index < type.children.size(); ++index) {
            if (index != 0U) {
                rendered.push_back(',');
            }
            rendered += render_property_type(type.children[index]);
        }
        rendered.push_back(')');
    }
    return rendered;
}

ValueResult<std::uint32_t> decode_typed_value(DecodeState& state, BinaryReader& reader,
                                              std::uint64_t base_offset,
                                              const PropertyTypeSpec& type,
                                              std::uint32_t parent, std::uint32_t role,
                                              std::size_t depth, bool bare,
                                              const TaggedPropertyTag* source_tag) {
    if (depth > GValueMaxDepth) {
        return std::unexpected(state.malformed("Property value nesting exceeds the depth limit",
                                                base_offset + reader.position()));
    }
    const std::uint64_t start = base_offset + reader.position();
    ValueResult<std::uint32_t> result = std::unexpected(state.malformed("Unsupported type",
                                                                        start));
    const ScalarInfo* scalar = scalar_info(type.name);
    if (scalar != nullptr) {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_scalar_value(state, reader, base_offset, *scalar, parent, role);
    } else if (type.name == "BoolProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        if (!bare) {
            return std::unexpected(unresolved_error(
                "Tagged BoolProperty is stored in the tag, not a bare value", start));
        }
        bool boolean = false;
        const Status read = reader.read_bool8(boolean);
        if (!read) {
            return std::unexpected(value_error(read.error()));
        }
        const ValueResult<std::uint32_t> created =
            state.create_node(parent, LU_VALUE_BOOL, role, 0);
        if (!created) {
            return std::unexpected(created.error());
        }
        state.doc.nodes[*created].boolean = boolean ? 1U : 0U;
        result = *created;
    } else if (type.name == "ByteProperty") {
        result = decode_byte_value(state, reader, base_offset, type, parent, role);
    } else if (type.name == "EnumProperty") {
        result = decode_enum_value(state, reader, base_offset, type, parent, role);
    } else if (type.name == "NameProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_name_value(state, reader, base_offset, parent, role);
    } else if (type.name == "StrProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_fstring_value(state, reader, base_offset, parent, role);
    } else if (type.name == "Utf8StrProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_compact_string_value(state, reader, base_offset, LU_VALUE_UTF8_STRING,
                                             parent, role);
    } else if (type.name == "AnsiStrProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_compact_string_value(state, reader, base_offset, LU_VALUE_ANSI_STRING,
                                             parent, role);
    } else if (type.name == "TextProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_text_value(state, reader, base_offset, type, parent, role, depth);
    } else if (type.name == GObjectProperty || type.name == GClassProperty) {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_object_reference_value(
            state, reader, base_offset,
            type.name == GClassProperty ? LU_VALUE_CLASS_REF : LU_VALUE_OBJECT_REF, parent, role);
    } else if (type.name == GInterfaceProperty) {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_object_reference_value(state, reader, base_offset, LU_VALUE_INTERFACE_REF,
                                               parent, role);
    } else if (type.name == GWeakObjectProperty) {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_object_reference_value(state, reader, base_offset,
                                               LU_VALUE_WEAK_OBJECT_REF, parent, role);
    } else if (type.name == GLazyObjectProperty) {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_object_reference_value(state, reader, base_offset,
                                               LU_VALUE_LAZY_OBJECT_REF, parent, role);
    } else if (type.name == GSoftObjectProperty || type.name == GSoftClassProperty ||
               type.name == GAssetObjectProperty) {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        const std::uint32_t kind =
            type.name == GSoftClassProperty ? LU_VALUE_SOFT_CLASS_REF : LU_VALUE_SOFT_OBJECT_REF;
        result = decode_soft_path_value(state, reader, base_offset, kind, parent, role);
    } else if (type.name == "DelegateProperty" || type.name == "MulticastInlineDelegateProperty" ||
               type.name == "MulticastSparseDelegateProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_delegate_value(state, reader, base_offset, type, parent, role, depth);
    } else if (type.name == "FieldPathProperty") {
        const Status check = require_no_children(type, start);
        if (!check) {
            return std::unexpected(check.error());
        }
        result = decode_field_path_value(state, reader, base_offset, parent, role);
    } else if (type.name == "StructProperty") {
        result = decode_struct_value(state, reader, base_offset, type, parent, role, depth, bare,
                                     source_tag);
    } else if (type.name == "ArrayProperty" || type.name == "SetProperty" ||
               type.name == "MapProperty" || type.name == "OptionalProperty") {
        result = decode_container_value(state, reader, base_offset, type, parent, role, depth,
                                        source_tag);
    } else {
        return std::unexpected(unresolved_error("Property type is not supported", start));
    }
    if (!result) {
        return std::unexpected(result.error());
    }
    const std::uint64_t end = base_offset + reader.position();
    DecodedValueNode& node = state.doc.nodes[*result];
    node.value_offset = start;
    node.value_size = end - start;
    const Status type_text = state.set_type_text(*result, render_property_type(type));
    if (!type_text) {
        return std::unexpected(type_text.error());
    }
    return *result;
}

ValueResult<std::uint32_t> decode_tagged_field(DecodeState& state, const TaggedPropertyTag& tag,
                                               const PropertyTypeSpec& type,
                                               std::uint64_t field_offset,
                                               std::uint64_t field_size, std::uint32_t parent,
                                               std::uint32_t role, bool is_root,
                                               std::size_t depth) {
    if (field_offset > state.doc.value_bytes.size() ||
        field_size > state.doc.value_bytes.size() - field_offset) {
        return std::unexpected(state.malformed("Property value range exceeds the export payload",
                                                field_offset));
    }
    if (depth > GValueMaxDepth) {
        return std::unexpected(state.malformed("Property value nesting exceeds the depth limit",
                                                field_offset));
    }
    const std::size_t node_mark = state.doc.nodes.size();
    const std::size_t text_mark = state.doc.text_pool.size();
    if (tag.skipped_serialize) {
        const ValueResult<std::uint32_t> created =
            state.create_node(parent, LU_VALUE_NONE, role, LU_VALUE_FLAG_SKIPPED);
        if (!created) {
            return std::unexpected(created.error());
        }
        const Status metadata = state.apply_tag_metadata(*created, tag, type, is_root);
        if (!metadata) {
            return std::unexpected(metadata.error());
        }
        state.finish_value(*created, field_offset, 0);
        if (parent != LU_VALUE_NO_INDEX) {
            state.attach_child(parent, *created);
        }
        return *created;
    }
    if (tag.root_type_name == "BoolProperty") {
        const ValueResult<std::uint32_t> created =
            state.create_node(parent, LU_VALUE_BOOL, role, 0);
        if (!created) {
            return std::unexpected(created.error());
        }
        state.doc.nodes[*created].boolean = tag.bool_true ? 1U : 0U;
        const Status metadata = state.apply_tag_metadata(*created, tag, type, is_root);
        if (!metadata) {
            return std::unexpected(metadata.error());
        }
        state.finish_value(*created, field_offset, 0);
        if (parent != LU_VALUE_NO_INDEX) {
            state.attach_child(parent, *created);
        }
        return *created;
    }
    if (!tag.has_value_bytes) {
        return std::unexpected(state.malformed("Property tag has no value bytes", field_offset));
    }
    const std::span<const std::uint8_t> slice =
        std::span<const std::uint8_t>(state.doc.value_bytes).subspan(
            static_cast<std::size_t>(field_offset), static_cast<std::size_t>(field_size));
    BinaryReader reader(slice, state.byte_swapped);
    ValueResult<std::uint32_t> decoded =
        decode_typed_value(state, reader, field_offset, type, parent, role, depth, false, &tag);
    if (!decoded) {
        if (state.strict_struct_proof || !is_unsupported_error(decoded.error())) {
            return std::unexpected(decoded.error());
        }
        state.rollback(node_mark, text_mark);
        const ValueResult<std::uint32_t> fallback =
            state.create_node(parent, LU_VALUE_UNKNOWN, role, 0);
        if (!fallback) {
            return std::unexpected(fallback.error());
        }
        const Status metadata = state.apply_tag_metadata(*fallback, tag, type, is_root);
        if (!metadata) {
            return std::unexpected(metadata.error());
        }
        state.finish_value(*fallback, field_offset, field_size);
        if (parent != LU_VALUE_NO_INDEX) {
            state.attach_child(parent, *fallback);
        }
        return *fallback;
    }
    if (!reader.at_end()) {
        return std::unexpected(state.malformed(
            "Known property value did not consume its exact serialized Size",
            field_offset + reader.position()));
    }
    const Status metadata = state.apply_tag_metadata(*decoded, tag, type, is_root);
    if (!metadata) {
        return std::unexpected(metadata.error());
    }
    if (parent != LU_VALUE_NO_INDEX) {
        state.attach_child(parent, *decoded);
    }
    return *decoded;
}

} // namespace libuasset::value_detail

namespace libuasset {
namespace {

/** Decode once, with optional strict write provenance attached to this decode. */
ValueResult<DecodedPropertyValue> decode_value_impl(
    const Package& package, const TaggedPropertyTag& tag,
    std::span<const std::uint8_t> value_bytes, const ParseLimits& limits,
    c_api_detail::StrictTaggedStructProof* observer) {
    if (tag.terminator) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Cannot decode the None terminator as a property",
                                          "property-value"));
    }
    if (value_bytes.size() > GValueMaxBytes) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Property value exceeds the decoded byte budget",
                                          "property-value"));
    }
    const ValueResult<PropertyTypeSpec> type =
        value_detail::build_property_type_spec(package, tag);
    if (!type) {
        return std::unexpected(type.error());
    }
    value_detail::DecodeState state(package, limits);
    state.strict_struct_proof = observer;
    state.doc.byte_swapped = package.byte_swapped;
    state.doc.value_bytes.assign(value_bytes.begin(), value_bytes.end());
    const ValueResult<std::uint32_t> root = value_detail::decode_tagged_field(
        state, tag, *type, 0U, state.doc.value_bytes.size(), LU_VALUE_NO_INDEX,
        LU_VALUE_ROLE_ROOT, true, 0U);
    if (!root) {
        return std::unexpected(root.error());
    }
    return std::move(state.doc);
}

} // namespace

ValueResult<DecodedPropertyValue> decode_tagged_property_value(
    const Package& package, const TaggedPropertyTag& tag,
    std::span<const std::uint8_t> value_bytes, const ParseLimits& limits) {
    return decode_value_impl(package, tag, value_bytes, limits, nullptr);
}

ValueResult<DecodedPropertyValue> value_detail::decode_tagged_property_value_with_proof(
    const Package& package, const TaggedPropertyTag& tag, std::span<const std::uint8_t> value_bytes,
    const ParseLimits& limits, c_api_detail::StrictTaggedStructProof& observer) {
    return decode_value_impl(package, tag, value_bytes, limits, &observer);
}

} // namespace libuasset
