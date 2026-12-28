// SPDX-License-Identifier: MPL-2.0

#include "package/package_sections.h"

#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "format/section_parse_util.h"
#include "format/section_util.h"
#include "package/package_section_validation.h"

namespace libuasset {

namespace {

/** Serialized size of a 32-bit field. */
constexpr std::uint64_t GInt32Size = 4U;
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

Status write_loc_metadata_value(BinaryWriter& writer, const LocMetadataValue& value);

Status write_loc_metadata_object(BinaryWriter& writer, const LocMetadataObject& object) {
    if (object.entries.size() >
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Loc metadata object too large"));
    }
    writer.write_i32(static_cast<std::int32_t>(object.entries.size()));
    for (const LocMetadataObject::Entry& entry : object.entries) {
        Status status = writer.write_fstring(entry.key);
        if (!status) {
            return status;
        }
        writer.write_i32(entry.type);
        if (entry.type == GLocMetadataTypeBool) {
            writer.write_bool32(entry.bool_value);
        } else if (entry.type == GLocMetadataTypeString) {
            status = writer.write_fstring(entry.string_value);
            if (!status) {
                return status;
            }
        } else if (entry.type == GLocMetadataTypeArray) {
            if (entry.array_values.size() >
                static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
                return std::unexpected(
                    make_error(ErrorCategory::invalid_argument, "Loc metadata array too large"));
            }
            writer.write_i32(static_cast<std::int32_t>(entry.array_values.size()));
            for (const LocMetadataValue& child : entry.array_values) {
                status = write_loc_metadata_value(writer, child);
                if (!status) {
                    return status;
                }
            }
        } else if (entry.type == GLocMetadataTypeObject) {
            if (!entry.object_value) {
                return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                                  "Loc metadata object value is null"));
            }
            status = write_loc_metadata_object(writer, *entry.object_value);
            if (!status) {
                return status;
            }
        } else {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument,
                           "Loc metadata value has invalid type " + std::to_string(entry.type)));
        }
    }
    return {};
}

Status write_loc_metadata_value(BinaryWriter& writer, const LocMetadataValue& value) {
    writer.write_i32(value.type);
    if (value.type == GLocMetadataTypeBool) {
        writer.write_bool32(value.bool_value);
        return {};
    }
    if (value.type == GLocMetadataTypeString) {
        return writer.write_fstring(value.string_value);
    }
    if (value.type == GLocMetadataTypeArray) {
        if (value.array_values.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Loc metadata array too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(value.array_values.size()));
        for (const LocMetadataValue& child : value.array_values) {
            const Status status = write_loc_metadata_value(writer, child);
            if (!status) {
                return status;
            }
        }
        return {};
    }
    if (value.type == GLocMetadataTypeObject) {
        if (!value.object_value) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Loc metadata object value is null"));
        }
        return write_loc_metadata_object(writer, *value.object_value);
    }
    return std::unexpected(
        make_error(ErrorCategory::invalid_argument,
                   "Loc metadata value has invalid type " + std::to_string(value.type)));
}

ValueResult<LocMetadataValue>
parse_loc_metadata_value_payload(BinaryReader& reader, std::int32_t type, const ParseLimits& limits,
                                 std::size_t depth, LocMetadataBudget& budget);

ValueResult<LocMetadataObject> parse_loc_metadata_object(BinaryReader& reader,
                                                         const ParseLimits& limits,
                                                         std::size_t depth,
                                                         LocMetadataBudget& budget) {
    if (depth > effective_max_nesting_depth(limits)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Loc metadata nesting exceeds configured limit",
                                          "loc-metadata", reader.position()));
    }
    std::int32_t count = 0;
    std::uint64_t max_entries = limits.max_metadata_entries;
    const std::uint64_t remaining_budget = metadata_budget_remaining(budget);
    if (remaining_budget < max_entries) {
        max_entries = remaining_budget;
    }
    const std::size_t bounded_max =
        max_entries > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())
            ? std::numeric_limits<std::size_t>::max()
            : static_cast<std::size_t>(max_entries);
    const Status count_status = read_bounded_collection_count(
        reader, count, GLocMetadataEntryMinSize, bounded_max, "loc-metadata");
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    budget.used += static_cast<std::uint64_t>(count);
    LocMetadataObject object;
    object.entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        LocMetadataObject::Entry entry;
        ValueResult<FString> key = reader.read_fstring(limits);
        if (!key) {
            return std::unexpected(key.error());
        }
        entry.key = std::move(*key);
        Status status = reader.read_i32(entry.type);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<LocMetadataValue> value =
            parse_loc_metadata_value_payload(reader, entry.type, limits, depth + 1, budget);
        if (!value) {
            return std::unexpected(value.error());
        }
        entry.bool_value = value->bool_value;
        entry.string_value = std::move(value->string_value);
        entry.array_values = std::move(value->array_values);
        entry.object_value = std::move(value->object_value);
        object.entries.push_back(std::move(entry));
    }
    return object;
}

ValueResult<LocMetadataValue>
parse_loc_metadata_value_payload(BinaryReader& reader, std::int32_t type, const ParseLimits& limits,
                                 std::size_t depth, LocMetadataBudget& budget) {
    const std::uint64_t type_offset = reader.position() - GInt32Size;
    const Status type_status = validate_loc_metadata_value_type(type, type_offset);
    if (!type_status) {
        return std::unexpected(type_status.error());
    }
    LocMetadataValue value;
    value.type = type;
    if (type == GLocMetadataTypeBool) {
        const Status status = reader.read_bool32(value.bool_value);
        if (!status) {
            return std::unexpected(status.error());
        }
        return value;
    }
    if (type == GLocMetadataTypeString) {
        ValueResult<FString> text = reader.read_fstring(limits);
        if (!text) {
            return std::unexpected(text.error());
        }
        value.string_value = std::move(*text);
        return value;
    }
    if (type == GLocMetadataTypeArray) {
        if (depth > effective_max_nesting_depth(limits)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Loc metadata array nesting too deep", "loc-metadata",
                                              reader.position()));
        }
        std::int32_t count = 0;
        std::uint64_t max_entries = limits.max_container_elements;
        const std::uint64_t remaining_budget = metadata_budget_remaining(budget);
        if (remaining_budget < max_entries) {
            max_entries = remaining_budget;
        }
        const std::size_t bounded_max =
            max_entries > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())
                ? std::numeric_limits<std::size_t>::max()
                : static_cast<std::size_t>(max_entries);
        const Status status = read_bounded_collection_count(
            reader, count, GLocMetadataArrayValueMinSize, bounded_max, "loc-metadata-array");
        if (!status) {
            return std::unexpected(status.error());
        }
        budget.used += static_cast<std::uint64_t>(count);
        value.array_values.reserve(static_cast<std::size_t>(count));
        for (std::int32_t index = 0; index < count; ++index) {
            std::int32_t child_type = 0;
            const Status type_status = reader.read_i32(child_type);
            if (!type_status) {
                return std::unexpected(type_status.error());
            }
            ValueResult<LocMetadataValue> child =
                parse_loc_metadata_value_payload(reader, child_type, limits, depth + 1, budget);
            if (!child) {
                return std::unexpected(child.error());
            }
            value.array_values.push_back(std::move(*child));
        }
        return value;
    }
    if (type == GLocMetadataTypeObject) {
        ValueResult<LocMetadataObject> object =
            parse_loc_metadata_object(reader, limits, depth, budget);
        if (!object) {
            return std::unexpected(object.error());
        }
        value.object_value = std::make_shared<LocMetadataObject>(std::move(*object));
        return value;
    }
    return std::unexpected(
        make_error(ErrorCategory::malformed_structure,
                   "LocMetadata type " + std::to_string(type) + " was not handled", "loc-metadata",
                   reader.position()));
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
                           "gatherable-text", GInt32Size, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    if (static_cast<std::uint64_t>(count) > section_reader.remaining() / GGatherableEntryMinSize) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Gatherable text entry count exceeds remaining input",
                                          "gatherable-text", section_reader.position()));
    }
    LocMetadataBudget metadata_budget{0U, limits.max_metadata_entries};
    parsed.entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        GatherableTextData entry;
        ValueResult<FString> ns = section_reader.read_fstring(limits);
        if (!ns) {
            return std::unexpected(ns.error());
        }
        entry.namespace_name = std::move(*ns);
        ValueResult<FString> source = section_reader.read_fstring(limits);
        if (!source) {
            return std::unexpected(source.error());
        }
        entry.source_string = std::move(*source);
        ValueResult<LocMetadataObject> source_metadata =
            parse_loc_metadata_object(section_reader, limits, 0, metadata_budget);
        if (!source_metadata) {
            return std::unexpected(source_metadata.error());
        }
        entry.source_metadata = std::move(*source_metadata);
        std::int32_t context_count = 0;
        Status status =
            read_bounded_collection_count(section_reader, context_count, GGatherableContextMinSize,
                                          limits.max_section_entries, "gatherable-text");
        if (!status) {
            return status;
        }
        entry.contexts.reserve(static_cast<std::size_t>(context_count));
        for (std::int32_t context_index = 0; context_index < context_count; ++context_index) {
            TextSourceSiteContext context;
            ValueResult<FString> key_name = section_reader.read_fstring(limits);
            if (!key_name) {
                return std::unexpected(key_name.error());
            }
            context.key_name = std::move(*key_name);
            ValueResult<FString> site_description = section_reader.read_fstring(limits);
            if (!site_description) {
                return std::unexpected(site_description.error());
            }
            context.site_description = std::move(*site_description);
            status = section_reader.read_bool32(context.is_editor_only);
            if (!status) {
                return status;
            }
            status = section_reader.read_bool32(context.is_optional);
            if (!status) {
                return status;
            }
            if (versions.add_dev_notes_to_ftext() && !filter_editor_only) {
                context.has_dev_notes = true;
                ValueResult<FString> dev_notes = section_reader.read_fstring(limits);
                if (!dev_notes) {
                    return std::unexpected(dev_notes.error());
                }
                context.dev_notes = std::move(*dev_notes);
            }
            ValueResult<LocMetadataObject> info_metadata =
                parse_loc_metadata_object(section_reader, limits, 0, metadata_budget);
            if (!info_metadata) {
                return std::unexpected(info_metadata.error());
            }
            context.info_metadata = std::move(*info_metadata);
            ValueResult<LocMetadataObject> key_metadata =
                parse_loc_metadata_object(section_reader, limits, 0, metadata_budget);
            if (!key_metadata) {
                return std::unexpected(key_metadata.error());
            }
            context.key_metadata = std::move(*key_metadata);
            entry.contexts.push_back(std::move(context));
        }
        parsed.entries.push_back(std::move(entry));
    }
    parsed.end_offset = static_cast<std::uint64_t>(section_offset) + section_reader.position();
    *this = std::move(parsed);
    return {};
}

Status GatherableTextSection::write(BinaryWriter& writer, const VersionView& versions,
                                    bool filter_editor_only) const {
    for (const GatherableTextData& entry : entries) {
        Status status = writer.write_fstring(entry.namespace_name);
        if (!status) {
            return status;
        }
        status = writer.write_fstring(entry.source_string);
        if (!status) {
            return status;
        }
        status = write_loc_metadata_object(writer, entry.source_metadata);
        if (!status) {
            return status;
        }
        if (entry.contexts.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Gatherable text contexts too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(entry.contexts.size()));
        for (const TextSourceSiteContext& context : entry.contexts) {
            status = writer.write_fstring(context.key_name);
            if (!status) {
                return status;
            }
            status = writer.write_fstring(context.site_description);
            if (!status) {
                return status;
            }
            writer.write_bool32(context.is_editor_only);
            writer.write_bool32(context.is_optional);
            if (versions.add_dev_notes_to_ftext() && !filter_editor_only) {
                status = writer.write_fstring(context.has_dev_notes ? context.dev_notes
                                                                    : FString::empty());
                if (!status) {
                    return status;
                }
            }
            status = write_loc_metadata_object(writer, context.info_metadata);
            if (!status) {
                return status;
            }
            status = write_loc_metadata_object(writer, context.key_metadata);
            if (!status) {
                return status;
            }
        }
    }
    return {};
}

} // namespace libuasset
