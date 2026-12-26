#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <string>

#include "package/package.h"

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

/** Serialized localization metadata array type discriminator. */
constexpr std::int32_t kLocMetadataTypeArray = 3;
/** Serialized localization metadata object type discriminator. */
constexpr std::int32_t kLocMetadataTypeObject = 4;
/** Serialized size of an offset-table FourCC field. */
constexpr std::size_t kFourCCSize = 4U;
/** Error section for metadata accessor failures. */
constexpr const char* GSection = "metadata-accessors";

/**
 * Resolves a metadata NameRef to a UTF-8 string.
 *
 * @param package Package whose name table is used.
 * @param reference Name reference to resolve.
 * @param out Receives the resolved text.
 * @return Empty Status or malformed_structure Error.
 */
libuasset::Status resolve_metadata_name(const libuasset::Package& package,
                                        const libuasset::NameRef& reference, std::string& out) {
    libuasset::ValueResult<std::string> resolved = libuasset::resolve_name_ref(package, reference);
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    out = std::move(*resolved);
    return {};
}

/**
 * Resolves a gatherable text localization metadata root object.
 *
 * @param package Package containing gatherable text entries.
 * @param text_index Gatherable text entry index.
 * @param context_index Context index for context slots.
 * @param slot Metadata object location.
 * @return Root object pointer or invalid_argument Error.
 */
libuasset::ValueResult<const libuasset::LocMetadataObject*>
resolve_loc_metadata_root(const libuasset::Package& package, std::uint32_t text_index,
                          std::uint32_t context_index,
                          std::underlying_type_t<uasset_loc_metadata_slot> slot_bits) {
    using SlotUnderlying = std::underlying_type_t<uasset_loc_metadata_slot>;
    const std::vector<libuasset::GatherableTextData>& entries = package.gatherable_text.entries;
    if (text_index >= entries.size()) {
        return std::unexpected(libuasset::make_error(ErrorCategory::invalid_argument,
                                                     "Gatherable text index is out of range"));
    }
    const libuasset::GatherableTextData& entry = entries[text_index];
    if (slot_bits == static_cast<SlotUnderlying>(UASSET_LOC_METADATA_SOURCE)) {
        return &entry.source_metadata;
    }
    if (slot_bits != static_cast<SlotUnderlying>(UASSET_LOC_METADATA_CONTEXT_INFO) &&
        slot_bits != static_cast<SlotUnderlying>(UASSET_LOC_METADATA_CONTEXT_KEY)) {
        return std::unexpected(libuasset::make_error(ErrorCategory::invalid_argument,
                                                     "Localization metadata slot is invalid"));
    }
    if (context_index >= entry.contexts.size()) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::invalid_argument, "Gatherable text context index is out of range"));
    }
    const libuasset::TextSourceSiteContext& context = entry.contexts[context_index];
    if (slot_bits == static_cast<SlotUnderlying>(UASSET_LOC_METADATA_CONTEXT_INFO)) {
        return &context.info_metadata;
    }
    return &context.key_metadata;
}

/**
 * Fills a public localization metadata node summary.
 *
 * @param out_info Destination summary structure.
 * @param type Serialized metadata type discriminator.
 * @param bool_value Boolean payload value.
 * @param entry_count Number of object entries.
 * @param element_count Number of array elements.
 */
void fill_loc_metadata_info(uasset_loc_metadata_value_info* out_info, std::int32_t type,
                            bool bool_value, std::size_t entry_count, std::size_t element_count) {
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->struct_size = static_cast<std::uint32_t>(sizeof(uasset_loc_metadata_value_info));
    out_info->type = type;
    out_info->bool_value = bool_value ? 1U : 0U;
    out_info->entry_count = static_cast<std::uint32_t>(entry_count);
    out_info->element_count = static_cast<std::uint32_t>(element_count);
}

/**
 * Returns the asset registry dependency bitset selected by kind.
 *
 * @param package Package containing asset registry dependency data.
 * @param kind Bitset selector.
 * @return BitArray pointer or nullptr for invalid kind.
 */
const libuasset::BitArray*
select_registry_bitset(const libuasset::Package& package,
                       std::underlying_type_t<uasset_asset_registry_bitset> kind_bits) {
    using BitsetUnderlying = std::underlying_type_t<uasset_asset_registry_bitset>;
    switch (kind_bits) {
    case static_cast<BitsetUnderlying>(UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME):
        return &package.asset_registry.dependency.import_used_in_game;
    case static_cast<BitsetUnderlying>(UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME):
        return &package.asset_registry.dependency.soft_package_used_in_game;
    default:
        return nullptr;
    }
}

} // namespace

extern "C" {

uint32_t uasset_package_gatherable_text_count(uasset_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.gatherable_text.entries.size());
}

uasset_status uasset_package_get_gatherable_text_entry(uasset_package* package, uint32_t index,
                                               uasset_gatherable_text_info* out_info,
                                               uasset_string* out_namespace,
                                               uasset_string* out_source_string, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected gatherable text entry read failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr || out_namespace == nullptr ||
                out_source_string == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::GatherableTextData>& entries =
                package->package.gatherable_text.entries;
            if (index >= entries.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Gatherable text index is out of range");
            }
            const libuasset::GatherableTextData& entry = entries[index];
            uasset_gatherable_text_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.context_count = static_cast<std::uint32_t>(entry.contexts.size());
            info.source_metadata_entry_count =
                static_cast<std::uint32_t>(entry.source_metadata.entries.size());
            const std::string namespace_text = entry.namespace_name.to_utf8();
            const std::string source_text = entry.source_string.to_utf8();
            const uasset_status status = make_uasset_strings(
                {{&namespace_text, out_namespace}, {&source_text, out_source_string}}, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = info;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_gatherable_text_context(uasset_package* package, uint32_t entry_index,
                                                 uint32_t context_index,
                                                 uasset_gatherable_text_context_info* out_info,
                                                 uasset_string* out_key_name,
                                                 uasset_string* out_site_description,
                                                 uasset_string* out_dev_notes, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected gatherable text context read failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr || out_key_name == nullptr ||
                out_site_description == nullptr || out_dev_notes == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::GatherableTextData>& entries =
                package->package.gatherable_text.entries;
            if (entry_index >= entries.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Gatherable text index is out of range");
            }
            const std::vector<libuasset::TextSourceSiteContext>& contexts =
                entries[entry_index].contexts;
            if (context_index >= contexts.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Gatherable text context index is out of range");
            }
            const libuasset::TextSourceSiteContext& context = contexts[context_index];
            uasset_gatherable_text_context_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.info_metadata_entry_count =
                static_cast<std::uint32_t>(context.info_metadata.entries.size());
            info.key_metadata_entry_count =
                static_cast<std::uint32_t>(context.key_metadata.entries.size());
            info.is_editor_only = context.is_editor_only ? 1U : 0U;
            info.is_optional = context.is_optional ? 1U : 0U;
            info.has_dev_notes = context.has_dev_notes ? 1U : 0U;
            const std::string key_name = context.key_name.to_utf8();
            const std::string site_description = context.site_description.to_utf8();
            const std::string dev_notes =
                context.has_dev_notes ? context.dev_notes.to_utf8() : std::string();
            const uasset_status status = make_uasset_strings({{&key_name, out_key_name},
                                                      {&site_description, out_site_description},
                                                      {&dev_notes, out_dev_notes}},
                                                     error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = info;
            return UASSET_OK;
        });
}

uint32_t uasset_package_import_type_hierarchy_count(uasset_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.import_type_hierarchies.entries.size());
}

uasset_status uasset_package_get_import_type_hierarchy_entry(uasset_package* package, uint32_t index,
                                                     int32_t* out_package_index,
                                                     uint32_t* out_super_type_count,
                                                     uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected import type hierarchy entry read failure", [&]() -> uasset_status {
            if (package == nullptr || out_package_index == nullptr ||
                out_super_type_count == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::ImportTypeHierarchyEntry>& entries =
                package->package.import_type_hierarchies.entries;
            if (index >= entries.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Import type hierarchy index is out of range");
            }
            *out_package_index = entries[index].package_index;
            *out_super_type_count = static_cast<uint32_t>(entries[index].super_types.size());
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_import_type_resource(uasset_package* package, uint32_t entry_index,
                                              uint32_t resource_index, uasset_string* out_type_name,
                                              uasset_string* out_package_name,
                                              uasset_string* out_class_name,
                                              uasset_string* out_class_package_name, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected import type resource read failure", [&]() -> uasset_status {
            if (package == nullptr || out_type_name == nullptr || out_package_name == nullptr ||
                out_class_name == nullptr || out_class_package_name == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            const std::vector<libuasset::ImportTypeHierarchyEntry>& entries =
                package->package.import_type_hierarchies.entries;
            if (entry_index >= entries.size() ||
                resource_index >= entries[entry_index].super_types.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Import type resource index is out of range");
            }
            const libuasset::TypeResource& resource =
                entries[entry_index].super_types[resource_index];
            std::string type_name;
            std::string package_name;
            std::string class_name;
            std::string class_package_name;
            libuasset::Status status =
                resolve_metadata_name(package->package, resource.type_name, type_name);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            status = resolve_metadata_name(package->package, resource.package_name, package_name);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            status = resolve_metadata_name(package->package, resource.class_name, class_name);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            status = resolve_metadata_name(package->package, resource.class_package_name,
                                           class_package_name);
            if (!status) {
                set_error(error, status.error());
                return status_from_category(status.error().category);
            }
            return make_uasset_strings({{&type_name, out_type_name},
                                    {&package_name, out_package_name},
                                    {&class_name, out_class_name},
                                    {&class_package_name, out_class_package_name}},
                                   error);
        });
}

uint32_t uasset_package_offset_table_row_count(uasset_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.offset_table.rows.size());
}

uasset_status uasset_package_get_offset_table_row(uasset_package* package, uint32_t index,
                                          uasset_offset_table_row_info* out_info, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected offset table row read failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output info must be non-NULL");
            }
            const std::vector<libuasset::OffsetTableRow>& rows = package->package.offset_table.rows;
            if (index >= rows.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Offset table row index is out of range");
            }
            const libuasset::OffsetTableRow& row = rows[index];
            uasset_offset_table_row_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            for (std::size_t byte_index = 0U; byte_index < kFourCCSize; ++byte_index) {
                info.fourcc[byte_index] = static_cast<std::uint8_t>(row.fourcc[byte_index]);
            }
            info.reserved_field = row.reserved;
            info.offset = row.offset;
            info.size = row.size;
            *out_info = info;
            return UASSET_OK;
        });
}

uint32_t uasset_package_offset_table_range_count(uasset_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.offset_table.table_ranges.size());
}

uasset_status uasset_package_get_offset_table_range(uasset_package* package, uint32_t index,
                                            uasset_offset_table_range_info* out_info, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected offset table range read failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output info must be non-NULL");
            }
            const std::vector<libuasset::OffsetTableRange>& ranges =
                package->package.offset_table.table_ranges;
            if (index >= ranges.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Offset table range index is out of range");
            }
            uasset_offset_table_range_info result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.offset = ranges[index].offset;
            result.end = ranges[index].end;
            *out_info = result;
            return UASSET_OK;
        });
}

uint32_t uasset_package_offset_table_nested_offset_count(uasset_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.offset_table.table_offsets.size());
}

uasset_status uasset_package_get_offset_table_nested_offset(uasset_package* package, uint32_t index,
                                                    uint64_t* out_offset, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected offset table nested offset read failure", [&]() -> uasset_status {
            if (package == nullptr || out_offset == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointer must be non-NULL");
            }
            const std::vector<std::uint64_t>& offsets = package->package.offset_table.table_offsets;
            if (index >= offsets.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Offset table nested offset index is out of range");
            }
            *out_offset = offsets[index];
            return UASSET_OK;
        });
}

uint32_t uasset_package_preload_dependency_count(uasset_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.preload_dependencies.size());
}

uasset_status uasset_package_get_preload_dependency(uasset_package* package, uint32_t index,
                                            int32_t* out_package_index, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected preload dependency read failure", [&]() -> uasset_status {
            if (package == nullptr || out_package_index == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointer must be non-NULL");
            }
            if (index >= package->package.preload_dependencies.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Preload dependency index is out of range");
            }
            *out_package_index = package->package.preload_dependencies[index];
            return UASSET_OK;
        });
}

uint32_t uasset_package_asset_registry_bitset_word_count(uasset_package* package,
                                                     uasset_asset_registry_bitset kind) {
    if (package == nullptr) {
        return 0U;
    }
    const libuasset::BitArray* bits =
        select_registry_bitset(package->package, enum_storage_bits(kind));
    if (bits == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(bits->words.size());
}

uasset_status uasset_package_get_asset_registry_bitset_word(uasset_package* package,
                                                    uasset_asset_registry_bitset kind,
                                                    uint32_t word_index, uint32_t* out_word,
                                                    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected asset registry bitset word read failure", [&]() -> uasset_status {
            if (package == nullptr || out_word == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointer must be non-NULL");
            }
            const libuasset::BitArray* bits =
                select_registry_bitset(package->package, enum_storage_bits(kind));
            if (bits == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Asset registry bitset kind is invalid");
            }
            if (word_index >= bits->words.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Asset registry bitset word index is out of range");
            }
            *out_word = bits->words[word_index];
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_gatherable_text_metadata(uasset_package* package, uint32_t text_index,
                                                  uint32_t context_index, uasset_loc_metadata_slot slot,
                                                  const uint32_t* path, uint32_t path_length,
                                                  uasset_loc_metadata_value_info* out_info,
                                                  uasset_string* out_key, uasset_string* out_string,
                                                  uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected localization metadata read failure", [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr || out_key == nullptr ||
                out_string == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Package and output pointers must be non-NULL");
            }
            if (path_length > 0U && path == nullptr) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Localization metadata path must be non-NULL when non-empty");
            }
            libuasset::ValueResult<const libuasset::LocMetadataObject*> root =
                resolve_loc_metadata_root(package->package, text_index, context_index,
                                          enum_storage_bits(slot));
            if (!root) {
                set_error(error, root.error());
                return status_from_category(root.error().category);
            }
            if (path_length == 0U) {
                uasset_loc_metadata_value_info info{};
                fill_loc_metadata_info(&info,
                                       static_cast<std::int32_t>(UASSET_LOC_METADATA_KIND_OBJECT),
                                       false, (*root)->entries.size(), 0U);
                const std::string empty;
                const uasset_status status =
                    make_uasset_strings({{&empty, out_key}, {&empty, out_string}}, error);
                if (status != UASSET_OK) {
                    return status;
                }
                *out_info = info;
                return UASSET_OK;
            }

            const libuasset::LocMetadataObject* object = *root;
            const std::vector<libuasset::LocMetadataValue>* array = nullptr;
            bool in_object = true;
            for (std::uint32_t level = 0U; level < path_length; ++level) {
                const std::uint32_t index = path[level];
                const bool last = level + 1U == path_length;
                if (in_object) {
                    if (index >= object->entries.size()) {
                        return make_error_status(
                            error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                            "Localization metadata path index is out of range");
                    }
                    const libuasset::LocMetadataObject::Entry& entry = object->entries[index];
                    if (last) {
                        const std::size_t entry_count =
                            entry.type == kLocMetadataTypeObject && entry.object_value
                                ? entry.object_value->entries.size()
                                : 0U;
                        const std::size_t element_count =
                            entry.type == kLocMetadataTypeArray ? entry.array_values.size() : 0U;
                        uasset_loc_metadata_value_info info{};
                        fill_loc_metadata_info(&info, entry.type, entry.bool_value, entry_count,
                                               element_count);
                        const std::string key = entry.key.to_utf8();
                        const std::string value =
                            entry.type == static_cast<std::int32_t>(UASSET_LOC_METADATA_KIND_STRING)
                                ? entry.string_value.to_utf8()
                                : std::string();
                        const uasset_status status =
                            make_uasset_strings({{&key, out_key}, {&value, out_string}}, error);
                        if (status != UASSET_OK) {
                            return status;
                        }
                        *out_info = info;
                        return UASSET_OK;
                    }
                    if (entry.type == kLocMetadataTypeObject) {
                        if (!entry.object_value) {
                            return make_error_status(
                                error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                                "Localization metadata path traverses an empty object");
                        }
                        object = entry.object_value.get();
                        in_object = true;
                    } else if (entry.type == kLocMetadataTypeArray) {
                        array = &entry.array_values;
                        in_object = false;
                    } else {
                        return make_error_status(
                            error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                            "Localization metadata path descends into a scalar value");
                    }
                    continue;
                }
                if (array == nullptr || index >= array->size()) {
                    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                             ErrorCategory::invalid_argument,
                                             "Localization metadata path index is out of range");
                }
                const libuasset::LocMetadataValue& value = (*array)[index];
                if (last) {
                    const std::size_t entry_count =
                        value.type == kLocMetadataTypeObject && value.object_value
                            ? value.object_value->entries.size()
                            : 0U;
                    const std::size_t element_count =
                        value.type == kLocMetadataTypeArray ? value.array_values.size() : 0U;
                    uasset_loc_metadata_value_info info{};
                    fill_loc_metadata_info(&info, value.type, value.bool_value, entry_count,
                                           element_count);
                    const std::string empty;
                    const std::string text =
                        value.type == static_cast<std::int32_t>(UASSET_LOC_METADATA_KIND_STRING)
                            ? value.string_value.to_utf8()
                            : std::string();
                    const uasset_status status =
                        make_uasset_strings({{&empty, out_key}, {&text, out_string}}, error);
                    if (status != UASSET_OK) {
                        return status;
                    }
                    *out_info = info;
                    return UASSET_OK;
                }
                if (value.type == kLocMetadataTypeObject) {
                    if (!value.object_value) {
                        return make_error_status(
                            error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                            "Localization metadata path traverses an empty object");
                    }
                    object = value.object_value.get();
                    in_object = true;
                } else if (value.type == kLocMetadataTypeArray) {
                    array = &value.array_values;
                    in_object = false;
                } else {
                    return make_error_status(
                        error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                        "Localization metadata path descends into a scalar value");
                }
            }
            return UASSET_OK;
        });
}

} // extern "C"
