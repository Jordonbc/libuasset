#include "semantic_consistency_validation.h"

#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "c_api_internal.h"
#include "package_object_class.h"
#include "package_tables.h"

namespace libuasset {

namespace {

constexpr const char* kMetadataSection = "package-metadata";
constexpr const char* kGatherableSection = "gatherable-text";
constexpr const char* kSearchableSection = "searchable-names";
constexpr const char* kThumbnailSection = "thumbnails";
constexpr const char* kRegistrySection = "asset-registry";
constexpr const char* kCountSection = "semantic-consistency";
constexpr std::uint32_t kKnownExtraDependencyFlags = 0x3U;

/** Folds ASCII uppercase letters to lowercase without locale dependence. */
std::string lower_ascii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (char character : text) {
        result.push_back(character >= 'A' && character <= 'Z'
                             ? static_cast<char>(character + ('a' - 'A'))
                             : character);
    }
    return result;
}

/** Normalizes dotted/slashed object paths for case-insensitive comparison. */
std::string normalize_object_path(std::string_view path) {
    std::string result = lower_ascii(path);
    for (char& character : result) {
        if (character == '.') {
            character = '/';
        }
    }
    return result;
}

/** Returns the base object identity before any colon subpath. */
std::string object_identity(std::string_view path) {
    const std::size_t colon = path.find(':');
    return normalize_object_path(colon == std::string_view::npos ? path : path.substr(0U, colon));
}

/** Appends one warning-only semantic diagnostic. */
void warn(Diagnostics& diagnostics, const char* section, std::string message) {
    diagnostics.add(Severity::warning, ErrorCategory::none, std::move(message), section);
}

/** Collects normalized base identities of current imports and exports. */
std::set<std::string> collect_current_object_identities(const Package& package) {
    std::set<std::string> identities;
    const std::size_t export_count = package.exports.entries().size();
    for (std::size_t index = 0U; index < export_count; ++index) {
        if (index >= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            break;
        }
        const ValueResult<std::string> path =
            resolve_object_path(package, static_cast<std::int32_t>(index) + 1, {});
        if (path && !path->empty()) {
            const std::string identity = object_identity(*path);
            if (!identity.empty()) {
                identities.insert(identity);
            }
        }
    }
    const std::size_t import_count = package.imports.entries().size();
    for (std::size_t index = 0U; index < import_count; ++index) {
        if (index >= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max() - 1)) {
            break;
        }
        const std::int32_t package_index = -static_cast<std::int32_t>(index) - 1;
        const ValueResult<std::string> path = resolve_object_path(package, package_index, {});
        if (path && !path->empty()) {
            const std::string identity = object_identity(*path);
            if (!identity.empty()) {
                identities.insert(identity);
            }
        }
    }
    return identities;
}

/** Warns when a section's presence flag disagrees with its summary offset. */
void check_presence(Diagnostics& diagnostics, const char* section, const char* field_name,
                    bool present, std::uint64_t section_offset, std::int64_t summary_offset) {
    if (summary_offset < 0) {
        warn(diagnostics, section,
             std::string(field_name) + " is negative (" + std::to_string(summary_offset) + ")");
        return;
    }
    const bool summary_present = summary_offset != 0;
    if (present != summary_present) {
        warn(diagnostics, section,
             std::string(field_name) + " presence disagrees with the parsed section state");
    } else if (present && section_offset != static_cast<std::uint64_t>(summary_offset)) {
        warn(diagnostics, section,
             std::string(field_name) + " offset does not match the parsed section offset");
    }
}

/** Warns when a summary collection count does not match parsed entry count. */
void check_count(Diagnostics& diagnostics, const char* field_name, std::int64_t declared,
                 std::size_t actual) {
    if (declared != static_cast<std::int64_t>(actual)) {
        warn(diagnostics, kCountSection,
             std::string(field_name) + " is " + std::to_string(declared) + " but the parsed " +
                 "section contains " + std::to_string(actual) + " entries (stale count)");
    }
}

/** Validates editor package metadata entries, duplicates and removed objects. */
void validate_metadata(const Package& package, const std::set<std::string>& current_objects,
                       Diagnostics& diagnostics) {
    const MetadataSection& metadata = package.metadata;
    check_presence(diagnostics, kMetadataSection, "MetaDataOffset", metadata.present,
                   metadata.offset, package.summary.metadata_offset);
    if (!metadata.present && (!metadata.object_entries.empty() || !metadata.root_entries.empty())) {
        warn(diagnostics, kMetadataSection,
             "Package metadata entries are parsed while the section is absent");
    }
    if (metadata.present && metadata.object_entries.empty() && metadata.root_entries.empty()) {
        warn(diagnostics, kMetadataSection,
             "Package metadata section is present but contains no object or root entries "
             "(stale or emptied editor metadata)");
    }

    std::set<std::string> seen_object_paths;
    for (std::size_t index = 0U; index < metadata.object_entries.size(); ++index) {
        const MetadataObjectEntry& entry = metadata.object_entries[index];
        const std::string formatted = c_api_detail::format_soft_object_path(package,
                                                                             entry.object_path);
        const std::string normalized = normalize_object_path(formatted);
        if (!normalized.empty()) {
            if (!seen_object_paths.insert(normalized).second) {
                warn(diagnostics, kMetadataSection,
                     "Duplicate package metadata object entry for path '" + formatted +
                         "' at entry " + std::to_string(index));
            }
            const std::string identity = object_identity(formatted);
            if (!identity.empty() && current_objects.find(identity) == current_objects.end()) {
                warn(diagnostics, kMetadataSection,
                     "Package metadata object path '" + formatted + "' at entry " +
                         std::to_string(index) +
                         " does not match any current import or export (removed object)");
            }
        }
        if (entry.soft_object_path_index >= 0) {
            if (static_cast<std::size_t>(entry.soft_object_path_index) >=
                package.soft_object_paths.entries.size()) {
                warn(diagnostics, kMetadataSection,
                     "Package metadata object entry " + std::to_string(index) +
                         " references soft object path index " +
                         std::to_string(entry.soft_object_path_index) +
                         " outside the soft object path table");
            } else if (!(package.soft_object_paths.entries[static_cast<std::size_t>(
                             entry.soft_object_path_index)] == entry.object_path)) {
                warn(diagnostics, kMetadataSection,
                     "Package metadata object entry " + std::to_string(index) +
                         " differs from its indexed soft object path table entry");
            }
        }
        std::set<std::pair<std::int32_t, std::int32_t>> seen_tags;
        for (std::size_t tag_index = 0U; tag_index < entry.tags.size(); ++tag_index) {
            const NameRef& key = entry.tags[tag_index].key;
            if (!seen_tags.emplace(key.index, key.number).second) {
                warn(diagnostics, kMetadataSection,
                     "Duplicate package metadata tag key at object entry " +
                         std::to_string(index) + " tag " + std::to_string(tag_index));
            }
        }
    }

    std::set<std::pair<std::int32_t, std::int32_t>> seen_root_keys;
    for (std::size_t index = 0U; index < metadata.root_entries.size(); ++index) {
        const NameRef& key = metadata.root_entries[index].key;
        if (!seen_root_keys.emplace(key.index, key.number).second) {
            warn(diagnostics, kMetadataSection,
                 "Duplicate package metadata root key at root entry " + std::to_string(index));
        }
    }
}

/** Validates gatherable text counts and present/empty offsets. */
void validate_gatherable_text(const Package& package, Diagnostics& diagnostics) {
    const GatherableTextSection& gatherable = package.gatherable_text;
    const std::int64_t declared = package.summary.gatherable_text_data_count;
    check_count(diagnostics, "GatherableTextDataCount", declared, gatherable.entries.size());
    const std::int64_t summary_offset = package.summary.gatherable_text_data_offset;
    if (gatherable.present) {
        if (summary_offset <= 0) {
            warn(diagnostics, kGatherableSection,
                 "Gatherable text section is present but GatherableTextDataOffset is not positive");
        } else if (gatherable.offset != static_cast<std::uint64_t>(summary_offset)) {
            warn(diagnostics, kGatherableSection,
                 "Gatherable text section offset does not match GatherableTextDataOffset");
        }
        if (gatherable.entries.empty()) {
            warn(diagnostics, kGatherableSection,
                 "Gatherable text section is present but contains no entries");
        }
    } else if (summary_offset != 0 || declared != 0 || !gatherable.entries.empty()) {
        warn(diagnostics, kGatherableSection,
             "Gatherable text summary fields or entries are present while the section is absent");
    }
}

/** Validates searchable-name duplicates, offsets and package-index bounds. */
void validate_searchable_names(const Package& package, Diagnostics& diagnostics) {
    const SearchableNamesSection& section = package.searchable_names;
    check_presence(diagnostics, kSearchableSection, "SearchableNamesOffset", section.present,
                   section.offset, package.summary.searchable_names_offset);
    if (!section.present && !section.entries.empty()) {
        warn(diagnostics, kSearchableSection,
             "Searchable names entries are parsed while the section is absent");
    }
    if (section.present && section.entries.empty()) {
        warn(diagnostics, kSearchableSection,
             "Searchable names section is present but contains no map entries "
             "(stale or emptied editor metadata)");
    }
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.entries().size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.entries().size());
    std::set<std::int32_t> seen_indices;
    for (std::size_t index = 0U; index < section.entries.size(); ++index) {
        const SearchableNameEntry& entry = section.entries[index];
        if (!seen_indices.insert(entry.package_index).second) {
            warn(diagnostics, kSearchableSection,
                 "Duplicate searchable names entry for package index " +
                     std::to_string(entry.package_index));
        }
        const PackageIndexClassification classification =
            classify_package_index(entry.package_index, export_count, import_count);
        if (!classification.valid) {
            warn(diagnostics, kSearchableSection,
                 "Searchable names entry " + std::to_string(index) +
                     " references out-of-range package index " +
                     std::to_string(entry.package_index));
        }
        std::set<std::pair<std::int32_t, std::int32_t>> seen_names;
        for (std::size_t name_index = 0U; name_index < entry.names.size(); ++name_index) {
            const NameRef& name = entry.names[name_index];
            if (!seen_names.emplace(name.index, name.number).second) {
                warn(diagnostics, kSearchableSection,
                     "Duplicate searchable name reference at map entry " + std::to_string(index) +
                         " name " + std::to_string(name_index));
            }
        }
    }
}

/** Builds the current-object path for one thumbnail table entry. */
std::string thumbnail_object_path(const Package& package, const ThumbnailTableEntry& entry) {
    const std::string relative = entry.object_path_without_package_name.to_utf8();
    if (relative.empty() || relative.front() == '/') {
        return relative;
    }
    const std::string package_name = package.summary.package_name.to_utf8();
    if (package_name.empty()) {
        return relative;
    }
    std::string result = package_name;
    result.push_back('/');
    result += relative;
    return result;
}

/** Validates thumbnail present/empty state, duplicates and stale object paths. */
void validate_thumbnails(const Package& package, const std::set<std::string>& current_objects,
                         Diagnostics& diagnostics) {
    const ThumbnailSection& section = package.thumbnails;
    check_presence(diagnostics, kThumbnailSection, "ThumbnailTableOffset", section.present,
                   section.offset, package.summary.thumbnail_table_offset);
    if (!section.present && !section.entries.empty()) {
        warn(diagnostics, kThumbnailSection,
             "Thumbnail entries are parsed while the section is absent");
    }
    if (section.present && section.entries.empty()) {
        warn(diagnostics, kThumbnailSection,
             "Thumbnail section is present but the table has no entries "
             "(stale or emptied editor metadata)");
    }
    if (section.present && package.thumbnail_payload_ranges.size() != section.entries.size()) {
        warn(diagnostics, kThumbnailSection,
             "Thumbnail payload range count does not match thumbnail entry count");
    }
    std::set<std::string> seen_paths;
    for (std::size_t index = 0U; index < section.entries.size(); ++index) {
        const std::string path = thumbnail_object_path(package, section.entries[index]);
        const std::string normalized = normalize_object_path(path);
        if (normalized.empty()) {
            continue;
        }
        if (!seen_paths.insert(normalized).second) {
            warn(diagnostics, kThumbnailSection,
                 "Duplicate thumbnail entry for object path '" + path + "'");
        }
        const std::string identity = object_identity(path);
        if (!identity.empty() && current_objects.find(identity) == current_objects.end()) {
            warn(diagnostics, kThumbnailSection,
                 "Thumbnail entry " + std::to_string(index) + " object path '" + path +
                     "' does not match any current import or export (removed object)");
        }
    }
}

/** Validates one registry TBitArray against expected table count and word count. */
void validate_registry_bits(Diagnostics& diagnostics, const char* name, const BitArray& bits,
                            std::size_t expected_bits) {
    if (bits.num_bits < 0) {
        warn(diagnostics, kRegistrySection,
             std::string(name) + " TBitArray has negative bit count");
        return;
    }
    if (static_cast<std::size_t>(bits.num_bits) != expected_bits) {
        warn(diagnostics, kRegistrySection,
             std::string(name) + " TBitArray bit count " + std::to_string(bits.num_bits) +
                 " does not match table count " + std::to_string(expected_bits) +
                 " (stale registry count)");
    }
    const std::size_t expected_words =
        (static_cast<std::size_t>(bits.num_bits) + 31U) / 32U;
    if (bits.words.size() != expected_words) {
        warn(diagnostics, kRegistrySection,
             std::string(name) + " TBitArray word count does not match its bit count");
    }
}

/** Validates asset registry offsets, objects, tags and dependency metadata. */
void validate_registry(const Package& package, const std::set<std::string>& current_objects,
                       Diagnostics& diagnostics) {
    const AssetRegistrySection& registry = package.asset_registry;
    check_presence(diagnostics, kRegistrySection, "AssetRegistryDataOffset", registry.present,
                   registry.offset, package.summary.asset_registry_data_offset);
    if (!registry.present && !registry.objects.empty()) {
        warn(diagnostics, kRegistrySection,
             "Asset registry objects are parsed while the section is absent");
    }

    std::set<std::string> seen_paths;
    for (std::size_t index = 0U; index < registry.objects.size(); ++index) {
        const RegistryObjectEntry& object = registry.objects[index];
        const std::string path = object.object_path.to_utf8();
        const std::string normalized = normalize_object_path(path);
        if (!normalized.empty()) {
            if (!seen_paths.insert(normalized).second) {
                warn(diagnostics, kRegistrySection,
                     "Duplicate asset registry object path '" + path + "'");
            }
            const std::string identity = object_identity(path);
            if (!identity.empty() && current_objects.find(identity) == current_objects.end()) {
                warn(diagnostics, kRegistrySection,
                     "Asset registry object path '" + path + "' does not match any current " +
                         "import or export (removed object)");
            }
        }
        std::set<std::string> seen_tags;
        for (std::size_t tag_index = 0U; tag_index < object.tags.size(); ++tag_index) {
            const std::string key = object.tags[tag_index].key.to_utf8();
            if (!seen_tags.insert(key).second) {
                warn(diagnostics, kRegistrySection,
                     "Duplicate asset registry tag key '" + key + "' at object " +
                         std::to_string(index));
            }
        }
    }

    const RegistryDependencyData& dependency = registry.dependency;
    const bool dependency_offset_absent = registry.dependency_data_offset < 0;
    if (registry.has_dependency_offset_field) {
        if (dependency_offset_absent) {
            if (dependency.present) {
                warn(diagnostics, kRegistrySection,
                     "Asset registry dependency record is present while DependencyDataOffset "
                     "is absent");
            }
        } else if (!dependency.present) {
            warn(diagnostics, kRegistrySection,
                 "Asset registry DependencyDataOffset is present but the record was not parsed");
        } else if (dependency.offset !=
                   static_cast<std::uint64_t>(registry.dependency_data_offset)) {
            warn(diagnostics, kRegistrySection,
                 "Asset registry dependency record offset does not match DependencyDataOffset");
        }
    } else {
        if (!dependency_offset_absent) {
            warn(diagnostics, kRegistrySection,
                 "Asset registry DependencyDataOffset value is meaningful while the version "
                 "gate omits the field");
        }
        if (dependency.present) {
            warn(diagnostics, kRegistrySection,
                 "Asset registry dependency record is present while its offset field is absent");
        }
    }
    if (dependency.present) {
        validate_registry_bits(diagnostics, "registry-import-used-in-game",
                               dependency.import_used_in_game,
                               package.imports.entries().size());
        validate_registry_bits(diagnostics, "registry-soft-package-used-in-game",
                               dependency.soft_package_used_in_game,
                               package.soft_package_references.references.size());
        std::set<std::pair<std::int32_t, std::int32_t>> seen_extra;
        for (std::size_t index = 0U; index < dependency.extra_package_dependencies.size();
             ++index) {
            const ExtraPackageDependency& extra = dependency.extra_package_dependencies[index];
            if (!seen_extra.emplace(extra.name.index, extra.name.number).second) {
                warn(diagnostics, kRegistrySection,
                     "Duplicate asset registry extra package dependency at entry " +
                         std::to_string(index));
            }
            if ((extra.flags & ~kKnownExtraDependencyFlags) != 0U) {
                warn(diagnostics, kRegistrySection,
                     "Asset registry extra package dependency at entry " +
                         std::to_string(index) + " has unknown flag bits preserved");
            }
        }
    } else if (!dependency.extra_package_dependencies.empty()) {
        warn(diagnostics, kRegistrySection,
             "Asset registry extra package dependencies exist while the dependency record "
             "is absent");
    }
}

} // namespace

void validate_editor_metadata_consistency(const Package& package, Diagnostics& diagnostics) {
    check_count(diagnostics, "SoftObjectPathsCount", package.summary.soft_object_paths_count,
                package.soft_object_paths.entries.size());
    check_count(diagnostics, "SoftPackageReferencesCount",
                package.summary.soft_package_references_count,
                package.soft_package_references.references.size());
    check_count(diagnostics, "ImportTypeHierarchiesCount",
                package.summary.import_type_hierarchies_count,
                package.import_type_hierarchies.entries.size());

    const std::set<std::string> current_objects = collect_current_object_identities(package);
    validate_metadata(package, current_objects, diagnostics);
    validate_gatherable_text(package, diagnostics);
    validate_searchable_names(package, diagnostics);
    validate_thumbnails(package, current_objects, diagnostics);
    validate_registry(package, current_objects, diagnostics);
}

} // namespace libuasset
