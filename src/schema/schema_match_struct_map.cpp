// SPDX-License-Identifier: MPL-2.0

#include "schema/schema_match_struct_map.h"

#include <cstddef>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "core/parse_limits.h"
#include "schema/schema_list.h"

namespace libuasset::schema_match_detail {
namespace {

constexpr std::size_t GGuidBytes = 16U;
constexpr const char* GMapSection = "schema-match";
constexpr std::uint32_t GMaxStructMapEntries = 4096U;

/** Builds one invalid-argument failure in the schema-match section. */
Status invalid_entry(const char* message) {
    return std::unexpected(make_error(ErrorCategory::invalid_argument, message, GMapSection));
}

/** Returns true when a GUID byte range is nonzero. */
bool guid_is_nonzero(const std::uint8_t* guid) noexcept {
    for (std::size_t index = 0U; index < GGuidBytes; ++index) {
        if (guid[index] != 0U) {
            return true;
        }
    }
    return false;
}

/** Folds one ASCII letter for case-insensitive mapping keys. */
char fold_ascii_byte(char byte) noexcept {
    return byte >= 'A' && byte <= 'Z' ? static_cast<char>(byte + ('a' - 'A')) : byte;
}

/** Renders one modern type tree path node as Name(Outer1,Outer2,...). */
std::string render_type_path(const Package& package, const TypeNameNode& node) {
    std::string result =
        node.name_text.empty() ? resolve_name_text(package, node.name) : node.name_text;
    if (node.children.empty()) {
        return result;
    }
    result.push_back('(');
    for (std::size_t index = 0U; index < node.children.size(); ++index) {
        if (index != 0U) {
            result.push_back(',');
        }
        result += render_type_path(package, node.children[index]);
    }
    result.push_back(')');
    return result;
}

/** Returns true when legacy GUID bytes are nonzero. */
bool legacy_guid_is_nonzero(const std::uint8_t (&guid)[GGuidBytes]) noexcept {
    for (std::size_t index = 0U; index < GGuidBytes; ++index) {
        if (guid[index] != 0U) {
            return true;
        }
    }
    return false;
}

/** Checks whether one folded mapping target matches the expected schema identity. */
bool folded_target_matches(const ExpectedStructIdentity& expected, const std::string& target) {
    return !target.empty() && (target == expected.folded_path || target == expected.folded_leaf);
}

/** Marks one mapping flag when a target exists and matches expected identity. */
void mark_expected_mapping(const std::unordered_map<std::string, std::string>& targets,
                           const std::string& key, const ExpectedStructIdentity& expected,
                           std::uint32_t flag, std::uint32_t& flags) {
    const std::unordered_map<std::string, std::string>::const_iterator found = targets.find(key);
    if (found != targets.end() && folded_target_matches(expected, found->second)) {
        flags |= flag;
    }
}

/** Inserts one selector target, rejecting conflicting duplicate selectors. */
bool insert_target(std::unordered_map<std::string, std::string>& targets, std::string key,
                   std::string expected) {
    const std::unordered_map<std::string, std::string>::iterator found = targets.find(key);
    if (found != targets.end()) {
        return found->second == expected;
    }
    targets.emplace(std::move(key), std::move(expected));
    return true;
}

} // namespace

std::string fold_ascii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const char byte : text) {
        result.push_back(fold_ascii_byte(byte));
    }
    return result;
}

std::string resolve_name_text(const Package& package, const NameRef& reference) {
    const ValueResult<std::string> text = resolve_name_ref(package, reference);
    return text ? *text : std::string();
}

void copy_guid(const Guid& guid, std::uint8_t (&out)[GGuidBytes]) noexcept {
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0U; word < 4U; ++word) {
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>(
                (words[word] >> (8U * static_cast<unsigned>(byte))) & 0xFFU);
        }
    }
}

StoredStructIdentity extract_struct_identity_from_node(const Package& package,
                                                       const TypeNameNode& struct_node) {
    StoredStructIdentity result;
    const std::vector<TypeNameNode>& children = struct_node.children;
    if (children.empty() || children.size() > 2U) {
        return result;
    }
    const TypeNameNode& path_node = children[0];
    result.present = true;
    result.name = path_node.name;
    result.leaf = path_node.name_text.empty() ? resolve_name_text(package, path_node.name)
                                              : path_node.name_text;
    result.rendered = render_type_path(package, path_node);
    result.folded_leaf = fold_ascii(result.leaf);
    result.folded_rendered = fold_ascii(result.rendered);
    if (children.size() == 2U) {
        const TypeNameNode& guid_node = children[1];
        result.modern_guid = guid_node.name_text.empty()
                                 ? resolve_name_text(package, guid_node.name)
                                 : guid_node.name_text;
        if (!result.modern_guid.empty()) {
            result.has_modern_guid = true;
            result.modern_guid_name = guid_node.name;
            result.folded_modern_guid = fold_ascii(result.modern_guid);
        }
    }
    return result;
}

StoredStructIdentity extract_stored_struct_identity(const Package& package,
                                                    const TaggedPropertyTag& tag) {
    StoredStructIdentity result;
    if (tag.root_type_name != "StructProperty") {
        return result;
    }
    if (tag.modern) {
        if (tag.type_tree.empty()) {
            return result;
        }
        return extract_struct_identity_from_node(package, tag.type_tree.front());
    }
    if (tag.has_legacy_struct_name) {
        result.present = true;
        result.name = tag.legacy_struct_name;
        result.leaf = resolve_name_text(package, tag.legacy_struct_name);
        result.rendered = result.leaf;
        result.folded_leaf = fold_ascii(result.leaf);
        result.folded_rendered = result.folded_leaf;
        if (tag.has_legacy_struct_guid) {
            result.has_legacy_guid = true;
            copy_guid(tag.legacy_struct_guid, result.legacy_guid);
        }
    }
    return result;
}

ExpectedStructIdentity expected_struct_identity(const Package& package,
                                                std::span<const SchemaNodeRecord> nodes,
                                                std::uint32_t node_index) {
    ExpectedStructIdentity result;
    if (node_index >= nodes.size()) {
        return result;
    }
    const SchemaNodeRecord& record = nodes[node_index];
    if (!record.info.has_object_ref || record.info.object_ref == 0) {
        return result;
    }
    const ValueResult<std::string> path = resolve_object_path(package, record.info.object_ref, {});
    if (!path || path->empty()) {
        return result;
    }
    result.path = *path;
    const std::size_t separator = result.path.find_last_of(".:");
    result.leaf = separator == std::string::npos ? result.path : result.path.substr(separator + 1U);
    result.present = !result.leaf.empty();
    if (!result.present) {
        result.path.clear();
        return result;
    }
    result.folded_path = fold_ascii(result.path);
    result.folded_leaf = fold_ascii(result.leaf);
    return result;
}

bool StructMapIndex::add(std::uint32_t kind, std::string_view stored_text,
                         std::string_view expected_path, const std::uint8_t* legacy_guid) {
    std::string folded_expected = fold_ascii(expected_path);
    if (kind == GSchemaStructMapPath) {
        return insert_target(path_targets_, fold_ascii(stored_text), std::move(folded_expected));
    }
    if (kind == GSchemaStructMapModernGuid) {
        return insert_target(modern_guid_targets_, fold_ascii(stored_text),
                             std::move(folded_expected));
    }
    if (kind == GSchemaStructMapLegacyGuid && legacy_guid != nullptr) {
        std::string key(reinterpret_cast<const char*>(legacy_guid), GGuidBytes);
        return insert_target(legacy_guid_targets_, std::move(key), std::move(folded_expected));
    }
    return false;
}

bool StructMapIndex::add_expected_guid(std::string_view expected_path, std::string_view modern_guid,
                                       const std::uint8_t* legacy_guid) {
    const std::string folded_expected = fold_ascii(expected_path);
    bool added = true;
    if (!modern_guid.empty()) {
        added = insert_target(expected_modern_guid_targets_, fold_ascii(modern_guid),
                              folded_expected) &&
                added;
    }
    if (legacy_guid != nullptr) {
        const std::string key(reinterpret_cast<const char*>(legacy_guid), GGuidBytes);
        added = insert_target(expected_legacy_guid_targets_, key, folded_expected) && added;
    }
    return added;
}

bool StructMapIndex::targets_consistent(const StoredStructIdentity& stored) const {
    if (!stored.present) {
        return true;
    }
    bool has_target = false;
    std::string target;
    auto consider = [&](const std::string& candidate) -> bool {
        if (candidate.empty()) {
            return true;
        }
        if (!has_target) {
            target = candidate;
            has_target = true;
            return true;
        }
        return target == candidate;
    };
    std::unordered_map<std::string, std::string>::const_iterator found =
        path_targets_.find(stored.folded_leaf);
    if (found != path_targets_.end() && !consider(found->second)) {
        return false;
    }
    if (stored.folded_rendered != stored.folded_leaf) {
        found = path_targets_.find(stored.folded_rendered);
        if (found != path_targets_.end() && !consider(found->second)) {
            return false;
        }
    }
    if (stored.has_modern_guid) {
        found = modern_guid_targets_.find(stored.folded_modern_guid);
        if (found != modern_guid_targets_.end() && !consider(found->second)) {
            return false;
        }
        found = expected_modern_guid_targets_.find(stored.folded_modern_guid);
        if (found != expected_modern_guid_targets_.end() && !consider(found->second)) {
            return false;
        }
    }
    if (stored.has_legacy_guid && legacy_guid_is_nonzero(stored.legacy_guid)) {
        const std::string key(reinterpret_cast<const char*>(stored.legacy_guid), GGuidBytes);
        found = legacy_guid_targets_.find(key);
        if (found != legacy_guid_targets_.end() && !consider(found->second)) {
            return false;
        }
        found = expected_legacy_guid_targets_.find(key);
        if (found != expected_legacy_guid_targets_.end() && !consider(found->second)) {
            return false;
        }
    }
    return true;
}

std::uint32_t StructMapIndex::mapping_flags(const StoredStructIdentity& stored,
                                            const ExpectedStructIdentity& expected) const {
    if (!stored.present || !expected.present) {
        return 0U;
    }
    std::uint32_t flags = 0U;
    mark_expected_mapping(path_targets_, stored.folded_leaf, expected, GSchemaMatchStructPath,
                          flags);
    if (stored.folded_rendered != stored.folded_leaf) {
        mark_expected_mapping(path_targets_, stored.folded_rendered, expected,
                              GSchemaMatchStructPath, flags);
    }
    if (stored.has_modern_guid) {
        mark_expected_mapping(modern_guid_targets_, stored.folded_modern_guid, expected,
                              GSchemaMatchStructGuid, flags);
        mark_expected_mapping(expected_modern_guid_targets_, stored.folded_modern_guid, expected,
                              GSchemaMatchStructExpectedGuid, flags);
    }
    if (stored.has_legacy_guid && legacy_guid_is_nonzero(stored.legacy_guid)) {
        const std::string key(reinterpret_cast<const char*>(stored.legacy_guid), GGuidBytes);
        mark_expected_mapping(legacy_guid_targets_, key, expected, GSchemaMatchStructGuid, flags);
        mark_expected_mapping(expected_legacy_guid_targets_, key, expected,
                              GSchemaMatchStructExpectedGuid, flags);
    }
    return flags;
}

Status validate_struct_map_count(const void* entries, std::uint32_t count,
                                 const ParseLimits& limits) {
    if (count != 0U && entries == nullptr) {
        return invalid_entry("Struct map entries are required when count is nonzero");
    }
    const std::size_t max_entries =
        effective_max_entries(limits, static_cast<std::size_t>(GMaxStructMapEntries));
    if (count > max_entries) {
        return std::unexpected(
            bounded_limit_error(ErrorCategory::invalid_argument,
                                "Struct map entry count exceeds the configured entry limit",
                                GMapSection, 0U, "schema.struct_map", max_entries));
    }
    if (count > GMaxStructMapEntries) {
        return invalid_entry("Struct map entry count exceeds the supported limit");
    }
    return {};
}

Status validate_struct_map_entry_header(std::uint32_t struct_size, std::uint32_t expected_size,
                                        std::span<const std::uint8_t> reserved) {
    if (struct_size != expected_size) {
        return invalid_entry("Struct map entry size mismatch");
    }
    for (const std::uint8_t byte : reserved) {
        if (byte != 0U) {
            return invalid_entry("Struct map entry reserved padding must be zero");
        }
    }
    return {};
}

Status build_struct_map_index(const StructMapEntry* entries, std::uint32_t count,
                              const ParseLimits& limits, StructMapIndex& out) {
    const Status count_status = validate_struct_map_count(entries, count, limits);
    if (!count_status) {
        return count_status;
    }
    for (std::uint32_t index = 0U; index < count; ++index) {
        const StructMapEntry& entry = entries[index];
        const Status header_status = validate_struct_map_entry_header(
            entry.struct_size, static_cast<std::uint32_t>(sizeof(entry)),
            std::span<const std::uint8_t>(entry.reserved));
        if (!header_status) {
            return header_status;
        }
        if (entry.kind != GSchemaStructMapPath && entry.kind != GSchemaStructMapModernGuid &&
            entry.kind != GSchemaStructMapLegacyGuid &&
            entry.kind != GSchemaStructMapExpectedGuid) {
            return invalid_entry("Struct map entry kind is invalid");
        }
        if (entry.expected_path == nullptr || entry.expected_path[0] == '\0') {
            return invalid_entry("Struct map entry expected_path is required");
        }
        if (entry.kind == GSchemaStructMapExpectedGuid) {
            const bool has_modern =
                entry.expected_modern_guid != nullptr && entry.expected_modern_guid[0] != '\0';
            if (entry.expected_modern_guid != nullptr && !has_modern) {
                return invalid_entry("Expected modern GUID text must be nonempty");
            }
            const bool has_legacy = guid_is_nonzero(entry.expected_legacy_guid);
            if (!has_modern && !has_legacy) {
                return invalid_entry("Expected GUID entry requires a modern or legacy GUID");
            }
            const std::string_view modern =
                has_modern ? std::string_view(entry.expected_modern_guid) : std::string_view();
            if (!out.add_expected_guid(entry.expected_path, modern,
                                       has_legacy ? entry.expected_legacy_guid : nullptr)) {
                return invalid_entry("Expected GUID entries are ambiguous for one selector");
            }
            continue;
        }
        const bool text_kind =
            entry.kind == GSchemaStructMapPath || entry.kind == GSchemaStructMapModernGuid;
        if (text_kind && (entry.stored_text == nullptr || entry.stored_text[0] == '\0')) {
            return invalid_entry("Struct map entry stored_text is required");
        }
        if (!text_kind && !guid_is_nonzero(entry.stored_legacy_guid)) {
            return invalid_entry("Struct map legacy GUID must be nonzero");
        }
        const std::string_view stored_text =
            text_kind ? std::string_view(entry.stored_text) : std::string_view();
        if (!out.add(entry.kind, stored_text, entry.expected_path, entry.stored_legacy_guid)) {
            return invalid_entry("Struct map entries are ambiguous for one selector");
        }
    }
    return {};
}

} // namespace libuasset::schema_match_detail
