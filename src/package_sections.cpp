#include "package_sections.hpp"

#include <algorithm>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>

#include "section_util.hpp"

namespace libuasset {

namespace {

Status read_count_i32(BinaryReader& reader, std::int32_t& count, std::string_view section,
                      const ParseLimits& limits) {
    const Status status = reader.read_i32(count);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Negative count in " + std::string(section),
                                          std::string(section), reader.position() - 4));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Count exceeds configured limit in " +
                                              std::string(section),
                                          std::string(section), reader.position() - 4));
    }
    return {};
}

std::uint64_t combine_40(std::uint8_t high, std::uint32_t low) noexcept {
    return (static_cast<std::uint64_t>(high) << 32) | static_cast<std::uint64_t>(low);
}

std::uint32_t read_big_u32(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    return (static_cast<std::uint32_t>(bytes[offset]) << 24) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 8) |
           static_cast<std::uint32_t>(bytes[offset + 3]);
}

std::uint64_t read_big_u64(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < 8; ++index) {
        value = (value << 8) | static_cast<std::uint64_t>(bytes[offset + index]);
    }
    return value;
}

Status write_name_ref_checked(BinaryWriter& writer, const NameRef& reference) {
    (void)writer;
    (void)reference;
    return {};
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
        if (entry.type == 1) {
            writer.write_bool32(entry.bool_value);
        } else if (entry.type == 2) {
            status = writer.write_fstring(entry.string_value);
            if (!status) {
                return status;
            }
        } else if (entry.type == 3) {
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
        } else if (entry.type == 4) {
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
    if (value.type == 1) {
        writer.write_bool32(value.bool_value);
        return {};
    }
    if (value.type == 2) {
        return writer.write_fstring(value.string_value);
    }
    if (value.type == 3) {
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
    if (value.type == 4) {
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
                                                               std::size_t depth);

ValueResult<LocMetadataObject> parse_loc_metadata_object(BinaryReader& reader,
                                                         const ParseLimits& limits,
                                                         std::size_t depth) {
    if (depth > limits.max_nesting_depth) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Loc metadata nesting exceeds configured limit",
                                          "loc-metadata", reader.position()));
    }
    std::int32_t count = 0;
    const Status count_status = read_count_i32(reader, count, "loc-metadata", limits);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    if (static_cast<std::uint64_t>(count) > limits.max_metadata_entries ||
        static_cast<std::uint64_t>(count) > reader.remaining() / 8U + 1U) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Loc metadata entry count exceeds input bounds",
                                          "loc-metadata", reader.position() - 4));
    }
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
            parse_loc_metadata_value_payload(reader, entry.type, limits, depth + 1);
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
                                                               std::size_t depth) {
    LocMetadataValue value;
    value.type = type;
    if (type == 1) {
        const Status status = reader.read_bool32(value.bool_value);
        if (!status) {
            return std::unexpected(status.error());
        }
        return value;
    }
    if (type == 2) {
        ValueResult<FString> text = reader.read_fstring(limits);
        if (!text) {
            return std::unexpected(text.error());
        }
        value.string_value = std::move(*text);
        return value;
    }
    if (type == 3) {
        if (depth > limits.max_nesting_depth) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Loc metadata array nesting too deep",
                                              "loc-metadata", reader.position()));
        }
        std::int32_t count = 0;
        const Status status = read_count_i32(reader, count, "loc-metadata-array", limits);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (static_cast<std::uint64_t>(count) > limits.max_container_elements) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Loc metadata array too large", "loc-metadata",
                                              reader.position()));
        }
        value.array_values.reserve(static_cast<std::size_t>(count));
        for (std::int32_t index = 0; index < count; ++index) {
            std::int32_t child_type = 0;
            const Status type_status = reader.read_i32(child_type);
            if (!type_status) {
                return std::unexpected(type_status.error());
            }
            ValueResult<LocMetadataValue> child =
                parse_loc_metadata_value_payload(reader, child_type, limits, depth + 1);
            if (!child) {
                return std::unexpected(child.error());
            }
            value.array_values.push_back(std::move(*child));
        }
        return value;
    }
    if (type == 4) {
        ValueResult<LocMetadataObject> object = parse_loc_metadata_object(reader, limits, depth);
        if (!object) {
            return std::unexpected(object.error());
        }
        value.object_value = std::make_shared<LocMetadataObject>(std::move(*object));
        return value;
    }
    return std::unexpected(make_error(ErrorCategory::malformed_property,
                                      "Loc metadata type " + std::to_string(type) +
                                          " is invalid",
                                      "loc-metadata", reader.position()));
}

Status read_bit_array(BinaryReader& reader, BitArray& array, std::int32_t expected_bits,
                      std::string_view section, const ParseLimits& limits,
                      Diagnostics& diagnostics) {
    Status status = reader.read_i32(array.num_bits);
    if (!status) {
        return status;
    }
    if (array.num_bits < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "TBitArray NumBits is negative", std::string(section),
                                          reader.position() - 4));
    }
    if (expected_bits >= 0 && array.num_bits != expected_bits) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            std::string(section) + " TBitArray NumBits " + std::to_string(array.num_bits) +
                " does not match expected " + std::to_string(expected_bits),
            std::string(section), reader.position() - 4));
    }
    const std::uint64_t word_count =
        (static_cast<std::uint64_t>(array.num_bits) + 31U) / 32U;
    if (word_count > limits.max_container_elements || word_count > reader.remaining() / 4U) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "TBitArray word count exceeds remaining input",
                                          std::string(section), reader.position()));
    }
    array.words.resize(static_cast<std::size_t>(word_count));
    for (std::uint32_t& word : array.words) {
        status = reader.read_u32(word);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (!array.words.empty() && (array.num_bits & 31) != 0) {
        const std::uint32_t valid_mask = (1U << (array.num_bits & 31)) - 1U;
        if ((array.words.back() & ~valid_mask) != 0U) {
            diagnostics.warning(ErrorCategory::none,
                                std::string(section) + " TBitArray has nonzero slack bits",
                                std::string(section), true, reader.position() - 4);
        }
    }
    return {};
}

Status write_bit_array(BinaryWriter& writer, const BitArray& array, std::string_view section) {
    if (array.num_bits < 0) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          std::string(section) + " NumBits is negative"));
    }
    const std::size_t required_words =
        (static_cast<std::size_t>(array.num_bits) + 31U) / 32U;
    if (array.words.size() < required_words) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          std::string(section) +
                                              " TBitArray has too few words"));
    }
    writer.write_i32(array.num_bits);
    for (std::size_t index = 0; index < required_words; ++index) {
        std::uint32_t word = array.words[index];
        if (index + 1 == required_words && (array.num_bits & 31) != 0) {
            const std::uint32_t valid_mask = (1U << (array.num_bits & 31)) - 1U;
            word &= valid_mask;
        }
        writer.write_u32(word);
    }
    return {};
}

} // namespace

Status SearchableNamesSection::read(BinaryReader& reader, std::uint64_t section_offset,
                                    std::int32_t export_count, std::int32_t import_count,
                                    const NameTable& names, std::uint64_t header_limit,
                                    const ParseLimits& limits, Diagnostics& diagnostics) {
    entries.clear();
    present = section_offset != 0;
    offset = section_offset;
    end_offset = section_offset;
    (void)diagnostics;
    if (!present) {
        return {};
    }
    if (section_offset > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "SearchableNamesOffset exceeds int32", "searchable-names"));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, section_offset, header_limit, "searchable-names", 4, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::int32_t map_count = 0;
    Status status = read_count_i32(section_reader, map_count, "searchable-names", limits);
    if (!status) {
        return status;
    }
    entries.reserve(static_cast<std::size_t>(map_count));
    for (std::int32_t index = 0; index < map_count; ++index) {
        SearchableNameEntry entry;
        status = section_reader.read_i32(entry.package_index);
        if (!status) {
            return status;
        }
        status = validate_package_index(entry.package_index, export_count, import_count,
                                        "searchable-names key", section_reader.position() - 4);
        if (!status) {
            return status;
        }
        std::int32_t name_count = 0;
        status = read_count_i32(section_reader, name_count, "searchable-names", limits);
        if (!status) {
            return status;
        }
        if (static_cast<std::uint64_t>(name_count) > section_reader.remaining() / 8U) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Searchable name count exceeds remaining input",
                                              "searchable-names", section_reader.position()));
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
        entries.push_back(std::move(entry));
    }
    end_offset = section_offset + section_reader.position();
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
        "soft-package-references", static_cast<std::uint64_t>(count) * 8U, section_reader);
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
    // The summary count gives the number of consecutive FName references; the
    // section itself has no count prefix (Specifications/08-Object-References.md
    // section 7 and Specifications/09-Dependencies.md section 4.1).
    for (const NameRef& reference : references) {
        writer.write_name_ref(reference);
    }
    return {};
}

Status MetadataSection::read(BinaryReader& reader, std::int32_t section_offset,
                             const VersionView& versions, const NameTable& names,
                             std::uint64_t header_limit, const ParseLimits& limits,
                             Diagnostics& diagnostics) {
    object_entries.clear();
    root_entries.clear();
    present = section_offset != 0;
    offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    end_offset = offset;
    if (!present) {
        return {};
    }
    if (section_offset < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "MetaDataOffset is negative", "package-metadata"));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, static_cast<std::uint64_t>(section_offset), header_limit, "package-metadata", 8,
        section_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::int32_t object_count = 0;
    std::int32_t root_count = 0;
    Status status = read_count_i32(section_reader, object_count, "package-metadata", limits);
    if (!status) {
        return status;
    }
    status = read_count_i32(section_reader, root_count, "package-metadata", limits);
    if (!status) {
        return status;
    }
    object_entries.reserve(static_cast<std::size_t>(object_count));
    for (std::int32_t index = 0; index < object_count; ++index) {
        MetadataObjectEntry entry;
        ValueResult<SoftObjectPath> path =
            read_soft_object_path(section_reader, versions, names, limits, diagnostics);
        if (!path) {
            return std::unexpected(path.error());
        }
        entry.object_path = std::move(*path);
        std::int32_t tag_count = 0;
        status = read_count_i32(section_reader, tag_count, "package-metadata", limits);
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
        object_entries.push_back(std::move(entry));
    }
    root_entries.reserve(static_cast<std::size_t>(root_count));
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
        root_entries.push_back(std::move(entry));
    }
    end_offset = static_cast<std::uint64_t>(section_offset) + section_reader.position();
    return {};
}

Status MetadataSection::write(BinaryWriter& writer, const VersionView& versions) const {
    if (object_entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
        root_entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Package metadata section too large"));
    }
    writer.write_i32(static_cast<std::int32_t>(object_entries.size()));
    writer.write_i32(static_cast<std::int32_t>(root_entries.size()));
    for (const MetadataObjectEntry& entry : object_entries) {
        Status status = write_soft_object_path(writer, entry.object_path, versions);
        if (!status) {
            return status;
        }
        if (entry.tags.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Metadata tag map too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(entry.tags.size()));
        for (const MetadataTag& tag : entry.tags) {
            writer.write_name_ref(tag.key);
            status = writer.write_fstring(tag.value);
            if (!status) {
                return status;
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
    entries.clear();
    present = section_offset != 0 || count != 0;
    offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    end_offset = offset;
    (void)diagnostics;
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "GatherableTextDataCount is negative",
                                          "gatherable-text"));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "GatherableTextDataCount exceeds limit",
                                          "gatherable-text"));
    }
    if (count == 0) {
        return {};
    }
    if (section_offset <= 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Nonzero gatherable text count has zero offset",
                                          "gatherable-text"));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, static_cast<std::uint64_t>(section_offset), header_limit, "gatherable-text", 4,
        section_reader);
    if (!reader_status) {
        return reader_status;
    }
    entries.reserve(static_cast<std::size_t>(count));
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
            parse_loc_metadata_object(section_reader, limits, 0);
        if (!source_metadata) {
            return std::unexpected(source_metadata.error());
        }
        entry.source_metadata = std::move(*source_metadata);
        std::int32_t context_count = 0;
        Status status = read_count_i32(section_reader, context_count, "gatherable-text", limits);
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
                parse_loc_metadata_object(section_reader, limits, 0);
            if (!info_metadata) {
                return std::unexpected(info_metadata.error());
            }
            context.info_metadata = std::move(*info_metadata);
            ValueResult<LocMetadataObject> key_metadata =
                parse_loc_metadata_object(section_reader, limits, 0);
            if (!key_metadata) {
                return std::unexpected(key_metadata.error());
            }
            context.key_metadata = std::move(*key_metadata);
            entry.contexts.push_back(std::move(context));
        }
        entries.push_back(std::move(entry));
    }
    end_offset = static_cast<std::uint64_t>(section_offset) + section_reader.position();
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

Status WorldTileInfoSection::read(BinaryReader& reader, std::int32_t section_offset,
                                  const PackageFileVersion& versions, std::uint64_t header_limit,
                                  const ParseLimits& limits, Diagnostics& diagnostics) {
    present = section_offset != 0;
    offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    end_offset = offset;
    (void)diagnostics;
    if (!present) {
        return {};
    }
    if (versions.ue4 < kCurrentUE4Version) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "World tile info is present for UE4 version " + std::to_string(versions.ue4) +
                ", but the sub-gates for world tile field presence are not enumerated in the "
                "specification (only current UE4=522 layout is specified)",
            "world-tile-info", offset));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, offset, header_limit, "world-tile-info", 76, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    Status status = section_reader.read_i32(info.position_x);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(info.position_y);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(info.position_z);
    if (!status) {
        return status;
    }
    for (float& value : info.bounds) {
        status = section_reader.read_f32(value);
        if (!status) {
            return status;
        }
    }
    ValueResult<FString> layer_name = section_reader.read_fstring(limits);
    if (!layer_name) {
        return std::unexpected(layer_name.error());
    }
    info.layer.name = std::move(*layer_name);
    status = section_reader.read_i32(info.layer.reserved0);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(info.layer.reserved1_x);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(info.layer.reserved1_y);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(info.layer.streaming_distance);
    if (!status) {
        return status;
    }
    status = section_reader.read_bool32(info.layer.distance_streaming_enabled);
    if (!status) {
        return status;
    }
    status = section_reader.read_bool32(info.hide_in_tile_view);
    if (!status) {
        return status;
    }
    ValueResult<FString> parent_name = section_reader.read_fstring(limits);
    if (!parent_name) {
        return std::unexpected(parent_name.error());
    }
    info.parent_tile_package_name = std::move(*parent_name);
    std::int32_t lod_count = 0;
    status = read_count_i32(section_reader, lod_count, "world-tile-info", limits);
    if (!status) {
        return status;
    }
    if (static_cast<std::uint64_t>(lod_count) > section_reader.remaining() / 20U) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "World tile LOD list exceeds remaining input",
                                          "world-tile-info", section_reader.position()));
    }
    info.lod_info.resize(static_cast<std::size_t>(lod_count));
    for (WorldTileLodInfo& lod : info.lod_info) {
        status = section_reader.read_i32(lod.relative_streaming_distance);
        if (!status) {
            return status;
        }
        status = section_reader.read_f32(lod.reserved0);
        if (!status) {
            return status;
        }
        status = section_reader.read_f32(lod.reserved1);
        if (!status) {
            return status;
        }
        status = section_reader.read_i32(lod.reserved2);
        if (!status) {
            return status;
        }
        status = section_reader.read_i32(lod.reserved3);
        if (!status) {
            return status;
        }
    }
    status = section_reader.read_i32(info.z_order);
    if (!status) {
        return status;
    }
    end_offset = offset + section_reader.position();
    return {};
}

Status ImportTypeHierarchySection::read(BinaryReader& reader, std::int32_t section_offset,
                                        std::int32_t expected_count, std::int32_t export_count,
                                        std::int32_t import_count, const NameTable& names,
                                        std::uint64_t header_limit, const ParseLimits& limits,
                                        Diagnostics& diagnostics) {
    entries.clear();
    present = section_offset != 0;
    offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    end_offset = offset;
    (void)diagnostics;
    if (!present) {
        if (expected_count != 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Nonzero ImportTypeHierarchiesCount with zero offset",
                                              "import-type-hierarchies"));
        }
        return {};
    }
    if (section_offset < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ImportTypeHierarchiesOffset is negative",
                                          "import-type-hierarchies"));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, offset, header_limit, "import-type-hierarchies", 4, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::int32_t entry_count = 0;
    Status status = read_count_i32(section_reader, entry_count, "import-type-hierarchies", limits);
    if (!status) {
        return status;
    }
    if (entry_count != expected_count) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Import type hierarchy section entry count " + std::to_string(entry_count) +
                " does not match summary count " + std::to_string(expected_count),
            "import-type-hierarchies", section_reader.position() - 4));
    }
    entries.reserve(static_cast<std::size_t>(entry_count));
    for (std::int32_t index = 0; index < entry_count; ++index) {
        ImportTypeHierarchyEntry entry;
        status = section_reader.read_i32(entry.package_index);
        if (!status) {
            return status;
        }
        status = validate_package_index(entry.package_index, export_count, import_count,
                                        "import-type-hierarchies", section_reader.position() - 4);
        if (!status) {
            return status;
        }
        std::int32_t super_count = 0;
        status = read_count_i32(section_reader, super_count, "import-type-hierarchies", limits);
        if (!status) {
            return status;
        }
        if (static_cast<std::uint64_t>(super_count) > section_reader.remaining() / 32U) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Import type supertype list exceeds remaining input",
                                              "import-type-hierarchies", section_reader.position()));
        }
        entry.super_types.resize(static_cast<std::size_t>(super_count));
        for (TypeResource& resource : entry.super_types) {
            status = section_reader.read_name_ref(resource.type_name);
            if (!status) {
                return status;
            }
            status = section_reader.read_name_ref(resource.package_name);
            if (!status) {
                return status;
            }
            status = section_reader.read_name_ref(resource.class_name);
            if (!status) {
                return status;
            }
            status = section_reader.read_name_ref(resource.class_package_name);
            if (!status) {
                return status;
            }
            status = names.validate_reference(resource.type_name, limits);
            if (!status) {
                return status;
            }
            status = names.validate_reference(resource.package_name, limits);
            if (!status) {
                return status;
            }
            status = names.validate_reference(resource.class_name, limits);
            if (!status) {
                return status;
            }
            status = names.validate_reference(resource.class_package_name, limits);
            if (!status) {
                return status;
            }
        }
        entries.push_back(std::move(entry));
    }
    end_offset = offset + section_reader.position();
    return {};
}

Status ImportTypeHierarchySection::write(BinaryWriter& writer) const {
    if (entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Import type hierarchy section too large"));
    }
    writer.write_i32(static_cast<std::int32_t>(entries.size()));
    for (const ImportTypeHierarchyEntry& entry : entries) {
        writer.write_i32(entry.package_index);
        if (entry.super_types.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Import type supertype list too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(entry.super_types.size()));
        for (const TypeResource& resource : entry.super_types) {
            writer.write_name_ref(resource.type_name);
            writer.write_name_ref(resource.package_name);
            writer.write_name_ref(resource.class_name);
            writer.write_name_ref(resource.class_package_name);
        }
    }
    return {};
}

Status ThumbnailSection::read(BinaryReader& reader, std::int32_t section_offset,
                              std::uint64_t header_limit, const ParseLimits& limits,
                              Diagnostics& diagnostics) {
    entries.clear();
    present = section_offset != 0;
    offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    end_offset = offset;
    (void)diagnostics;
    if (!present) {
        return {};
    }
    if (section_offset < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "ThumbnailTableOffset is negative", "thumbnails"));
    }
    BinaryReader table_reader;
    const Status reader_status = make_header_reader(
        reader, offset, header_limit, "thumbnails", 4, table_reader);
    if (!reader_status) {
        return reader_status;
    }
    std::int32_t count = 0;
    Status status = read_count_i32(table_reader, count, "thumbnails", limits);
    if (!status) {
        return status;
    }
    entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        ThumbnailTableEntry entry;
        ValueResult<FString> class_name = table_reader.read_fstring(limits);
        if (!class_name) {
            return std::unexpected(class_name.error());
        }
        entry.object_class_name = std::move(*class_name);
        ValueResult<FString> object_path = table_reader.read_fstring(limits);
        if (!object_path) {
            return std::unexpected(object_path.error());
        }
        entry.object_path_without_package_name = std::move(*object_path);
        status = table_reader.read_i32(entry.original_file_offset);
        if (!status) {
            return status;
        }
        if (entry.original_file_offset <= 0 ||
            static_cast<std::uint64_t>(entry.original_file_offset) + 12U > header_limit) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Thumbnail payload offset " + std::to_string(entry.original_file_offset) +
                    " is outside header bounds",
                "thumbnails", entry.original_file_offset));
        }
        BinaryReader payload_reader;
        const Status payload_status =
            make_header_reader(reader, static_cast<std::uint64_t>(entry.original_file_offset),
                               header_limit, "thumbnail-payload", 12, payload_reader);
        if (!payload_status) {
            return payload_status;
        }
        status = payload_reader.read_i32(entry.thumbnail.width);
        if (!status) {
            return status;
        }
        status = payload_reader.read_i32(entry.thumbnail.height);
        if (!status) {
            return status;
        }
        if (entry.thumbnail.width < 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Thumbnail width is negative", "thumbnail-payload",
                                              entry.original_file_offset));
        }
        if (entry.thumbnail.height < 0) {
            entry.thumbnail.is_jpeg = true;
            if (entry.thumbnail.height == std::numeric_limits<std::int32_t>::min()) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Thumbnail height overflow", "thumbnail-payload"));
            }
            entry.thumbnail.height = -entry.thumbnail.height;
        }
        std::int32_t data_size = 0;
        status = payload_reader.read_i32(data_size);
        if (!status) {
            return status;
        }
        if (data_size < 0 ||
            static_cast<std::uint64_t>(data_size) > payload_reader.remaining()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Thumbnail data size is invalid/truncated",
                                              "thumbnail-payload", payload_reader.position() - 4));
        }
        const ValueResult<std::span<const std::uint8_t>> data =
            payload_reader.read_span(static_cast<std::uint64_t>(data_size));
        if (!data) {
            return std::unexpected(data.error());
        }
        entry.thumbnail.compressed_data.assign(data->begin(), data->end());
        entry.original_payload_offset = static_cast<std::uint64_t>(entry.original_file_offset);
        entry.original_payload_size = 12U + static_cast<std::uint64_t>(data_size);
        entries.push_back(std::move(entry));
    }
    end_offset = offset + table_reader.position();
    return {};
}

std::uint64_t ThumbnailSection::serialized_size() const {
    BinaryWriter writer(false);
    const Status status = write(writer, 0);
    if (!status) {
        return 0;
    }
    return writer.size();
}

Status ThumbnailSection::write(BinaryWriter& writer, std::uint64_t section_file_offset) const {
    std::vector<std::uint64_t> relative_offsets;
    relative_offsets.reserve(entries.size());
    for (const ThumbnailTableEntry& entry : entries) {
        relative_offsets.push_back(writer.size());
        writer.write_i32(entry.thumbnail.width);
        const std::int32_t encoded_height =
            entry.thumbnail.is_jpeg ? -entry.thumbnail.height : entry.thumbnail.height;
        writer.write_i32(encoded_height);
        if (entry.thumbnail.compressed_data.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Thumbnail image data too large"));
        }
        writer.write_i32(static_cast<std::int32_t>(entry.thumbnail.compressed_data.size()));
        writer.write_bytes(std::span<const std::uint8_t>(entry.thumbnail.compressed_data.data(),
                                                        entry.thumbnail.compressed_data.size()));
    }
    if (entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Thumbnail table too large"));
    }
    writer.write_i32(static_cast<std::int32_t>(entries.size()));
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const ThumbnailTableEntry& entry = entries[index];
        Status status = writer.write_fstring(entry.object_class_name);
        if (!status) {
            return status;
        }
        status = writer.write_fstring(entry.object_path_without_package_name);
        if (!status) {
            return status;
        }
        const std::uint64_t absolute_offset = section_file_offset + relative_offsets[index];
        if (absolute_offset > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Thumbnail payload offset exceeds int32",
                                              "thumbnails"));
        }
        writer.write_i32(static_cast<std::int32_t>(absolute_offset));
    }
    return {};
}

bool BitArray::get(std::int32_t index) const noexcept {
    if (index < 0 || index >= num_bits) {
        return false;
    }
    const std::size_t word_index = static_cast<std::size_t>(index) >> 5U;
    if (word_index >= words.size()) {
        return false;
    }
    return (words[word_index] & (1U << (static_cast<unsigned>(index) & 31U))) != 0U;
}

Status AssetRegistrySection::read(BinaryReader& reader, std::int32_t section_offset,
                                  const PackageFileVersion& versions, std::int32_t import_count,
                                  std::int32_t soft_package_count, const NameTable& names,
                                  std::uint64_t header_limit, const ParseLimits& limits,
                                  Diagnostics& diagnostics) {
    objects.clear();
    dependency = RegistryDependencyData{};
    present = section_offset != 0;
    offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    end_offset = offset;
    has_dependency_offset_field = false;
    dependency_data_offset = -1;
    if (!present) {
        return {};
    }
    if (section_offset < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "AssetRegistryDataOffset is negative", "asset-registry"));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, offset, header_limit, "asset-registry", 4, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    if (versions.ue4_at_least(ue4_version::kAssetRegistryDependencyFlags)) {
        has_dependency_offset_field = true;
        Status status = section_reader.read_i64(dependency_data_offset);
        if (!status) {
            return status;
        }
    }
    std::int32_t object_count = 0;
    Status status = read_count_i32(section_reader, object_count, "asset-registry", limits);
    if (!status) {
        return status;
    }
    objects.reserve(static_cast<std::size_t>(object_count));
    for (std::int32_t index = 0; index < object_count; ++index) {
        RegistryObjectEntry entry;
        ValueResult<FString> path = section_reader.read_fstring(limits);
        if (!path) {
            return std::unexpected(path.error());
        }
        entry.object_path = std::move(*path);
        ValueResult<FString> class_name = section_reader.read_fstring(limits);
        if (!class_name) {
            return std::unexpected(class_name.error());
        }
        entry.object_class_name = std::move(*class_name);
        std::int32_t tag_count = 0;
        status = read_count_i32(section_reader, tag_count, "asset-registry", limits);
        if (!status) {
            return status;
        }
        entry.tags.reserve(static_cast<std::size_t>(tag_count));
        for (std::int32_t tag_index = 0; tag_index < tag_count; ++tag_index) {
            RegistryTag tag;
            ValueResult<FString> key = section_reader.read_fstring(limits);
            if (!key) {
                return std::unexpected(key.error());
            }
            tag.key = std::move(*key);
            ValueResult<FString> value = section_reader.read_fstring(limits);
            if (!value) {
                return std::unexpected(value.error());
            }
            tag.value = std::move(*value);
            entry.tags.push_back(std::move(tag));
        }
        objects.push_back(std::move(entry));
    }
    end_offset = offset + section_reader.position();

    if (has_dependency_offset_field && dependency_data_offset >= 0) {
        if (dependency_data_offset <= 0 ||
            static_cast<std::uint64_t>(dependency_data_offset) >= header_limit) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Asset registry DependencyDataOffset is outside header bounds",
                "asset-registry-dependencies", static_cast<std::uint64_t>(dependency_data_offset)));
        }
        BinaryReader dependency_reader;
        const Status dep_status =
            make_header_reader(reader, static_cast<std::uint64_t>(dependency_data_offset),
                               header_limit, "asset-registry-dependencies", 8, dependency_reader);
        if (!dep_status) {
            return dep_status;
        }
        dependency.present = true;
        dependency.offset = static_cast<std::uint64_t>(dependency_data_offset);
        status = read_bit_array(dependency_reader, dependency.import_used_in_game, import_count,
                                "registry-import-used-in-game", limits, diagnostics);
        if (!status) {
            return status;
        }
        status = read_bit_array(dependency_reader, dependency.soft_package_used_in_game,
                                soft_package_count, "registry-soft-package-used-in-game", limits,
                                diagnostics);
        if (!status) {
            return status;
        }
        if (versions.ue5_at_least(ue5_version::kAssetRegistryPackageBuildDependencies)) {
            std::int32_t extra_count = 0;
            status = read_count_i32(dependency_reader, extra_count, "asset-registry-dependencies",
                                    limits);
            if (!status) {
                return status;
            }
            if (static_cast<std::uint64_t>(extra_count) >
                dependency_reader.remaining() / 12U) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "ExtraPackageDependencies exceeds remaining input",
                    "asset-registry-dependencies", dependency_reader.position()));
            }
            dependency.extra_package_dependencies.resize(static_cast<std::size_t>(extra_count));
            for (ExtraPackageDependency& extra : dependency.extra_package_dependencies) {
                status = dependency_reader.read_name_ref(extra.name);
                if (!status) {
                    return status;
                }
                status = dependency_reader.read_u32(extra.flags);
                if (!status) {
                    return status;
                }
                status = names.validate_reference(extra.name, limits);
                if (!status) {
                    return status;
                }
            }
        }
        dependency.end_offset = dependency.offset + dependency_reader.position();
    }
    return {};
}

Status AssetRegistrySection::write(BinaryWriter& writer, const PackageFileVersion& versions,
                                   std::uint64_t section_file_offset) const {
    BinaryWriter main_writer(writer.byte_swapped());
    if (has_dependency_offset_field) {
        main_writer.write_i64(dependency.present ? 0 : -1);
    }
    if (objects.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Asset registry object list too large"));
    }
    main_writer.write_i32(static_cast<std::int32_t>(objects.size()));
    for (const RegistryObjectEntry& entry : objects) {
        Status status = main_writer.write_fstring(entry.object_path);
        if (!status) {
            return status;
        }
        status = main_writer.write_fstring(entry.object_class_name);
        if (!status) {
            return status;
        }
        if (entry.tags.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Asset registry tag list too large"));
        }
        main_writer.write_i32(static_cast<std::int32_t>(entry.tags.size()));
        for (const RegistryTag& tag : entry.tags) {
            status = main_writer.write_fstring(tag.key);
            if (!status) {
                return status;
            }
            status = main_writer.write_fstring(tag.value);
            if (!status) {
                return status;
            }
        }
    }
    const std::uint64_t main_size = main_writer.size();
    if (has_dependency_offset_field && dependency.present) {
        const Status patch_status =
            main_writer.patch_i64(0, static_cast<std::int64_t>(section_file_offset + main_size));
        if (!patch_status) {
            return patch_status;
        }
    }
    writer.write_bytes(main_writer.view());
    if (!dependency.present) {
        return {};
    }
    Status status = write_bit_array(writer, dependency.import_used_in_game,
                                    "registry-import-used-in-game");
    if (!status) {
        return status;
    }
    status = write_bit_array(writer, dependency.soft_package_used_in_game,
                             "registry-soft-package-used-in-game");
    if (!status) {
        return status;
    }
    if (versions.ue5_at_least(ue5_version::kAssetRegistryPackageBuildDependencies)) {
        if (dependency.extra_package_dependencies.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "Extra dependency list too large"));
        }
        writer.write_i32(
            static_cast<std::int32_t>(dependency.extra_package_dependencies.size()));
        for (const ExtraPackageDependency& extra : dependency.extra_package_dependencies) {
            writer.write_name_ref(extra.name);
            writer.write_u32(extra.flags);
        }
    } else if (!dependency.extra_package_dependencies.empty()) {
        return std::unexpected(make_error(
            ErrorCategory::preservation,
            "ExtraPackageDependencies present but package UE5 version predates gate 1013",
            "asset-registry-dependencies"));
    }
    return {};
}

Status OffsetTable::read(BinaryReader& reader, std::uint64_t table_offset,
                         std::uint64_t /*header_limit*/, const ParseLimits& limits,
                         Diagnostics& diagnostics) {
    rows.clear();
    table_offsets.clear();
    present = false;
    offset = table_offset;
    if (table_offset == 0) {
        return {};
    }
    if (table_offset >= reader.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Offset table offset is outside file", "offset-table",
                                          table_offset));
    }
    std::vector<std::uint64_t> visited;
    std::uint64_t current = table_offset;
    bool primary = true;
    std::uint8_t table_version = 0;
    std::uint8_t table_entry_size = 0;
    std::uint64_t next_overflow = 0;
    std::uint64_t primary_end = table_offset;
    while (current != 0) {
        if (visited.size() >= 64) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table overflow chain is too long",
                                              "offset-table", current));
        }
        if ((current & 3U) != 0U) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table is not 4-byte aligned", "offset-table",
                                              current));
        }
        for (std::uint64_t seen : visited) {
            if (seen == current) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Offset table overflow chain cycles",
                                                  "offset-table", current));
            }
        }
        visited.push_back(current);
        BinaryReader table_reader;
        const Status status = make_reader_at(reader, current, reader.size() - current,
                                             "offset-table", table_reader);
        if (!status) {
            return status;
        }
        std::span<const std::uint8_t> fourcc;
        const ValueResult<std::span<const std::uint8_t>> fourcc_result = table_reader.read_span(4);
        if (!fourcc_result) {
            return std::unexpected(fourcc_result.error());
        }
        fourcc = *fourcc_result;
        if (fourcc[0] != 'S' || fourcc[1] != 'P' || fourcc[2] != 'O' || fourcc[3] != 'T') {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table header FourCC is not 'SPOT'",
                                              "offset-table", current));
        }
        std::uint8_t version = 0;
        std::uint8_t entry_size = 0;
        std::uint8_t offset_high = 0;
        std::uint8_t size_high = 0;
        std::uint32_t offset_low = 0;
        std::uint32_t size_low = 0;
        Status read_status = table_reader.read_u8(version);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u8(entry_size);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u8(offset_high);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u8(size_high);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u32(offset_low);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u32(size_low);
        if (!read_status) {
            return read_status;
        }
        if (version != 1) {
            return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                              "Offset table format version " +
                                                  std::to_string(version) + " is unsupported",
                                              "offset-table", current));
        }
        if (entry_size < 16) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table entry size is below 16",
                                              "offset-table", current));
        }
        if (primary) {
            table_version = version;
            table_entry_size = entry_size;
            next_overflow = combine_40(offset_high, offset_low);
        }
        if (size_low < entry_size || (size_low % entry_size) != 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table header size is invalid",
                                              "offset-table", current));
        }
        const std::uint64_t row_count =
            static_cast<std::uint64_t>(size_low / entry_size) - 1U;
        if (row_count > limits.max_section_entries) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table row count exceeds limit",
                                              "offset-table", current));
        }
        const std::uint64_t table_bytes = static_cast<std::uint64_t>(size_low);
        if (table_bytes > table_reader.remaining()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table extends beyond file", "offset-table",
                                              current));
        }
        table_offsets.push_back(current);
        for (std::uint64_t row_index = 0; row_index < row_count; ++row_index) {
            std::span<const std::uint8_t> row_fourcc;
            const ValueResult<std::span<const std::uint8_t>> row_fourcc_result =
                table_reader.read_span(4);
            if (!row_fourcc_result) {
                return std::unexpected(row_fourcc_result.error());
            }
            row_fourcc = *row_fourcc_result;
            std::uint16_t reserved = 0;
            std::uint8_t row_offset_high = 0;
            std::uint8_t row_size_high = 0;
            std::uint32_t row_offset_low = 0;
            std::uint32_t row_size_low = 0;
            read_status = table_reader.read_u16(reserved);
            if (!read_status) {
                return read_status;
            }
            read_status = table_reader.read_u8(row_offset_high);
            if (!read_status) {
                return read_status;
            }
            read_status = table_reader.read_u8(row_size_high);
            if (!read_status) {
                return read_status;
            }
            read_status = table_reader.read_u32(row_offset_low);
            if (!read_status) {
                return read_status;
            }
            read_status = table_reader.read_u32(row_size_low);
            if (!read_status) {
                return read_status;
            }
            if (entry_size > 16) {
                read_status = table_reader.skip(static_cast<std::uint64_t>(entry_size - 16U));
                if (!read_status) {
                    return read_status;
                }
            }
            const bool empty_fourcc = row_fourcc[0] == 0 && row_fourcc[1] == 0 &&
                                      row_fourcc[2] == 0 && row_fourcc[3] == 0;
            if (empty_fourcc) {
                continue;
            }
            OffsetTableRow row;
            row.fourcc = {static_cast<char>(row_fourcc[0]), static_cast<char>(row_fourcc[1]),
                          static_cast<char>(row_fourcc[2]), static_cast<char>(row_fourcc[3])};
            row.reserved = reserved;
            row.offset = combine_40(row_offset_high, row_offset_low);
            row.size = combine_40(row_size_high, row_size_low);
            if (row.offset > reader.size() ||
                row.size > reader.size() - std::min(row.offset, reader.size())) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Offset table row span exceeds file bounds", "offset-table", current));
            }
            rows.push_back(row);
        }
        if (primary) {
            primary_end = current + table_bytes;
        }
        if (!primary) {
            current = combine_40(offset_high, offset_low);
        } else {
            primary = false;
            current = next_overflow;
        }
    }
    present = true;
    version = table_version;
    entry_size = table_entry_size;
    overflow_offset = next_overflow;
    end_offset = primary_end;
    (void)diagnostics;
    return {};
}

Status PackageTrailerInfo::read(BinaryReader& reader, std::uint64_t trailer_offset,
                                std::uint64_t file_size, const ParseLimits& limits,
                                Diagnostics& diagnostics) {
    entries.clear();
    present = true;
    offset = trailer_offset;
    if (trailer_offset >= file_size || file_size - trailer_offset < 48U) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer is too short or outside file bounds",
                                          "trailer", trailer_offset));
    }
    BinaryReader footer_reader;
    const Status footer_status = make_reader_at(reader, file_size - 20U, 20U, "trailer-footer",
                                                footer_reader);
    if (!footer_status) {
        return footer_status;
    }
    std::uint64_t footer_tag = 0;
    std::uint64_t footer_trailer_length = 0;
    std::uint32_t footer_package_tag = 0;
    Status status = footer_reader.read_u64(footer_tag);
    if (!status) {
        return status;
    }
    status = footer_reader.read_u64(footer_trailer_length);
    if (!status) {
        return status;
    }
    status = footer_reader.read_u32(footer_package_tag);
    if (!status) {
        return status;
    }
    if (footer_tag != 0x29BFCA045138DE76ULL) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer footer magic mismatch", "trailer-footer",
                                          file_size - 20U));
    }
    if (footer_package_tag != kPackageFileTag) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer footer package tag mismatch",
                                          "trailer-footer", file_size - 4U));
    }
    if (footer_trailer_length != file_size - trailer_offset) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Package trailer footer TrailerLength " + std::to_string(footer_trailer_length) +
                " does not match file size minus PayloadTocOffset " +
                std::to_string(file_size - trailer_offset),
            "trailer-footer", file_size - 12U));
    }
    trailer_length = footer_trailer_length;

    BinaryReader header_reader;
    const Status header_status =
        make_reader_at(reader, trailer_offset, file_size - trailer_offset - 20U, "trailer-header",
                       header_reader);
    if (!header_status) {
        return header_status;
    }
    std::uint64_t header_tag = 0;
    status = header_reader.read_u64(header_tag);
    if (!status) {
        return status;
    }
    if (header_tag != 0xD1C43B2E80A5F697ULL) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer header magic mismatch", "trailer-header",
                                          trailer_offset));
    }
    status = header_reader.read_i32(version);
    if (!status) {
        return status;
    }
    status = header_reader.read_u32(header_length);
    if (!status) {
        return status;
    }
    status = header_reader.read_u64(payloads_data_length);
    if (!status) {
        return status;
    }
    status = header_reader.read_i32(num_payloads);
    if (!status) {
        return status;
    }
    if (version == 0) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Package trailer version 0 layout is not fully verified in the specification; "
            "declining to parse rather than applying version 2 layout",
            "trailer-header", trailer_offset));
    }
    if (version != 1 && version != 2) {
        return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                          "Package trailer version " + std::to_string(version) +
                                              " is unsupported",
                                          "trailer-header", trailer_offset));
    }
    if (num_payloads < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer NumPayloads is negative", "trailer-header",
                                          trailer_offset + 24));
    }
    if (static_cast<std::uint64_t>(num_payloads) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer NumPayloads exceeds limit",
                                          "trailer-header", trailer_offset + 24));
    }
    const std::uint64_t entry_width = version == 2 ? 49U : 45U;
    if (header_length < 28U ||
        static_cast<std::uint64_t>(num_payloads) > (header_length - 28U) / entry_width) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer HeaderLength cannot contain entries",
                                          "trailer-header", trailer_offset + 12));
    }
    if (static_cast<std::uint64_t>(header_length) + payloads_data_length + 20U != trailer_length) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Package trailer HeaderLength + PayloadsDataLength + footer does not equal "
            "TrailerLength",
            "trailer-header", trailer_offset + 12));
    }
    entries.resize(static_cast<std::size_t>(num_payloads));
    for (TrailerLookupEntry& entry : entries) {
        const ValueResult<std::span<const std::uint8_t>> identifier =
            header_reader.read_span(20);
        if (!identifier) {
            return std::unexpected(identifier.error());
        }
        for (std::size_t index = 0; index < 20; ++index) {
            entry.identifier[index] = (*identifier)[index];
        }
        status = header_reader.read_i64(entry.offset_in_file);
        if (!status) {
            return status;
        }
        status = header_reader.read_u64(entry.compressed_size);
        if (!status) {
            return status;
        }
        status = header_reader.read_u64(entry.raw_size);
        if (!status) {
            return status;
        }
        if (version == 2) {
            status = header_reader.read_u16(entry.flags);
            if (!status) {
                return status;
            }
            status = header_reader.read_u16(entry.filter_flags);
            if (!status) {
                return status;
            }
        }
        status = header_reader.read_u8(entry.access_mode);
        if (!status) {
            return status;
        }
        if (entry.access_mode > 2) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                "Package trailer entry has invalid AccessMode " +
                    std::to_string(entry.access_mode),
                "trailer-entry", trailer_offset));
        }
        if (entry.access_mode == 0) {
            if (entry.offset_in_file < 0 ||
                static_cast<std::uint64_t>(entry.offset_in_file) > payloads_data_length ||
                entry.compressed_size >
                    payloads_data_length - static_cast<std::uint64_t>(entry.offset_in_file)) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Package trailer local payload range exceeds PayloadsDataLength",
                    "trailer-entry", trailer_offset));
            }
            const std::uint64_t payload_file_offset =
                trailer_offset + static_cast<std::uint64_t>(header_length) +
                static_cast<std::uint64_t>(entry.offset_in_file);
            if (entry.compressed_size >= 64U && payload_file_offset + 64U <= file_size) {
                BinaryReader buffer_reader;
                const Status buffer_status =
                    make_reader_at(reader, payload_file_offset, 64U, "compressed-buffer",
                                   buffer_reader);
                if (!buffer_status) {
                    return buffer_status;
                }
                const ValueResult<std::span<const std::uint8_t>> header_bytes =
                    buffer_reader.read_span(64U);
                if (!header_bytes) {
                    return std::unexpected(header_bytes.error());
                }
                const std::uint32_t magic = read_big_u32(*header_bytes, 0);
                if (magic != 0xB7756362U) {
                    return std::unexpected(make_error(
                        ErrorCategory::malformed_structure,
                        "Trailer local payload FCompressedBuffer magic mismatch", "trailer-payload",
                        payload_file_offset));
                }
                const std::uint64_t total_compressed =
                    read_big_u64(*header_bytes, 24);
                if (total_compressed != entry.compressed_size ||
                    total_compressed < 64U || total_compressed > (1ULL << 48U)) {
                    return std::unexpected(make_error(
                        ErrorCategory::malformed_structure,
                        "Trailer local payload TotalCompressedSize inconsistent with lookup entry",
                        "trailer-payload", payload_file_offset));
                }
            }
        } else if (entry.access_mode == 2) {
            if (entry.offset_in_file != -1 ||
                entry.compressed_size != std::numeric_limits<std::uint64_t>::max()) {
                diagnostics.warning(ErrorCategory::none,
                                    "Virtualized trailer entry does not use INDEX_NONE sentinels",
                                    "trailer-entry");
            }
        }
    }
    if (header_reader.position() > header_length) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer entries exceed HeaderLength",
                                          "trailer-header", trailer_offset));
    }
    return {};
}

} // namespace libuasset
