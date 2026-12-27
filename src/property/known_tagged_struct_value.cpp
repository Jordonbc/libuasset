// SPDX-License-Identifier: MPL-2.0

#include "property/known_tagged_struct_value.h"

#include <algorithm>
#include <utility>

#include "core/numeric_types.h"
#include "property/property_values_detail.h"

namespace libuasset::property_detail {

namespace {

constexpr const char* GSection = "known-tagged-struct";
constexpr std::size_t GGuidNameDigits = 32;
constexpr std::size_t GMaxStructTypeChildren = 2;
constexpr std::uint8_t GBoolTrueFlag = 0x10;
constexpr std::size_t GNameWireBytes = 8;

Error proof_error(ErrorCategory category, const char* message) {
    return make_error(category, message, GSection);
}

/** Resolve the original serialized reference; rendered type text alone is not authority. */
bool metadata_name(const Package& package, const TypeNameNode& node) {
    if (node.name.number < 0 || package.names.is_none(node.name) || node.name_text.empty() ||
        node.name_text.find('\0') != std::string::npos || node.inner_count < 0 ||
        static_cast<std::size_t>(node.inner_count) != node.children.size())
        return false;
    const ValueResult<std::string> stored = package.names.resolve_utf8(node.name);
    return stored && *stored == node.name_text;
}

bool guid_type_name(const TypeNameNode& node) noexcept {
    if (node.name.number != 0 || node.name_text.size() != GGuidNameDigits || !node.children.empty())
        return false;
    bool nonzero = false;
    for (const char c : node.name_text) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return false;
        nonzero |= c != '0';
    }
    return nonzero;
}

bool ordinary_modern(const TaggedPropertyTag& tag) noexcept {
    return !tag.terminator && tag.modern && tag.type_tree.size() == 1U && !tag.has_unknown_flags &&
           !tag.has_extensions && !tag.has_binary_or_native_serialize && !tag.skipped_serialize;
}

/** Preserve exact stored spelling and the authoring codec's ASCII equivalence. */
char ascii_lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

void append_type(const TypeNameNode& type, std::vector<TaggedStructTypeAtom>& output) {
    output.push_back({type.name, type.inner_count});
    for (const TypeNameNode& child : type.children)
        append_type(child, output);
}

} // namespace

bool StrictTaggedStructProof::covers(std::uint64_t base, std::uint64_t prefix,
                                     std::uint64_t size) const noexcept {
    return base <= extent && prefix <= extent - base && size <= extent - base - prefix;
}

Status StrictTaggedStructProof::validate_struct_tag(const Package& package,
                                                    const TaggedPropertyTag& tag) const {
    if (!ordinary_modern(tag) || tag.bool_true || !tag.has_value_bytes ||
        tag.root_type_name != "StructProperty")
        return std::unexpected(proof_error(ErrorCategory::unsupported_operation,
                                           "Unproved ordinary tagged StructProperty framing"));
    const TypeNameNode& root = tag.type_tree.front();
    if (root.name.number != 0 || root.name_text != "StructProperty" ||
        !metadata_name(package, root) || root.children.empty() ||
        root.children.size() > GMaxStructTypeChildren)
        return std::unexpected(proof_error(ErrorCategory::unsupported_operation,
                                           "Unproved tagged StructProperty type descriptor"));
    const TypeNameNode& name = root.children.front();
    if (!metadata_name(package, name) || name.children.empty() ||
        name.children.size() > effective_max_nesting_depth(package.limits))
        return std::unexpected(proof_error(ErrorCategory::unsupported_operation,
                                           "Unproved tagged struct identity or outer path"));
    for (const TypeNameNode& outer : name.children)
        if (!metadata_name(package, outer) || !outer.children.empty())
            return std::unexpected(proof_error(ErrorCategory::unsupported_operation,
                                               "Unproved tagged struct outer identity"));
    if (root.children.size() == GMaxStructTypeChildren) {
        const TypeNameNode& guid = root.children.back();
        if (!metadata_name(package, guid) || !guid_type_name(guid))
            return std::unexpected(proof_error(ErrorCategory::unsupported_operation,
                                               "Unsupported tagged struct type GUID"));
    }
    return {};
}

Status StrictTaggedStructProof::observe(const Package& package,
                                        std::span<const std::uint8_t> stream,
                                        const TaggedPropertyTag& tag, std::uint64_t base,
                                        std::size_t depth,
                                        StrictTaggedStructOccurrences& occurrences) {
    if (!covers(base, 0, stream.size()) || tag.tag_offset > stream.size() ||
        tag.tag_size > stream.size() - tag.tag_offset ||
        (tag.has_value_bytes &&
         (tag.value_offset > stream.size() || tag.value_size > stream.size() - tag.value_offset ||
          tag.value_offset != tag.tag_offset + tag.tag_size)))
        return std::unexpected(proof_error(ErrorCategory::malformed_property,
                                           "Tagged struct proof window is outside the value"));
    const std::span<const std::uint8_t> header = stream.subspan(
        static_cast<std::size_t>(tag.tag_offset), static_cast<std::size_t>(tag.tag_size));

    bool inline_bool = false;
    if (tag.terminator) {
        if (tag.tag_size != GNameWireBytes || !package.names.is_none(tag.name) ||
            tag.tag_offset + tag.tag_size != stream.size())
            return std::unexpected(proof_error(ErrorCategory::malformed_property,
                                               "Tagged struct does not end at its exact None"));
    } else {
        if (!ordinary_modern(tag))
            return std::unexpected(proof_error(ErrorCategory::unsupported_operation,
                                               "Cannot prove skipped, native or extended field"));
        ValueResult<std::string> name = package.names.resolve_utf8({tag.name.index, 0});
        if (!name || tag.name.number < 0 || tag.array_index < 0 || name->empty() ||
            name->find('\0') != std::string::npos)
            return std::unexpected(proof_error(ErrorCategory::malformed_property,
                                               "Invalid tagged struct field identity"));
        std::ranges::transform(*name, name->begin(), ascii_lower);
        if (!occurrences.emplace(std::move(*name), tag.name.number, tag.array_index).second)
            return std::unexpected(proof_error(ErrorCategory::malformed_property,
                                               "Duplicate tagged struct field occurrence"));
        const TypeNameNode& type = tag.type_tree.front();
        if (type.name.number != 0 || type.name_text != tag.root_type_name)
            return std::unexpected(
                proof_error(ErrorCategory::unsupported_operation, "Unproved leaf type metadata"));
        if (type.name_text != "StructProperty") {
            if (!type.children.empty())
                return std::unexpected(proof_error(ErrorCategory::unsupported_operation,
                                                   "Cannot prove parameterized tagged leaf"));
            inline_bool = type.name_text == "BoolProperty";
            if (inline_bool) {
                if (tag.has_value_bytes || tag.size != 0 || tag.bool_wire_mask != GBoolTrueFlag ||
                    tag.bool_wire_offset < tag.tag_offset ||
                    tag.bool_wire_offset - tag.tag_offset >= tag.tag_size)
                    return std::unexpected(proof_error(ErrorCategory::malformed_property,
                                                       "Unproved Bool wire flag location"));
            } else {
                if (tag.bool_true || !tag.has_value_bytes)
                    return std::unexpected(proof_error(ErrorCategory::unsupported_operation,
                                                       "Cannot prove non-Bool inline flag"));
                const NumericType* numeric = numeric_type(type.name_text);
                const std::size_t size = numeric                            ? numeric->width
                                         : type.name_text == "NameProperty" ? GNameWireBytes
                                                                            : 0U;
                if (size == 0U)
                    return std::unexpected(
                        proof_error(ErrorCategory::unsupported_operation,
                                    "Only fixed numeric, Name and Bool leaves are proved"));
                if (tag.value_size != size)
                    return std::unexpected(proof_error(ErrorCategory::malformed_property,
                                                       "Tagged struct leaf has wrong wire width"));
            }
        }
    }
    StrictTaggedStructRecord record{
        base + tag.tag_offset,
        base + (tag.has_value_bytes ? tag.value_offset : tag.tag_offset + tag.tag_size),
        tag.has_value_bytes ? tag.value_size : 0U,
        depth,
        tag.terminator,
        {header.begin(), header.end()}};
    if (inline_bool) {
        const std::size_t index = static_cast<std::size_t>(tag.bool_wire_offset - tag.tag_offset);
        record.header[index] &= static_cast<std::uint8_t>(~GBoolTrueFlag);
    }
    shape.ordered_records.push_back(std::move(record));
    return {};
}

Status StrictTaggedStructProof::verify_decoded(const TaggedPropertyTag& tag,
                                               std::uint32_t kind) const {
    const std::string& name = tag.root_type_name;
    const bool valid = name == "StructProperty" ? kind == GValueKindStruct
                       : name == "BoolProperty" ? kind == GValueKindBool
                       : name == "NameProperty"
                           ? kind == GValueKindName
                           : (kind >= GValueKindInt8 && kind <= GValueKindDouble);
    if (!valid)
        return std::unexpected(
            proof_error(ErrorCategory::unsupported_operation,
                        "Canonical decode did not produce the proved strict field kind"));
    return {};
}

KnownTaggedStructShape StrictTaggedStructProof::take() && {
    return std::move(shape);
}

ValueResult<KnownTaggedStructShape>
inspect_known_tagged_struct_value(const Package& package,
                                  const TaggedPropertyTag& authoritative_outer,
                                  std::span<const std::uint8_t> body) {
    if (!package.summary.versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName))
        return std::unexpected(
            proof_error(ErrorCategory::unsupported_version,
                        "Tagged struct proof requires complete-type property tags"));
    if ((package.summary.package_flags & package_flags::kForbiddenMask) != 0)
        return std::unexpected(
            proof_error(ErrorCategory::unsupported_operation,
                        "Tagged struct proof requires an ordinary editor package"));
    if (authoritative_outer.size < 0 ||
        static_cast<std::uint64_t>(authoritative_outer.size) != body.size() ||
        authoritative_outer.value_size != body.size())
        return std::unexpected(proof_error(ErrorCategory::invalid_argument,
                                           "Tagged struct proof requires the exact stored value"));
    StrictTaggedStructProof observer(body.size());
    const Status valid = observer.validate_struct_tag(package, authoritative_outer);
    if (!valid)
        return std::unexpected(valid.error());
    const ValueResult<DecodedPropertyValue> decoded =
        value_detail::decode_tagged_property_value_with_proof(package, authoritative_outer, body,
                                                              package.limits, observer);
    if (!decoded)
        return std::unexpected(decoded.error());
    if (decoded->nodes.empty() || decoded->nodes.front().kind != GValueKindStruct ||
        decoded->nodes.front().value_size != body.size())
        return std::unexpected(
            proof_error(ErrorCategory::unsupported_operation,
                        "Canonical decoder did not consume a proved tagged struct"));
    append_type(authoritative_outer.type_tree.front(), observer.shape.authoritative_outer_type);
    return std::move(observer).take();
}

} // namespace libuasset::property_detail
