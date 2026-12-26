#include "validation/semantic_consistency_validation.h"

#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "blueprint/blueprint_reflected.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"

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
        const std::string formatted =
            c_api_detail::format_soft_object_path(package, entry.object_path);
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
            } else if (!(package.soft_object_paths
                             .entries[static_cast<std::size_t>(entry.soft_object_path_index)] ==
                         entry.object_path)) {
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
                     "Duplicate package metadata tag key at object entry " + std::to_string(index) +
                         " tag " + std::to_string(tag_index));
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
    const std::size_t expected_words = (static_cast<std::size_t>(bits.num_bits) + 31U) / 32U;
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
                               dependency.import_used_in_game, package.imports.entries().size());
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
                     "Asset registry extra package dependency at entry " + std::to_string(index) +
                         " has unknown flag bits preserved");
            }
        }
    } else if (!dependency.extra_package_dependencies.empty()) {
        warn(diagnostics, kRegistrySection,
             "Asset registry extra package dependencies exist while the dependency record "
             "is absent");
    }
}

/** Records one property GUID semantic anomaly through the shared policy. */
Status record_guid_anomaly(Package& package, ValidationMode mode, std::string message,
                           std::uint64_t offset, std::string path, std::string limit) {
    Diagnostic diagnostic;
    diagnostic.severity = Severity::warning;
    diagnostic.category = ErrorCategory::malformed_property;
    diagnostic.message = std::move(message);
    diagnostic.section = "property-values";
    diagnostic.has_offset = true;
    diagnostic.offset = offset;
    diagnostic.path = std::move(path);
    diagnostic.limit = std::move(limit);
    return retain_semantic_warning(package, mode, std::move(diagnostic));
}

/** Reports whether an export's own class is a generated-class object kind. */
bool is_generated_class_export(const Package& package, std::size_t export_index) {
    if (export_index >= package.exports.entries().size()) {
        return false;
    }
    const std::uint32_t kind = blueprint_reflected::classify_object_path(
        package, package.exports.entries()[export_index].class_index);
    return kind == UASSET_BLUEPRINT_OBJECT_BLUEPRINT_GENERATED_CLASS ||
           kind == UASSET_BLUEPRINT_OBJECT_ANIM_BP_GENERATED_CLASS ||
           kind == UASSET_BLUEPRINT_OBJECT_WIDGET_BP_GENERATED_CLASS;
}

} // namespace

bool is_semantic_validation_section(std::string_view section) noexcept {
    return section == "property-values" || section == "property-convert" ||
           section == "object-graph" || section == "package-metadata" ||
           section == "asset-registry" || section == "gatherable-text" ||
           section == "searchable-names" || section == "thumbnails" ||
           section == "semantic-consistency" || section == "soft-dependencies";
}

Diagnostic escalate_semantic_diagnostic(const Diagnostic& diagnostic) {
    Diagnostic escalated = diagnostic;
    escalated.severity = Severity::error;
    escalated.no_output = true;
    if (escalated.category == ErrorCategory::none) {
        if (escalated.section == "property-values" || escalated.section == "property-convert") {
            escalated.category = ErrorCategory::malformed_property;
        } else if (escalated.section == "soft-dependencies") {
            escalated.category = ErrorCategory::schema_unresolved;
        } else {
            escalated.category = ErrorCategory::malformed_structure;
        }
    }
    if (escalated.limit.empty()) {
        escalated.limit = "strict-semantic";
    }
    if (escalated.path.empty()) {
        escalated.path = escalated.section;
    }
    return escalated;
}

Error error_from_semantic_diagnostic(const Diagnostic& diagnostic) {
    const Diagnostic escalated = escalate_semantic_diagnostic(diagnostic);
    Error error;
    error.category = escalated.category;
    error.message = escalated.message;
    error.section = escalated.section;
    error.offset = escalated.offset;
    error.has_offset = escalated.has_offset;
    error.path = escalated.path;
    error.limit = escalated.limit;
    error.no_output = true;
    return error;
}

bool is_semantic_warning(const Diagnostic& diagnostic) noexcept {
    return diagnostic.severity == Severity::warning &&
           is_semantic_validation_section(diagnostic.section);
}

std::optional<Diagnostic> apply_semantic_validation_policy(const Diagnostic& diagnostic,
                                                           ValidationMode mode) {
    if (!is_semantic_warning(diagnostic)) {
        return diagnostic;
    }
    if (mode == ValidationMode::suppress_warnings) {
        return std::nullopt;
    }
    if (mode == ValidationMode::strict) {
        return escalate_semantic_diagnostic(diagnostic);
    }
    return diagnostic;
}

Status retain_semantic_warning(Package& package, ValidationMode mode, Diagnostic diagnostic) {
    if (mode == ValidationMode::strict) {
        return std::unexpected(error_from_semantic_diagnostic(diagnostic));
    }
    Diagnostics& destination = mode == ValidationMode::suppress_warnings
                                   ? package.suppressed_diagnostics
                                   : package.diagnostics;
    destination.items().push_back(std::move(diagnostic));
    return {};
}

void suppress_published_semantic_warnings(Package& package) {
    std::vector<Diagnostic> published;
    std::vector<Diagnostic>& source = package.diagnostics.items();
    published.reserve(source.size());
    for (Diagnostic& diagnostic : source) {
        if (is_semantic_warning(diagnostic)) {
            package.suppressed_diagnostics.items().push_back(std::move(diagnostic));
        } else {
            published.push_back(std::move(diagnostic));
        }
    }
    source = std::move(published);
}

std::string fold_property_field_name(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (char character : text) {
        result.push_back(character >= 'A' && character <= 'Z'
                             ? static_cast<char>(character + ('a' - 'A'))
                             : character);
    }
    return result;
}

std::array<std::uint8_t, 16U> serialized_guid_bytes(const Guid& guid) noexcept {
    std::array<std::uint8_t, 16U> out{};
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0; word < 4U; ++word) {
        for (std::size_t byte = 0; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>((words[word] >> (byte * 8U)) & 0xFFU);
        }
    }
    return out;
}

std::optional<std::size_t> generated_class_schema_owner(const Package& package,
                                                        std::size_t export_index) {
    if (is_generated_class_export(package, export_index)) {
        return export_index;
    }
    if (export_index >= package.exports.entries().size()) {
        return std::nullopt;
    }
    const ExportEntry& entry = package.exports.entries()[export_index];
    if (entry.class_index <= 0) {
        return std::nullopt;
    }
    const std::size_t owner = static_cast<std::size_t>(entry.class_index - 1);
    if (owner < package.exports.entries().size() && is_generated_class_export(package, owner)) {
        return owner;
    }
    return std::nullopt;
}

Status collect_property_schema_map(Package& package, ValidationMode mode,
                                   const std::string& tag_path, std::uint64_t tag_offset,
                                   const DecodedPropertyValue& decoded,
                                   PropertySchemaEvidence& out_schema) {
    std::vector<blueprint_reflected::GuidMapEntry> entries;
    if (!blueprint_reflected::extract_guid_map(decoded, entries)) {
        return {};
    }
    for (const blueprint_reflected::GuidMapEntry& entry : entries) {
        const std::string field_key = fold_property_field_name(entry.name_text);
        if (field_key.empty()) {
            continue;
        }
        const std::array<std::uint8_t, 16U> guid_key = serialized_guid_bytes(entry.guid);
        const std::map<std::string, std::array<std::uint8_t, 16U>>::const_iterator name_match =
            out_schema.name_to_guid.find(field_key);
        if (name_match != out_schema.name_to_guid.end() && !(name_match->second == guid_key)) {
            const Status status =
                record_guid_anomaly(package, mode,
                                    "Authoritative PropertyGuids map maps property '" +
                                        entry.name_text + "' to conflicting GUIDs",
                                    tag_offset, tag_path, "schema-name-guid-conflict");
            if (!status) {
                return status;
            }
        } else if (name_match == out_schema.name_to_guid.end()) {
            out_schema.name_to_guid.emplace(field_key, guid_key);
        }
        const std::map<std::array<std::uint8_t, 16U>, std::string>::const_iterator guid_match =
            out_schema.guid_to_name.find(guid_key);
        if (guid_match != out_schema.guid_to_name.end() && guid_match->second != field_key) {
            const Status status = record_guid_anomaly(
                package, mode,
                "Authoritative PropertyGuids map maps one GUID to conflicting property names '" +
                    guid_match->second + "' and '" + field_key + "'",
                tag_offset, tag_path, "schema-guid-name-conflict");
            if (!status) {
                return status;
            }
        } else if (guid_match == out_schema.guid_to_name.end()) {
            out_schema.guid_to_name.emplace(guid_key, field_key);
        }
    }
    return {};
}

/** Resolved GUID-to-schema-field observation used for conflict detection. */
struct ResolvedGuidObservation {
    /** Folded canonical schema field identity, stored name and first path. */
    std::string field_key;
    std::string name_text;
    std::string path;
};

Status
validate_property_guid_observations(Package& package, ValidationMode mode,
                                    const std::map<std::size_t, PropertySchemaEvidence>& schemas,
                                    const std::vector<PropertyGuidObservation>& observations) {
    std::map<std::size_t, std::map<std::array<std::uint8_t, 16U>, ResolvedGuidObservation>>
        resolved_by_owner;
    for (const PropertyGuidObservation& observation : observations) {
        if (!observation.owner_class.has_value()) {
            continue;
        }
        const std::map<std::size_t, PropertySchemaEvidence>::const_iterator schema_iter =
            schemas.find(*observation.owner_class);
        if (schema_iter == schemas.end()) {
            continue;
        }
        const PropertySchemaEvidence& schema = schema_iter->second;
        bool has_identity = false;
        bool schema_guid_mismatch = false;
        std::string identity;
        // A matching schema GUID takes precedence over a renamed stored name so
        // a historical tag remains bound even when the old name was later reused.
        const std::map<std::array<std::uint8_t, 16U>, std::string>::const_iterator guid_match =
            schema.guid_to_name.find(observation.guid_key);
        if (guid_match != schema.guid_to_name.end()) {
            has_identity = true;
            identity = guid_match->second;
        } else {
            const std::map<std::string, std::array<std::uint8_t, 16U>>::const_iterator name_match =
                schema.name_to_guid.find(observation.field_key);
            if (name_match != schema.name_to_guid.end()) {
                has_identity = true;
                identity = observation.field_key;
                schema_guid_mismatch = !(name_match->second == observation.guid_key);
            }
        }
        if (!has_identity) {
            continue;
        }
        std::map<std::array<std::uint8_t, 16U>, ResolvedGuidObservation>& resolved =
            resolved_by_owner[*observation.owner_class];
        const std::map<std::array<std::uint8_t, 16U>, ResolvedGuidObservation>::const_iterator
            existing = resolved.find(observation.guid_key);
        if (existing == resolved.end()) {
            resolved.emplace(
                observation.guid_key,
                ResolvedGuidObservation{identity, observation.name_text, observation.path});
        } else if (existing->second.field_key != identity) {
            const Status status = record_guid_anomaly(
                package, mode,
                "Duplicate property GUID preserved for property '" + observation.name_text +
                    "' with conflicting schema field identity (also used for property '" +
                    existing->second.name_text + "' at " + existing->second.path + ")",
                observation.offset, observation.path, "unique-property-guid");
            if (!status) {
                return status;
            }
        }
        if (schema_guid_mismatch) {
            const Status status = record_guid_anomaly(
                package, mode,
                "Property GUID preserved for property '" + observation.name_text +
                    "' conflicts with the authoritative PropertyGuids schema mapping",
                observation.offset, observation.path, "schema-property-guid");
            if (!status) {
                return status;
            }
        }
    }
    return {};
}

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
