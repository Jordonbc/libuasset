// SPDX-License-Identifier: MPL-2.0

#include "blueprint/blueprint_objects_editor_tags.h"

#include <algorithm>
#include <set>
#include <string>
#include <utility>

#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"

namespace libuasset::blueprint_objects {
namespace {

constexpr const char* GSection = "blueprint";
constexpr std::int32_t GMaxEditorTagEntries = 65536;

/** Compares two entries by resolved key text (fallback to FName identity). */
bool entry_less(const EditorTagEntry& left, const EditorTagEntry& right) {
    if (left.name_text != right.name_text) {
        return left.name_text < right.name_text;
    }
    if (left.name.index != right.name.index) {
        return left.name.index < right.name.index;
    }
    return left.name.number < right.name.number;
}

/** True when two FName references identify the same key. */
bool same_name(const NameRef& left, const NameRef& right) {
    return left.index == right.index && left.number == right.number;
}

/** Builds the archive context carrying package parsing limits. */
SerializationContext editor_tag_context(const Package& package) {
    SerializationContext context;
    context.set_limits(package.limits);
    return context;
}

/** Transfers one FEditorTags map key in wire order. */
template <SerializationArchive Archive>
Status transfer_editor_tag_key(Archive& archive, const Package& package, EditorTagEntry& entry) {
    if constexpr (Archive::is_loading) {
        NameRef name{};
        if (!archive.name_ref(name)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "FEditorTags key is truncated", GSection,
                                              archive.position()));
        }
        const Status valid = package.names.validate_reference(name, package.limits);
        if (!valid) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "FEditorTags key FName is out of range", GSection,
                                              archive.position()));
        }
        const ValueResult<std::string> name_text = package.names.resolve_utf8(name);
        if (!name_text) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "FEditorTags key text is unavailable", GSection,
                                              archive.position()));
        }
        entry.name = name;
        entry.name_text = *name_text;
        return {};
    } else {
        return archive.name_ref(entry.name);
    }
}

/** Transfers one FEditorTags map value FString in wire order. */
template <SerializationArchive Archive>
Status transfer_editor_tag_value(Archive& archive, EditorTagEntry& entry) {
    if constexpr (Archive::is_loading) {
        FString value;
        if (!archive.fstring(value)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "FEditorTags value FString is malformed", GSection,
                                              archive.position()));
        }
        entry.value = value.to_utf8();
        return {};
    } else {
        const ValueResult<FString> text = FString::from_utf8(entry.value);
        if (!text) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "FEditorTags value is not valid UTF-8", GSection));
        }
        if (!archive.fstring(*text)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "FEditorTags value FString cannot be encoded",
                                              GSection));
        }
        return {};
    }
}

} // namespace

ValueResult<std::vector<EditorTagEntry>> decode_editor_tags(const Package& package,
                                                            std::span<const std::uint8_t> bytes,
                                                            bool swapped,
                                                            std::size_t& out_consumed) {
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, editor_tag_context(package));
    std::int32_t count = 0;
    const Status count_status = archive.i32(count);
    if (!count_status) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "FEditorTags count is truncated", GSection, 0U));
    }
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "FEditorTags count is negative", GSection));
    }
    const std::size_t max_entries = bounded_limit(effective_max_entries(package.limits),
                                                  static_cast<std::size_t>(GMaxEditorTagEntries));
    if (static_cast<std::uint32_t>(count) > max_entries) {
        return std::unexpected(
            bounded_limit_error(ErrorCategory::malformed_property,
                                "FEditorTags count exceeds the configured entry limit", GSection,
                                4U, "editor_tags", max_entries));
    }
    std::vector<EditorTagEntry> entries;
    entries.reserve(static_cast<std::size_t>(count));
    std::set<std::pair<std::int32_t, std::int32_t>> seen;
    for (std::int32_t index = 0; index < count; ++index) {
        EditorTagEntry entry;
        Status status = transfer_editor_tag_key(archive, package, entry);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = transfer_editor_tag_value(archive, entry);
        if (!status) {
            return std::unexpected(status.error());
        }
        const std::pair<std::int32_t, std::int32_t> identity{entry.name.index, entry.name.number};
        if (!seen.insert(identity).second) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "FEditorTags contains a duplicate map key", GSection,
                                              archive.position()));
        }
        entries.push_back(std::move(entry));
    }
    if (archive.remaining() != 0U) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "FEditorTags body has trailing bytes", GSection,
                                          archive.position()));
    }
    out_consumed = static_cast<std::size_t>(archive.position());
    // shortcut: FNameFastLess comparator is not specified in detail, approximate
    // with bytewise resolved-key text ordering; upgrade when exact FName order is specified.
    std::sort(entries.begin(), entries.end(), entry_less);
    return entries;
}

ValueResult<std::vector<std::uint8_t>>
encode_editor_tags(const Package& package, std::span<const EditorTagEntry> entries, bool swapped) {
    if (entries.size() > static_cast<std::size_t>(GMaxEditorTagEntries)) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "FEditorTags exceeds the 65536-entry cap", GSection));
    }
    std::vector<EditorTagEntry> sorted(entries.begin(), entries.end());
    for (EditorTagEntry& entry : sorted) {
        const Status valid = package.names.validate_reference(entry.name, package.limits);
        if (!valid) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "FEditorTags key FName is out of range", GSection));
        }
        if (entry.name_text.empty()) {
            const ValueResult<std::string> text = package.names.resolve_utf8(entry.name);
            if (!text) {
                return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                                  "FEditorTags key text is unavailable", GSection));
            }
            entry.name_text = *text;
        }
    }
    for (std::size_t left = 0; left < sorted.size(); ++left) {
        for (std::size_t right = left + 1U; right < sorted.size(); ++right) {
            if (same_name(sorted[left].name, sorted[right].name)) {
                return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                                  "FEditorTags contains a duplicate map key",
                                                  GSection));
            }
        }
    }
    for (std::size_t left = 0; left < sorted.size(); ++left) {
        for (std::size_t right = left + 1U; right < sorted.size(); ++right) {
            if (same_name(sorted[left].name, sorted[right].name)) {
                return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                                  "FEditorTags contains a duplicate map key",
                                                  GSection));
            }
        }
    }
    std::sort(sorted.begin(), sorted.end(), entry_less);
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, editor_tag_context(package));
    const Status count_status = archive.i32(static_cast<std::int32_t>(sorted.size()));
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    for (EditorTagEntry& entry : sorted) {
        Status status = transfer_editor_tag_key(archive, package, entry);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = transfer_editor_tag_value(archive, entry);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    return writer.take_bytes();
}

} // namespace libuasset::blueprint_objects
