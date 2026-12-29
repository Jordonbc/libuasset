// SPDX-License-Identifier: MPL-2.0

#include "package/package_sections.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <utility>

#include "format/section_util.h"
#include "format/serialization_archive.h"
#include "package/package_section_validation.h"
#include "package/package_sections_archive.h"

namespace libuasset {

namespace {

/** Minimum serialized size of one gatherable text entry. */
constexpr std::uint64_t GGatherableEntryMinSize = 16U;
/** Minimum serialized size of one gatherable source site context. */
constexpr std::uint64_t GGatherableContextMinSize = 24U;
/** Lower bound on the serialized size of one loc metadata entry. */
constexpr std::uint64_t GLocMetadataEntryMinSize = 12U;
/** Lower bound on the serialized size of one loc metadata array value. */
constexpr std::uint64_t GLocMetadataArrayValueMinSize = 8U;
/** Loc metadata value type tag for a boolean. */
constexpr std::int32_t GLocMetadataTypeBool = 1;
/** Loc metadata value type tag for a string. */
constexpr std::int32_t GLocMetadataTypeString = 2;
/** Loc metadata value type tag for an array. */
constexpr std::int32_t GLocMetadataTypeArray = 3;
/** Loc metadata value type tag for an object. */
constexpr std::int32_t GLocMetadataTypeObject = 4;

/** Tracks cumulative LocMetadata entries materialized during one section read. */
struct LocMetadataBudget {
    /** Entries consumed so far. */
    std::uint64_t used = 0U;
    /** Maximum entries allowed for the enclosing gatherable text section. */
    std::uint64_t limit = 0U;
};

/** Returns the remaining metadata entry budget. */
std::uint64_t metadata_budget_remaining(const LocMetadataBudget& budget) noexcept {
    return budget.limit >= budget.used ? budget.limit - budget.used : 0U;
}

/** Computes the bounded count ceiling clamped to the current metadata budget. */
std::size_t bounded_metadata_count(std::uint64_t max_entries, const LocMetadataBudget& budget) {
    const std::uint64_t remaining_budget = metadata_budget_remaining(budget);
    if (remaining_budget < max_entries) {
        max_entries = remaining_budget;
    }
    return max_entries > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())
               ? std::numeric_limits<std::size_t>::max()
               : static_cast<std::size_t>(max_entries);
}

template <SerializationArchive Archive, typename Object>
Status archive_loc_metadata_object(Archive& archive, Object& object, const ParseLimits& limits,
                                   std::size_t depth, LocMetadataBudget* budget);

/**
 * Transfers one loc metadata payload through one ordered type/payload layout.
 *
 * The type tag is read and validated on load and written before payload checks
 * on save. Array elements recurse with incremented depth and consume the load
 * metadata entry budget; object payloads recurse into the object record.
 *
 * @tparam Archive Shared archive type.
 * @tparam Payload Mutable or const payload-bearing entry/value type.
 * @param archive Shared archive.
 * @param payload Payload to transfer.
 * @param limits Parsing limits for load validation and counts.
 * @param depth Current nesting depth used by load validation.
 * @param budget Load metadata entry budget pointer.
 * @return Empty Status or the first error.
 */
template <SerializationArchive Archive, typename Payload>
Status archive_loc_metadata_payload(Archive& archive, Payload& payload, const ParseLimits& limits,
                                    std::size_t depth, LocMetadataBudget* budget) {
    if constexpr (Archive::is_loading) {
        const Status type_status = archive.i32(payload.type);
        if (!type_status) {
            return type_status;
        }
        const std::uint64_t type_offset = archive.position() - package_sections_archive::GInt32Size;
        const Status validation = validate_loc_metadata_value_type(payload.type, type_offset);
        if (!validation) {
            return validation;
        }
    } else {
        const Status type_status = archive.i32(payload.type);
        if (!type_status) {
            return type_status;
        }
    }
    if (payload.type == GLocMetadataTypeBool) {
        return archive.bool32(payload.bool_value);
    }
    if (payload.type == GLocMetadataTypeString) {
        return archive.fstring(payload.string_value);
    }
    if (payload.type == GLocMetadataTypeArray) {
        if constexpr (Archive::is_loading) {
            if (depth > effective_max_nesting_depth(limits)) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "Loc metadata array nesting too deep",
                                                  "loc-metadata", archive.position()));
            }
        }
        std::int32_t count = 0;
        if constexpr (Archive::is_loading) {
            const std::size_t bounded_max =
                bounded_metadata_count(limits.max_container_elements, *budget);
            const Status count_status = archive.bounded_count(count, GLocMetadataArrayValueMinSize,
                                                              bounded_max, "loc-metadata-array");
            if (!count_status) {
                return count_status;
            }
            budget->used += static_cast<std::uint64_t>(count);
            payload.array_values.resize(static_cast<std::size_t>(count));
        } else {
            if (payload.array_values.size() >
                static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
                return std::unexpected(
                    make_error(ErrorCategory::invalid_argument, "Loc metadata array too large"));
            }
            count = static_cast<std::int32_t>(payload.array_values.size());
            const Status count_status = archive.i32(count);
            if (!count_status) {
                return count_status;
            }
        }
        for (std::size_t child_index = 0; child_index < payload.array_values.size();
             ++child_index) {
            const Status child_status = archive_loc_metadata_payload(
                archive, payload.array_values[child_index], limits, depth + 1, budget);
            if (!child_status) {
                return child_status;
            }
        }
        return {};
    }
    if (payload.type == GLocMetadataTypeObject) {
        if constexpr (Archive::is_loading) {
            LocMetadataObject object;
            const Status object_status =
                archive_loc_metadata_object(archive, object, limits, depth, budget);
            if (!object_status) {
                return object_status;
            }
            payload.object_value = std::make_shared<LocMetadataObject>(std::move(object));
            return {};
        } else {
            if (!payload.object_value) {
                return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                                  "Loc metadata object value is null"));
            }
            return archive_loc_metadata_object(archive, *payload.object_value, limits, depth,
                                               budget);
        }
    }
    if constexpr (Archive::is_loading) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "LocMetadata type " + std::to_string(payload.type) + " was not handled",
                       "loc-metadata", archive.position()));
    } else {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "Loc metadata value has invalid type " + std::to_string(payload.type)));
    }
}

/**
 * Transfers one loc metadata object through one ordered entry layout.
 *
 * @tparam Archive Shared archive type.
 * @tparam Object Mutable or const loc metadata object type.
 * @param archive Shared archive.
 * @param object Object to transfer.
 * @param limits Parsing limits for load validation and counts.
 * @param depth Current nesting depth used by load validation.
 * @param budget Load metadata entry budget pointer.
 * @return Empty Status or the first error.
 */
template <SerializationArchive Archive, typename Object>
Status archive_loc_metadata_object(Archive& archive, Object& object, const ParseLimits& limits,
                                   std::size_t depth, LocMetadataBudget* budget) {
    if constexpr (Archive::is_loading) {
        if (depth > effective_max_nesting_depth(limits)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Loc metadata nesting exceeds configured limit",
                                              "loc-metadata", archive.position()));
        }
    }
    std::int32_t count = 0;
    if constexpr (Archive::is_loading) {
        const std::size_t bounded_max =
            bounded_metadata_count(limits.max_metadata_entries, *budget);
        const Status count_status =
            archive.bounded_count(count, GLocMetadataEntryMinSize, bounded_max, "loc-metadata");
        if (!count_status) {
            return count_status;
        }
        budget->used += static_cast<std::uint64_t>(count);
        object.entries.resize(static_cast<std::size_t>(count));
    } else {
        if (object.entries.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Loc metadata object too large"));
        }
        count = static_cast<std::int32_t>(object.entries.size());
        const Status count_status = archive.i32(count);
        if (!count_status) {
            return count_status;
        }
    }
    for (std::size_t entry_index = 0; entry_index < object.entries.size(); ++entry_index) {
        Status status = archive.fstring(object.entries[entry_index].key);
        if (!status) {
            return status;
        }
        status = archive_loc_metadata_payload(archive, object.entries[entry_index], limits,
                                              depth + 1, budget);
        if (!status) {
            return status;
        }
    }
    return {};
}

/**
 * Transfers one gatherable text source site context through a shared layout.
 *
 * @tparam Archive Shared archive type.
 * @tparam Context Mutable or const context type.
 * @param archive Shared archive.
 * @param context Context to transfer.
 * @param versions Version view controlling DevNotes presence.
 * @param limits Parsing limits.
 * @param filter_editor_only True when DevNotes fields are omitted.
 * @param budget Load metadata entry budget pointer.
 * @return Empty Status or the first error.
 */
template <SerializationArchive Archive, typename Context>
Status archive_text_source_site_context(Archive& archive, Context& context,
                                        const VersionView& versions, const ParseLimits& limits,
                                        bool filter_editor_only, LocMetadataBudget* budget) {
    Status status = archive.fstring(context.key_name);
    if (!status) {
        return status;
    }
    status = archive.fstring(context.site_description);
    if (!status) {
        return status;
    }
    status = archive.bool32(context.is_editor_only);
    if (!status) {
        return status;
    }
    status = archive.bool32(context.is_optional);
    if (!status) {
        return status;
    }
    if (versions.add_dev_notes_to_ftext() && !filter_editor_only) {
        if constexpr (Archive::is_loading) {
            context.has_dev_notes = true;
            status = archive.fstring(context.dev_notes);
        } else {
            status = archive.fstring(context.has_dev_notes ? context.dev_notes : FString::empty());
        }
        if (!status) {
            return status;
        }
    }
    status = archive_loc_metadata_object(archive, context.info_metadata, limits, 0U, budget);
    if (!status) {
        return status;
    }
    return archive_loc_metadata_object(archive, context.key_metadata, limits, 0U, budget);
}

/**
 * Transfers one gatherable text entry through a shared load/save layout.
 *
 * @tparam Archive Shared archive type.
 * @tparam Entry Mutable or const gatherable entry type.
 * @param archive Shared archive.
 * @param entry Entry to transfer.
 * @param versions Version view controlling DevNotes presence.
 * @param limits Parsing limits.
 * @param filter_editor_only True when DevNotes fields are omitted.
 * @param budget Load metadata entry budget pointer.
 * @return Empty Status or the first error.
 */
template <SerializationArchive Archive, typename Entry>
Status archive_gatherable_text_entry(Archive& archive, Entry& entry, const VersionView& versions,
                                     const ParseLimits& limits, bool filter_editor_only,
                                     LocMetadataBudget* budget) {
    Status status = archive.fstring(entry.namespace_name);
    if (!status) {
        return status;
    }
    status = archive.fstring(entry.source_string);
    if (!status) {
        return status;
    }
    status = archive_loc_metadata_object(archive, entry.source_metadata, limits, 0U, budget);
    if (!status) {
        return status;
    }
    std::int32_t context_count = 0;
    status = package_sections_archive::serialize_collection_count(
        archive, context_count, GGatherableContextMinSize, limits.max_section_entries,
        "gatherable-text", entry.contexts.size(), "Gatherable text contexts too large");
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        entry.contexts.resize(static_cast<std::size_t>(context_count));
    }
    for (std::size_t context_index = 0; context_index < entry.contexts.size(); ++context_index) {
        status = archive_text_source_site_context(archive, entry.contexts[context_index], versions,
                                                  limits, filter_editor_only, budget);
        if (!status) {
            return status;
        }
    }
    return {};
}

} // namespace

Status GatherableTextSection::read(BinaryReader& reader, std::int32_t count,
                                   std::int32_t section_offset, const VersionView& versions,
                                   std::uint64_t header_limit, const ParseLimits& limits,
                                   Diagnostics& diagnostics, bool filter_editor_only) {
    GatherableTextSection parsed;
    parsed.present = section_offset != 0 || count != 0;
    parsed.offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    parsed.end_offset = parsed.offset;
    (void)diagnostics;
    const Status count_status = validate_section_count_limit(
        count, limits.max_section_entries, "gatherable-text", "GatherableTextDataCount");
    if (!count_status) {
        return count_status;
    }
    const Status offset_status = validate_section_field_offset(
        section_offset, header_limit, "gatherable-text", "GatherableTextDataOffset");
    if (!offset_status) {
        return offset_status;
    }
    if (count == 0) {
        *this = std::move(parsed);
        return {};
    }
    if (section_offset <= 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Nonzero gatherable text count has zero offset",
                                          "gatherable-text"));
    }
    BinaryReader section_reader;
    const Status reader_status =
        make_header_reader(reader, static_cast<std::uint64_t>(section_offset), header_limit,
                           "gatherable-text", package_sections_archive::GInt32Size, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    if (static_cast<std::uint64_t>(count) > section_reader.remaining() / GGatherableEntryMinSize) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Gatherable text entry count exceeds remaining input",
                                          "gatherable-text", section_reader.position()));
    }
    LocMetadataBudget metadata_budget{0U, limits.max_metadata_entries};
    LoadArchive archive(section_reader, SerializationContext(versions, limits, nullptr));
    parsed.entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        GatherableTextData entry;
        const Status entry_status = archive_gatherable_text_entry(
            archive, entry, versions, limits, filter_editor_only, &metadata_budget);
        if (!entry_status) {
            return entry_status;
        }
        parsed.entries.push_back(std::move(entry));
    }
    parsed.end_offset = static_cast<std::uint64_t>(section_offset) + archive.position();
    *this = std::move(parsed);
    return {};
}

Status GatherableTextSection::write(BinaryWriter& writer, const VersionView& versions,
                                    bool filter_editor_only) const {
    SaveArchive archive(writer, SerializationContext(versions));
    const ParseLimits limits = archive.limits();
    for (const GatherableTextData& entry : entries) {
        const Status status = archive_gatherable_text_entry(archive, entry, versions, limits,
                                                            filter_editor_only, nullptr);
        if (!status) {
            return status;
        }
    }
    return {};
}

} // namespace libuasset
