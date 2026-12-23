#include "package_sections.h"

#include <limits>
#include <memory>
#include <string_view>
#include <utility>

#include "package_section_validation.h"
#include "section_parse_util.h"
#include "section_util.h"

namespace libuasset {

namespace {

/** Serialized size of a 32-bit field. */
constexpr std::uint64_t kInt32Size = 4U;
/** Serialized size of a name reference (package index and name index). */
constexpr std::uint64_t kNameRefSize = 8U;
/** Serialized size of the metadata section's two count fields. */
constexpr std::uint64_t kMetadataHeaderSize = 8U;
/** Minimum serialized size of one searchable-name map entry. */
constexpr std::uint64_t kSearchableNameEntryMinSize = 8U;
/** Minimum serialized size of one metadata object entry. */
constexpr std::uint64_t kMetadataObjectEntryMinSize = 8U;
/** Minimum serialized size of one metadata root entry. */
constexpr std::uint64_t kMetadataRootEntryMinSize = 12U;
/** Minimum serialized size of one metadata tag pair. */
constexpr std::uint64_t kMetadataTagMinSize = 12U;
/** Minimum serialized size of one gatherable text entry. */
constexpr std::uint64_t kGatherableEntryMinSize = 16U;
/** Minimum serialized size of one gatherable source site context. */
constexpr std::uint64_t kGatherableContextMinSize = 24U;
/** Lower bound on the serialized size of one loc metadata entry. */
constexpr std::uint64_t kLocMetadataEntryMinSize = 12U;
/** Lower bound on the serialized size of one loc metadata array value. */
constexpr std::uint64_t kLocMetadataArrayValueMinSize = 8U;
/** Loc metadata value type tag for a boolean. */
constexpr std::int32_t kLocMetadataTypeBool = 1;
/** Loc metadata value type tag for a string. */
constexpr std::int32_t kLocMetadataTypeString = 2;
/** Loc metadata value type tag for an array. */
constexpr std::int32_t kLocMetadataTypeArray = 3;
/** Loc metadata value type tag for an object. */
constexpr std::int32_t kLocMetadataTypeObject = 4;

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
    if (object.entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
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
        if (entry.type == kLocMetadataTypeBool) {
            writer.write_bool32(entry.bool_value);
        } else if (entry.type == kLocMetadataTypeString) {
            status = writer.write_fstring(entry.string_value);
            if (!status) {
                return status;
            }
        } else if (entry.type == kLocMetadataTypeArray) {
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
        } else if (entry.type == kLocMetadataTypeObject) {
            if (!entry.object_value) {
                return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                                  "Loc metadata object value is null"));
            }
            status = write_loc_metadata_object(writer, *entry.object_value);
            if (!status) {
                return status;
            }
        } else {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Loc metadata value has invalid type " +
                                                  std::to_string(entry.type)));
        }
    }
    return {};
}

Status write_loc_metadata_value(BinaryWriter& writer, const LocMetadataValue& value) {
    writer.write_i32(value.type);
    if (value.type == kLocMetadataTypeBool) {
        writer.write_bool32(value.bool_value);
        return {};
    }
    if (value.type == kLocMetadataTypeString) {
        return writer.write_fstring(value.string_value);
    }
    if (value.type == kLocMetadataTypeArray) {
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
    if (value.type == kLocMetadataTypeObject) {
        if (!value.object_value) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Loc metadata object value is null"));
        }
        return write_loc_metadata_object(writer, *value.object_value);
    }
    return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                      "Loc metadata value has invalid type " +
                                          std::to_string(value.type)));
}

ValueResult<LocMetadataValue> parse_loc_metadata_value_payload(BinaryReader& reader,
                                                               std::int32_t type,
                                                               const ParseLimits& limits,
                                                               std::size_t depth,
                                                               LocMetadataBudget& budget);

ValueResult<LocMetadataObject> parse_loc_metadata_object(BinaryReader& reader,
                                                         const ParseLimits& limits,
                                                         std::size_t depth,
                                                         LocMetadataBudget& budget) {
    if (depth > limits.max_nesting_depth) {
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
        reader, count, kLocMetadataEntryMinSize, bounded_max, "loc-metadata");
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

ValueResult<LocMetadataValue> parse_loc_metadata_value_payload(BinaryReader& reader,
                                                               std::int32_t type,
                                                               const ParseLimits& limits,
                                                               std::size_t depth,
                                                               LocMetadataBudget& budget) {
    const std::uint64_t type_offset = reader.position() - kInt32Size;
    const Status type_status = validate_loc_metadata_value_type(type, type_offset);
    if (!type_status) {
        return std::unexpected(type_status.error());
    }
    LocMetadataValue value;
    value.type = type;
    if (type == kLocMetadataTypeBool) {
        const Status status = reader.read_bool32(value.bool_value);
        if (!status) {
            return std::unexpected(status.error());
        }
        return value;
    }
    if (type == kLocMetadataTypeString) {
        ValueResult<FString> text = reader.read_fstring(limits);
        if (!text) {
            return std::unexpected(text.error());
        }
        value.string_value = std::move(*text);
        return value;
    }
    if (type == kLocMetadataTypeArray) {
        if (depth > limits.max_nesting_depth) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Loc metadata array nesting too deep",
                                              "loc-metadata", reader.position()));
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
            reader, count, kLocMetadataArrayValueMinSize, bounded_max, "loc-metadata-array");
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
    if (type == kLocMetadataTypeObject) {
        ValueResult<LocMetadataObject> object =
            parse_loc_metadata_object(reader, limits, depth, budget);
        if (!object) {
            return std::unexpected(object.error());
        }
        value.object_value = std::make_shared<LocMetadataObject>(std::move(*object));
        return value;
    }
    return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                      "LocMetadata type " + std::to_string(type) +
                                          " was not handled",
                                      "loc-metadata", reader.position()));
}

} // namespace

Status SearchableNamesSection::read(BinaryReader& reader, std::uint64_t section_offset,
                                    std::int32_t export_count, std::int32_t import_count,
                                    const NameTable& names, std::uint64_t header_limit,
                                    const ParseLimits& limits, Diagnostics& diagnostics) {
    SearchableNamesSection parsed;
    parsed.present = section_offset != 0;
    parsed.offset = section_offset;
    parsed.end_offset = section_offset;
    (void)diagnostics;
    if (!parsed.present) {
        *this = std::move(parsed);
        return {};
    }
    const Status offset_status = validate_section_unsigned_field_offset(
        section_offset, header_limit, "searchable-names", "SearchableNamesOffset");
    if (!offset_status) {
        return offset_status;
    }
    Status count_status = validate_nonnegative_section_count(
        export_count, "searchable-names", "ExportCount");
    if (!count_status) {
        return count_status;
    }
    count_status = validate_nonnegative_section_count(
        import_count, "searchable-names", "ImportCount");
    if (!count_status) {
        return count_status;
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, section_offset, header_limit, "searchable-names", kInt32Size, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::int32_t map_count = 0;
    Status status = read_bounded_collection_count(
        section_reader, map_count, kSearchableNameEntryMinSize, limits.max_section_entries,
        "searchable-names");
    if (!status) {
        return status;
    }
    parsed.entries.reserve(static_cast<std::size_t>(map_count));
    for (std::int32_t index = 0; index < map_count; ++index) {
        SearchableNameEntry entry;
        status = section_reader.read_i32(entry.package_index);
        if (!status) {
            return status;
        }
        status = validate_package_index(entry.package_index, export_count, import_count,
                                        "searchable-names key",
                                        section_reader.position() - kInt32Size);
        if (!status) {
            return status;
        }
        std::int32_t name_count = 0;
        status = read_bounded_collection_count(
            section_reader, name_count, kNameRefSize, limits.max_section_entries,
            "searchable-names");
        if (!status) {
            return status;
        }
        entry.names.resize(static_cast<std::size_t>(name_count));
        for (NameRef& name : entry.names) {
            status = section_reader.read_name_ref(name);
            if (!status) {
                return status;
            }
            status = names.validate_reference(name, limits);
            if (!status) {
                return status;
            }
        }
        parsed.entries.push_back(std::move(entry));
    }
    parsed.end_offset = section_offset + section_reader.position();
    *this = std::move(parsed);
    return {};
}

Status SearchableNamesSection::write(BinaryWriter& writer) const {
    if (entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Searchable names map too large"));
    }
    writer.write_i32(static_cast<std::int32_t>(entries.size()));
    for (const SearchableNameEntry& entry : entries) {
        writer.write_i32(entry.package_index);
        if (entry.names.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Searchable name list too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(entry.names.size()));
        for (const NameRef& name : entry.names) {
            writer.write_name_ref(name);
        }
    }
    return {};
}

Status SoftPackageReferenceList::read(BinaryReader& reader, std::int32_t count,
                                      std::int32_t section_offset, const NameTable& names,
                                      std::uint64_t header_limit, const ParseLimits& limits,
                                      Diagnostics& diagnostics, std::uint64_t& end_offset) {
    references.clear();
    present = section_offset != 0 || count != 0;
    offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    end_offset = offset;
    (void)diagnostics;
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "SoftPackageReferencesCount is negative",
                                          "soft-package-references"));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "SoftPackageReferencesCount exceeds limit",
                                          "soft-package-references"));
    }
    if (count == 0) {
        return {};
    }
    if (section_offset <= 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Nonzero soft package reference count has zero offset",
                                          "soft-package-references"));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, static_cast<std::uint64_t>(section_offset), header_limit,
        "soft-package-references", static_cast<std::uint64_t>(count) * kNameRefSize, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    references.resize(static_cast<std::size_t>(count));
    for (NameRef& reference : references) {
        Status status = section_reader.read_name_ref(reference);
        if (!status) {
            return status;
        }
        status = names.validate_reference(reference, limits);
        if (!status) {
            return status;
        }
    }
    end_offset = static_cast<std::uint64_t>(section_offset) + section_reader.position();
    return {};
}

Status SoftPackageReferenceList::write(BinaryWriter& writer) const {
    if (references.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Soft package reference list too large"));
    }
    for (const NameRef& reference : references) {
        writer.write_name_ref(reference);
    }
    return {};
}

Status MetadataSection::read(BinaryReader& reader, std::int32_t section_offset,
                             const VersionView& versions, const NameTable& names,
                             const SoftObjectPathTable& soft_paths, std::uint64_t header_limit,
                             const ParseLimits& limits, Diagnostics& diagnostics) {
    MetadataSection parsed;
    parsed.present = section_offset != 0;
    parsed.offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    parsed.end_offset = parsed.offset;
    if (!parsed.present) {
        *this = std::move(parsed);
        return {};
    }
    const Status offset_status = validate_section_field_offset(
        section_offset, header_limit, "package-metadata", "MetaDataOffset");
    if (!offset_status) {
        return offset_status;
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, static_cast<std::uint64_t>(section_offset), header_limit, "package-metadata",
        kMetadataHeaderSize, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::int32_t object_count = 0;
    std::int32_t root_count = 0;
    Status status = read_bounded_collection_count(
        section_reader, object_count, kMetadataObjectEntryMinSize, limits.max_section_entries,
        "package-metadata");
    if (!status) {
        return status;
    }
    status = read_bounded_collection_count(
        section_reader, root_count, kMetadataRootEntryMinSize, limits.max_section_entries,
        "package-metadata");
    if (!status) {
        return status;
    }
    const bool indexed_soft_paths =
        versions.ue5_at_least(ue5_version::kAddSoftObjectPathList) &&
        !soft_paths.entries.empty();
    parsed.object_entries.reserve(static_cast<std::size_t>(object_count));
    for (std::int32_t index = 0; index < object_count; ++index) {
        MetadataObjectEntry entry;
        if (indexed_soft_paths) {
            std::int32_t path_index = 0;
            status = section_reader.read_i32(path_index);
            if (!status) {
                return std::unexpected(status.error());
            }
            if (path_index < 0 ||
                static_cast<std::size_t>(path_index) >= soft_paths.entries.size()) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Package metadata soft object path index " + std::to_string(path_index) +
                        " is outside the soft object path table of " +
                        std::to_string(soft_paths.entries.size()) + " entries",
                    "package-metadata", static_cast<std::uint64_t>(section_offset) +
                                            section_reader.position() - kInt32Size));
            }
            entry.soft_object_path_index = path_index;
            entry.object_path = soft_paths.entries[static_cast<std::size_t>(path_index)];
        } else {
            ValueResult<SoftObjectPath> path =
                read_soft_object_path(section_reader, versions, names, limits, diagnostics);
            if (!path) {
                return std::unexpected(path.error());
            }
            entry.object_path = std::move(*path);
        }
        std::int32_t tag_count = 0;
        status = read_bounded_collection_count(
            section_reader, tag_count, kMetadataTagMinSize, limits.max_section_entries,
            "package-metadata");
        if (!status) {
            return status;
        }
        entry.tags.reserve(static_cast<std::size_t>(tag_count));
        for (std::int32_t tag_index = 0; tag_index < tag_count; ++tag_index) {
            MetadataTag tag;
            status = section_reader.read_name_ref(tag.key);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = names.validate_reference(tag.key, limits);
            if (!status) {
                return std::unexpected(status.error());
            }
            ValueResult<FString> value = section_reader.read_fstring(limits);
            if (!value) {
                return std::unexpected(value.error());
            }
            tag.value = std::move(*value);
            entry.tags.push_back(std::move(tag));
        }
        parsed.object_entries.push_back(std::move(entry));
    }
    parsed.root_entries.reserve(static_cast<std::size_t>(root_count));
    for (std::int32_t index = 0; index < root_count; ++index) {
        MetadataRootEntry entry;
        status = section_reader.read_name_ref(entry.key);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = names.validate_reference(entry.key, limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<FString> value = section_reader.read_fstring(limits);
        if (!value) {
            return std::unexpected(value.error());
        }
        entry.value = std::move(*value);
        parsed.root_entries.push_back(std::move(entry));
    }
    parsed.end_offset = static_cast<std::uint64_t>(section_offset) + section_reader.position();
    *this = std::move(parsed);
    return {};
}

Status MetadataSection::write(BinaryWriter& writer, const VersionView& versions,
                              const SoftObjectPathTable& soft_paths) const {
    if (object_entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
        root_entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Package metadata section too large"));
    }
    writer.write_i32(static_cast<std::int32_t>(object_entries.size()));
    writer.write_i32(static_cast<std::int32_t>(root_entries.size()));
    const bool indexed_soft_paths =
        versions.ue5_at_least(ue5_version::kAddSoftObjectPathList) &&
        !soft_paths.entries.empty();
    for (const MetadataObjectEntry& entry : object_entries) {
        if (indexed_soft_paths) {
            std::int32_t path_index = entry.soft_object_path_index;
            if (path_index < 0 ||
                static_cast<std::size_t>(path_index) >= soft_paths.entries.size() ||
                !(soft_paths.entries[static_cast<std::size_t>(path_index)] == entry.object_path)) {
                path_index = -1;
                for (std::size_t candidate = 0U; candidate < soft_paths.entries.size();
                     ++candidate) {
                    if (soft_paths.entries[candidate] == entry.object_path) {
                        path_index = static_cast<std::int32_t>(candidate);
                        break;
                    }
                }
            }
            if (path_index < 0) {
                return std::unexpected(make_error(
                    ErrorCategory::preservation,
                    "Package metadata object path is not present in the soft object path table",
                    "package-metadata"));
            }
            writer.write_i32(path_index);
        } else {
            const Status status = write_soft_object_path(writer, entry.object_path, versions);
            if (!status) {
                return status;
            }
        }
        if (entry.tags.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Metadata tag map too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(entry.tags.size()));
        for (const MetadataTag& tag : entry.tags) {
            writer.write_name_ref(tag.key);
            const Status tag_status = writer.write_fstring(tag.value);
            if (!tag_status) {
                return tag_status;
            }
        }
    }
    for (const MetadataRootEntry& entry : root_entries) {
        writer.write_name_ref(entry.key);
        const Status status = writer.write_fstring(entry.value);
        if (!status) {
            return status;
        }
    }
    return {};
}

Status GatherableTextSection::read(BinaryReader& reader, std::int32_t count,
                                   std::int32_t section_offset, const VersionView& versions,
                                   std::uint64_t header_limit, const ParseLimits& limits,
                                   Diagnostics& diagnostics) {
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
    const Status reader_status = make_header_reader(
        reader, static_cast<std::uint64_t>(section_offset), header_limit, "gatherable-text",
        kInt32Size, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    if (static_cast<std::uint64_t>(count) >
        section_reader.remaining() / kGatherableEntryMinSize) {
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
        Status status = read_bounded_collection_count(
            section_reader, context_count, kGatherableContextMinSize, limits.max_section_entries,
            "gatherable-text");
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
            if (versions.add_dev_notes_to_ftext()) {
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

Status GatherableTextSection::write(BinaryWriter& writer, const VersionView& versions) const {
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
            if (versions.add_dev_notes_to_ftext()) {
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
