#include "libuasset/libuasset_tagged_struct_reader.h"

#include <algorithm>
#include <memory>
#include <set>
#include <string>
#include <tuple>

#include "c_api_tagged_internal.h"
#include "known_tagged_struct_value.h"
#include "name_property_codec.h"
#include "numeric_types.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

struct lu_tagged_struct_snapshot {
    std::vector<lu_tagged_struct_snapshot_node> nodes;
    std::vector<uint32_t> type_begin;
    std::vector<TaggedStructTypeAtom> type_nodes;
};

namespace {

constexpr const char* GSection = "tagged-struct-reader";
constexpr size_t GMaxDepth = 64;
constexpr size_t GMaxFields = 1U << 16;
constexpr size_t GMaxBytes = 16U << 20;
constexpr size_t GMaxTypeAtoms = 1U << 20;
constexpr uint8_t GBoolTrue = 0x10U;

lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

Error reader_error(ErrorCategory category, const char* message) {
    return make_error(category, message, GSection);
}

Error framing_error(Error source) {
    if (source.category == ErrorCategory::malformed_structure)
        source.category = ErrorCategory::malformed_property;
    return source;
}

Status supported_context(const Package& package) {
    if (!package.summary.versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName))
        return std::unexpected(
            reader_error(ErrorCategory::unsupported_version,
                         "Tagged struct reader requires complete-type property tags"));
    if ((package.summary.package_flags & package_flags::kForbiddenMask) != 0)
        return std::unexpected(
            reader_error(ErrorCategory::unsupported_operation,
                         "Tagged struct reader requires a versioned editor package"));
    return {};
}

bool guid_type_name(const TypeNameNode& node) {
    if (node.name.number != 0 || node.name_text.size() != 32 || !node.children.empty())
        return false;
    bool nonzero = false;
    for (const char c : node.name_text) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return false;
        nonzero |= c != '0';
    }
    return nonzero;
}

bool metadata_name(const Package& package, const TypeNameNode& node) {
    if (node.name.number < 0 || package.names.is_none(node.name) || node.name_text.empty() ||
        node.name_text.find('\0') != std::string::npos || node.inner_count < 0 ||
        static_cast<size_t>(node.inner_count) != node.children.size())
        return false;
    const ValueResult<std::string> stored = package.names.resolve_utf8(node.name);
    return stored && *stored == node.name_text;
}

/** Only the ordinary complete named identity, never matching by byte length
 * or basename. The caller of strict preflight supplies the parsed node from
 * an already proved outer tag; internal and public readers share this gate. */
bool known_struct_type(const Package& package, const TypeNameNode& root) {
    if (!metadata_name(package, root) || root.name.number != 0 ||
        root.name_text != "StructProperty" || root.children.empty() || root.children.size() > 2)
        return false;
    const TypeNameNode& name = root.children.front();
    if (!metadata_name(package, name) || name.children.empty() || name.children.size() > GMaxDepth)
        return false;
    for (const TypeNameNode& outer : name.children)
        if (!metadata_name(package, outer) || !outer.children.empty())
            return false;
    if (root.children.size() == 2) {
        const TypeNameNode& guid = root.children[1];
        if (!metadata_name(package, guid) || !guid_type_name(guid))
            return false;
    }
    return true;
}

bool simple_tag(const TaggedPropertyTag& tag) noexcept {
    return !tag.has_unknown_flags && !tag.has_extensions && !tag.has_binary_or_native_serialize &&
           !tag.skipped_serialize && !tag.bool_true;
}

bool append_type(const TypeNameNode& type, std::vector<TaggedStructTypeAtom>& output) {
    if (output.size() >= GMaxTypeAtoms)
        return false;
    output.push_back({type.name, type.inner_count});
    for (const TypeNameNode& child : type.children)
        if (!append_type(child, output))
            return false;
    return true;
}

char ascii_lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

using NameOccurrence = std::tuple<std::string, int32_t, int32_t>;

/** Inspect an already fenced body without recursive probing of opaque fields. */
class Inspector {
  public:
    explicit Inspector(const Package& pkg) : package(pkg) {}

    ValueResult<lu_tagged_struct_snapshot> read(std::span<const uint8_t> body) {
        const Status supported = supported_context(package);
        if (!supported)
            return std::unexpected(supported.error());
        if (body.size() > GMaxBytes)
            return std::unexpected(
                reader_error(ErrorCategory::invalid_argument, "Tagged struct exceeds byte limit"));
        const ValueResult<uint32_t> result = fields(body, 0, 0);
        if (!result)
            return std::unexpected(result.error());
        return std::move(snapshot);
    }

  private:
    /** Append validated fields in wire preorder, keeping value offsets relative to the root. */
    ValueResult<uint32_t> fields(std::span<const uint8_t> body, size_t offset, uint32_t depth) {
        if (depth > GMaxDepth)
            return std::unexpected(reader_error(ErrorCategory::malformed_property,
                                                "Tagged struct exceeds nesting limit"));
        ParseLimits limits;
        limits.max_property_tags = GMaxFields - snapshot.nodes.size();
        const VersionView versions(package.summary.versions, package.summary.custom_versions);
        Diagnostics diagnostics;
        const ValueResult<TaggedPropertyStream> parsed = parse_tagged_property_stream(
            body, false, versions, package.names, limits, diagnostics, package.byte_swapped, false);
        if (!parsed)
            return std::unexpected(framing_error(parsed.error()));
        if (parsed->consumed_size != body.size())
            return std::unexpected(reader_error(ErrorCategory::malformed_property,
                                                "Struct value does not end at its exact None"));

        uint32_t immediate = 0;
        std::set<NameOccurrence> seen;
        for (const TaggedPropertyTag& tag : parsed->properties) {
            if (tag.terminator)
                break;
            if (tag.has_unknown_flags)
                return std::unexpected(reader_error(ErrorCategory::unsupported_operation,
                                                    "Unknown nested tag framing flags"));
            if (snapshot.nodes.size() >= GMaxFields || !tag.modern || tag.type_tree.size() != 1)
                return std::unexpected(reader_error(ErrorCategory::malformed_property,
                                                    "Too many or unframed tagged struct fields"));
            ValueResult<std::string> name = package.names.resolve_utf8({tag.name.index, 0});
            if (!name)
                return std::unexpected(framing_error(name.error()));
            if (tag.name.number < 0 || tag.array_index < 0 || name->empty() ||
                name->find('\0') != std::string::npos)
                return std::unexpected(
                    reader_error(ErrorCategory::malformed_property,
                                 "Invalid tagged struct field name or array index"));
            std::ranges::transform(*name, name->begin(), ascii_lower);
            if (!seen.emplace(std::move(*name), tag.name.number, tag.array_index).second)
                return std::unexpected(reader_error(ErrorCategory::malformed_property,
                                                    "Duplicate tagged struct field occurrence"));

            const size_t index = snapshot.nodes.size();
            const TypeNameNode& type = tag.type_tree.front();
            lu_tagged_struct_snapshot_node node{};
            node.name = {tag.name.index, tag.name.number};
            node.root_type = {type.name.index, type.name.number};
            node.depth = depth;
            node.subtree_nodes = 1;
            node.array_index = tag.array_index;
            node.declared_size = tag.size;
            node.flags = tag.flags;
            node.tag_offset = offset + tag.tag_offset;
            node.tag_size = tag.tag_size;
            node.has_value_bytes = tag.has_value_bytes;
            if (tag.has_value_bytes) {
                node.value_offset = offset + tag.value_offset;
                node.value_size = tag.value_size;
            }
            if (tag.has_property_guid) {
                node.property_guid_words[0] = tag.property_guid.a;
                node.property_guid_words[1] = tag.property_guid.b;
                node.property_guid_words[2] = tag.property_guid.c;
                node.property_guid_words[3] = tag.property_guid.d;
            }
            const uint32_t type_start = static_cast<uint32_t>(snapshot.type_nodes.size());
            if (!append_type(type, snapshot.type_nodes))
                return std::unexpected(reader_error(ErrorCategory::malformed_property,
                                                    "Tagged struct exceeds type-node limit"));
            node.type_node_count = static_cast<uint32_t>(snapshot.type_nodes.size()) - type_start;

            const std::span<const uint8_t> slice =
                tag.has_value_bytes ? body.subspan(static_cast<size_t>(tag.value_offset),
                                                   static_cast<size_t>(tag.value_size))
                                    : std::span<const uint8_t>{};
            const Status classified = classify(tag, type, slice, node);
            if (!classified)
                return std::unexpected(classified.error());
            snapshot.nodes.push_back(node);
            snapshot.type_begin.push_back(type_start);
            if (node.kind == LU_TAGGED_STRUCT_NODE_STRUCT) {
                const ValueResult<uint32_t> children =
                    fields(slice, offset + static_cast<size_t>(tag.value_offset), depth + 1);
                if (!children)
                    return std::unexpected(children.error());
                snapshot.nodes[index].immediate_children = *children;
                snapshot.nodes[index].subtree_nodes =
                    static_cast<uint32_t>(snapshot.nodes.size() - index);
            }
            ++immediate;
        }
        return immediate;
    }

    /** Decode only the supported well-framed values and keep other fields opaque. */
    Status classify(const TaggedPropertyTag& tag, const TypeNameNode& type,
                    std::span<const uint8_t> value, lu_tagged_struct_snapshot_node& node) const {
        if (tag.skipped_serialize) {
            node.kind = LU_TAGGED_STRUCT_NODE_SKIPPED;
            return {};
        }
        node.kind = LU_TAGGED_STRUCT_NODE_OPAQUE;
        if (tag.has_extensions || tag.has_binary_or_native_serialize || type.name.number != 0)
            return {};

        if (type.name_text == "StructProperty") {
            if (simple_tag(tag) && known_struct_type(package, type))
                node.kind = LU_TAGGED_STRUCT_NODE_STRUCT;
            return {};
        }
        if (!type.children.empty())
            return {};
        if (type.name_text == "BoolProperty") {
            node.kind = LU_TAGGED_STRUCT_NODE_BOOL;
            node.value.boolean = tag.bool_true ? 1 : 0;
            return {};
        }
        if (tag.bool_true)
            return {};
        if (type.name_text == "NameProperty") {
            const ValueResult<NameRef> name = read_bare_name_property(package, value);
            if (!name)
                return std::unexpected(framing_error(name.error()));
            node.kind = LU_TAGGED_STRUCT_NODE_NAME;
            node.value.name_value = {name->index, name->number};
        } else if (const NumericType* expected = numeric_type(type.name_text)) {
            if (value.size() != expected->width)
                return std::unexpected(reader_error(ErrorCategory::malformed_property,
                                                    "Tagged struct numeric child has wrong width"));
            if (lu_numeric_decode(expected->kind, static_cast<uint8_t>(package.byte_swapped),
                                  value.data(), value.size(), &node.value.numeric,
                                  nullptr) != LU_OK)
                return std::unexpected(
                    reader_error(ErrorCategory::malformed_property,
                                 "Tagged struct numeric child could not be decoded"));
            node.kind = LU_TAGGED_STRUCT_NODE_NUMERIC;
        }
        return {};
    }

    const Package& package;
    lu_tagged_struct_snapshot snapshot;
};

/** Publish ownership only after the complete recursive inspection succeeds. */
lu_status publish(const Package& package, std::span<const uint8_t> body,
                  lu_tagged_struct_snapshot** out, lu_error* error) {
    ValueResult<lu_tagged_struct_snapshot> result = Inspector(package).read(body);
    if (!result)
        return set_error(error, result.error());
    std::unique_ptr<lu_tagged_struct_snapshot> owned =
        std::make_unique<lu_tagged_struct_snapshot>(std::move(*result));
    *out = owned.release();
    return LU_OK;
}

} // namespace

ValueResult<KnownTaggedStructShape>
libuasset::c_api_detail::inspect_known_tagged_struct_value(const Package& package,
                                                           const TypeNameNode& authoritative_outer,
                                                           std::span<const uint8_t> body) {
    if (!known_struct_type(package, authoritative_outer))
        return std::unexpected(reader_error(ErrorCategory::unsupported_operation,
                                            "Unproven authoritative outer struct identity"));
    const ValueResult<lu_tagged_struct_snapshot> snapshot = Inspector(package).read(body);
    if (!snapshot)
        return std::unexpected(snapshot.error());
    KnownTaggedStructShape shape;
    if (!append_type(authoritative_outer, shape.authoritative_outer_type))
        return std::unexpected(reader_error(ErrorCategory::malformed_property,
                                            "Outer struct identity exceeds type limits"));
    shape.ordered_fields.reserve(snapshot->nodes.size());
    for (size_t i = 0; i < snapshot->nodes.size(); ++i) {
        const lu_tagged_struct_snapshot_node& node = snapshot->nodes[i];
        if (node.kind == LU_TAGGED_STRUCT_NODE_OPAQUE || node.kind == LU_TAGGED_STRUCT_NODE_SKIPPED)
            return std::unexpected(
                reader_error(ErrorCategory::unsupported_operation,
                             "Cannot reconstruct opaque or skipped struct field"));
        const std::vector<TaggedStructTypeAtom>::const_iterator first =
            snapshot->type_nodes.begin() + snapshot->type_begin[i];
        const uint8_t identity_flags = node.kind == LU_TAGGED_STRUCT_NODE_BOOL
                                           ? static_cast<uint8_t>(node.flags & ~GBoolTrue)
                                           : node.flags;
        const uint32_t* guid = node.property_guid_words;
        shape.ordered_fields.push_back({{node.name.index, node.name.number},
                                        {first, first + node.type_node_count},
                                        node.depth,
                                        node.array_index,
                                        identity_flags,
                                        {guid[0], guid[1], guid[2], guid[3]}});
    }
    return shape;
}

lu_status lu_package_decode_tagged_struct_value(const lu_package* package, const uint8_t* data,
                                                size_t size, lu_tagged_struct_snapshot** out,
                                                lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !data || !out)
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Missing tagged struct input or output");
            return publish(package->package, {data, size}, out, error);
        },
        GSection);
}

lu_status lu_package_read_tagged_struct_property(const lu_package* package,
                                                 const lu_tagged_stream_range* range,
                                                 uint32_t ordinal, lu_tagged_struct_snapshot** out,
                                                 lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Missing tagged struct range or output");
            if (range->length > GMaxBytes)
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Outer tagged stream exceeds byte limit");
            const Status supported = supported_context(package->package);
            if (!supported)
                return set_error(error, supported.error());
            const ValueResult<ParsedTaggedExport> parsed =
                parse_tagged_export(package->package, *range);
            if (!parsed)
                return set_error(error, framing_error(parsed.error()));
            const std::vector<TaggedPropertyTag>& properties = parsed->stream.properties;
            if (ordinal >= properties.size() || properties[ordinal].terminator)
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Struct property ordinal is out of range");
            const TaggedPropertyTag& tag = properties[ordinal];
            if (!tag.modern || !simple_tag(tag) || !tag.has_value_bytes || tag.array_index < 0 ||
                tag.type_tree.size() != 1 ||
                !known_struct_type(package->package, tag.type_tree.front()))
                return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Selected property is not an ordinary tagged StructProperty");
            if (std::ranges::any_of(
                    properties, [](const auto& property) { return property.has_unknown_flags; }))
                return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Unknown outer tag framing flags");
            const size_t at = static_cast<size_t>(range->offset + tag.value_offset);
            return publish(package->package, parsed->payload.subspan(at, tag.value_size), out,
                           error);
        },
        GSection);
}

uint32_t lu_tagged_struct_snapshot_count(const lu_tagged_struct_snapshot* snapshot) {
    return snapshot ? static_cast<uint32_t>(snapshot->nodes.size()) : 0;
}

lu_status lu_tagged_struct_snapshot_get(const lu_tagged_struct_snapshot* snapshot, uint32_t index,
                                        lu_tagged_struct_snapshot_node* out, lu_error* error) {
    lu_error_clear(error);
    if (!snapshot || !out || index >= snapshot->nodes.size())
        return fail(error, LU_ERROR_INVALID_ARGUMENT, "Invalid tagged struct snapshot ordinal");
    *out = snapshot->nodes[index];
    return LU_OK;
}

lu_status lu_tagged_struct_snapshot_get_type_node(const lu_tagged_struct_snapshot* snapshot,
                                                  uint32_t field_index, uint32_t type_index,
                                                  lu_tagged_struct_type_node* out,
                                                  lu_error* error) {
    lu_error_clear(error);
    if (!snapshot || !out || field_index >= snapshot->nodes.size() ||
        type_index >= snapshot->nodes[field_index].type_node_count)
        return fail(error, LU_ERROR_INVALID_ARGUMENT, "Invalid tagged struct type-node ordinal");
    const TaggedStructTypeAtom& value =
        snapshot->type_nodes[snapshot->type_begin[field_index] + type_index];
    *out = {{value.name.index, value.name.number}, value.children};
    return LU_OK;
}

void lu_tagged_struct_snapshot_release(lu_tagged_struct_snapshot* snapshot) {
    delete snapshot;
}
