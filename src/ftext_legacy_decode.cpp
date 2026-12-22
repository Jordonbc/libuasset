#include "ftext_value_internal.h"

namespace libuasset::ftext_detail {
namespace {

constexpr const char* GTextSection = "ftext-value";

Error malformed(const char* message, std::uint64_t offset) {
    return make_error(ErrorCategory::malformed_property, message, GTextSection, offset);
}

Error unresolved(const char* message, std::uint64_t offset) {
    return make_error(ErrorCategory::schema_unresolved, message, GTextSection, offset);
}

Error normalized(Error error) {
    return value_detail::normalize_value_error(std::move(error));
}

} // namespace

ValueResult<std::uint32_t> decode_legacy_text_value(DecodeState& state, BinaryReader& reader,
                                                    std::uint64_t base_offset,
                                                    std::uint32_t parent, std::uint32_t role,
                                                    const DecodeGates& gates) {
    const std::uint64_t start = base_offset + reader.position();
    bool has_namespace_key = false;
    if (gates.legacy_namespace_key > kGatePresent)
        return std::unexpected(malformed("Legacy FText gate value is outside 0..2", start));
    if (gates.legacy_namespace_key == kGatePresent) {
        has_namespace_key = true;
    } else if (gates.legacy_namespace_key == kGateAbsent) {
        has_namespace_key = false;
    } else if (role != LU_VALUE_ROLE_ROOT) {
        return std::unexpected(unresolved(
            "Pre-history FText namespace/key gate is not enumerated; nested legacy values "
            "require a caller-supplied gate",
            start));
    } else {
        const std::span<const std::uint8_t> remaining(reader.data() + reader.position(),
                                                      static_cast<std::size_t>(reader.remaining()));
        BinaryReader probe(remaining, reader.byte_swapped());
        const ValueResult<FString> source = probe.read_fstring(ParseLimits{});
        if (!source)
            return std::unexpected(normalized(source.error()));
        if (probe.at_end()) {
            has_namespace_key = false;
        } else {
            const ValueResult<FString> name_space = probe.read_fstring(ParseLimits{});
            if (!name_space)
                return std::unexpected(malformed("Pre-history FText namespace string is malformed",
                                                 start));
            const ValueResult<FString> key = probe.read_fstring(ParseLimits{});
            if (!key)
                return std::unexpected(malformed("Pre-history FText key string is malformed",
                                                 start));
            if (!probe.at_end())
                return std::unexpected(malformed(
                    "Pre-history FText has trailing bytes after namespace and key", start));
            has_namespace_key = true;
        }
    }
    const ValueResult<std::uint32_t> created =
        state.create_node(parent, LU_VALUE_TEXT, role, 0);
    if (!created)
        return std::unexpected(created.error());
    const std::uint32_t root = *created;
    state.doc.nodes[root].text_flags = 0U;
    state.doc.nodes[root].has_text_history = false;
    const Status type_text = state.set_type_text(root, "TextProperty");
    if (!type_text)
        return std::unexpected(type_text.error());
    const ValueResult<std::uint32_t> source = decode_typed_field(
        state, reader, base_offset, root, LU_VALUE_ROLE_TEXT_FIELD,
        "SourceStringToImplantIntoHistory", leaf_type("StrProperty"), 0, gates);
    if (!source)
        return std::unexpected(source.error());
    if (has_namespace_key) {
        const ValueResult<std::uint32_t> name_space = decode_typed_field(
            state, reader, base_offset, root, LU_VALUE_ROLE_TEXT_FIELD, "Namespace",
            leaf_type("StrProperty"), 0, gates);
        if (!name_space)
            return std::unexpected(name_space.error());
        const ValueResult<std::uint32_t> key = decode_typed_field(
            state, reader, base_offset, root, LU_VALUE_ROLE_TEXT_FIELD, "Key",
            leaf_type("StrProperty"), 0, gates);
        if (!key)
            return std::unexpected(key.error());
    }
    state.doc.nodes[root].value_offset = start;
    state.doc.nodes[root].value_size = base_offset + reader.position() - start;
    return root;
}

} // namespace libuasset::ftext_detail
