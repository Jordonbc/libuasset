#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/world/world_partition.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"

#include "api/advanced/world/level_property_access.h"

namespace {

using libuasset::Package;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GWpReflectedSection = "wp-reflected";
constexpr const char* GWorldPartitionClassPath = "/Script/Engine.WorldPartition";
constexpr const char* GRuntimeHashField = "RuntimeHash";
constexpr const char* GEnableStreamingField = "bEnableStreaming";
constexpr const char* GDataLayersLogicOperatorField = "DataLayersLogicOperator";
constexpr const char* GHasStandaloneHlodField = "bHasStandaloneHLOD";
constexpr const char* GExternalizeHlodAssetsField = "bExternalizeHLODAssets";
constexpr const char* GIsStandaloneHlodWorldField = "bIsStandaloneHLODWorld";
constexpr const char* GDisableContentBundlesField = "bDisableContentBundles";
constexpr const char* GRuntimeCellsTransformerStackField = "RuntimeCellsTransformerStack";
constexpr const char* GDefaultHlodLayerField = "DefaultHLODLayer";
constexpr const char* GEditorHashField = "EditorHash";

/** Classification of one documented UWorldPartition reflected property. */
enum class ReflectedFieldKind : std::uint8_t {
    /** Boolean flag decoded into value_member and marked by present_member. */
    boolean,
    /** Object-reference property validated and stored as runtime_hash_ref. */
    runtime_hash,
    /** Enum/FName or numeric scalar decoded into the logic-operator fields. */
    logic_operator,
    /** Documented name whose value layout is unspecified; presence-only. */
    opaque,
};

/** Table entry mapping one documented field name to its decoder behaviour. */
struct ReflectedFieldSpec {
    /** Exact tagged property name. */
    const char* name;
    /** Duplicate-property diagnostic text preserved from the strict reader. */
    const char* duplicate_error;
    /** Decoder behaviour for this field. */
    ReflectedFieldKind kind;
    /** Target boolean value member for boolean fields; null otherwise. */
    std::uint8_t uasset_world_partition_reflected_info::* value_member;
    /** Presence/seen marker member guarding duplicates and recording presence. */
    std::uint8_t uasset_world_partition_reflected_info::* present_member;
};

constexpr ReflectedFieldSpec GReflectedFields[] = {
    {GRuntimeHashField, "Duplicate RuntimeHash property", ReflectedFieldKind::runtime_hash, nullptr,
     &uasset_world_partition_reflected_info::has_runtime_hash},
    {GEnableStreamingField, "Duplicate bEnableStreaming property", ReflectedFieldKind::boolean,
     &uasset_world_partition_reflected_info::enable_streaming,
     &uasset_world_partition_reflected_info::has_enable_streaming},
    {GDataLayersLogicOperatorField, "Duplicate DataLayersLogicOperator property",
     ReflectedFieldKind::logic_operator, nullptr,
     &uasset_world_partition_reflected_info::has_data_layers_logic_operator},
    {GHasStandaloneHlodField, "Duplicate bHasStandaloneHLOD property", ReflectedFieldKind::boolean,
     &uasset_world_partition_reflected_info::has_standalone_hlod,
     &uasset_world_partition_reflected_info::has_has_standalone_hlod},
    {GExternalizeHlodAssetsField, "Duplicate bExternalizeHLODAssets property",
     ReflectedFieldKind::boolean, &uasset_world_partition_reflected_info::externalize_hlod_assets,
     &uasset_world_partition_reflected_info::has_externalize_hlod_assets},
    {GIsStandaloneHlodWorldField, "Duplicate bIsStandaloneHLODWorld property",
     ReflectedFieldKind::boolean, &uasset_world_partition_reflected_info::is_standalone_hlod_world,
     &uasset_world_partition_reflected_info::has_is_standalone_hlod_world},
    {GDisableContentBundlesField, "Duplicate bDisableContentBundles property",
     ReflectedFieldKind::boolean, &uasset_world_partition_reflected_info::disable_content_bundles,
     &uasset_world_partition_reflected_info::has_disable_content_bundles},
    {GRuntimeCellsTransformerStackField, "Duplicate RuntimeCellsTransformerStack property",
     ReflectedFieldKind::opaque, nullptr,
     &uasset_world_partition_reflected_info::has_runtime_cells_transformer_stack},
    {GDefaultHlodLayerField, "Duplicate DefaultHLODLayer property", ReflectedFieldKind::opaque,
     nullptr, &uasset_world_partition_reflected_info::has_default_hlod_layer},
    {GEditorHashField, "Duplicate EditorHash property", ReflectedFieldKind::opaque, nullptr,
     &uasset_world_partition_reflected_info::has_editor_hash},
};

/** True when a decoded root node records a skipped/default property value. */
bool root_is_skipped(const uasset_value_node_info& root) noexcept {
    return (root.flags & UASSET_VALUE_FLAG_SKIPPED) != 0U;
}

/** True for the scalar numeric node kinds accepted by documented enum fields. */
bool numeric_kind_supported(const uasset_value_node_info& root) noexcept {
    return root.kind >= UASSET_VALUE_INT8 && root.kind <= UASSET_VALUE_DOUBLE;
}

/** Looks up a documented reflected field by exact name. */
const ReflectedFieldSpec* find_reflected_field(const std::string& name) {
    for (const ReflectedFieldSpec& spec : GReflectedFields) {
        if (name == spec.name) {
            return &spec;
        }
    }
    return nullptr;
}

using PropertyListOwner =
    std::unique_ptr<uasset_tagged_property_list, decltype(&uasset_tagged_property_list_release)>;
using PropertyValueOwner = std::unique_ptr<uasset_property_value, decltype(&uasset_property_value_release)>;

/** Opens the export's reflected tagged property list. */
uasset_status open_properties(const uasset_package* package, uint32_t export_index,
                          uasset_object_property_frame& frame, PropertyListOwner& list,
                          uasset_error* error) {
    if (export_index >= package->package.exports.entries().size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range",
                            GWpReflectedSection);
    }
    const ValueResult<std::string> class_path = libuasset::resolve_object_path(
        package->package, package->package.exports.entries()[export_index].class_index, {});
    if (!class_path) {
        return set_error(error, class_path.error());
    }
    if (!libuasset::package_ascii_name_equal(*class_path, GWorldPartitionClassPath)) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Export class is not a documented UWorldPartition",
                            GWpReflectedSection);
    }
    uasset_tagged_property_list* raw_list = nullptr;
    const uasset_status status = uasset_package_read_export_properties(
        const_cast<uasset_package*>(package), export_index, &frame, &raw_list, error);
    if (status != UASSET_OK) {
        return status;
    }
    list = PropertyListOwner(raw_list, &uasset_tagged_property_list_release);
    if (list == nullptr) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Export property list is unavailable", GWpReflectedSection);
    }
    return UASSET_OK;
}

/** Decodes the root value node of one top-level property ordinal. */
uasset_status decode_root(const uasset_package* package, const uasset_tagged_stream_range& stream,
                      uint32_t ordinal, PropertyValueOwner& value, uasset_value_node_info& root,
                      uasset_error* error) {
    uasset_property_value* raw = nullptr;
    const uasset_status status =
        uasset_package_decode_property_value(package, &stream, ordinal, &raw, error);
    if (status != UASSET_OK) {
        return status;
    }
    value = PropertyValueOwner(raw, &uasset_property_value_release);
    std::memset(&root, 0, sizeof(root));
    const libuasset::Status node_status = node_info(raw, 0U, root);
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    return UASSET_OK;
}

/** Decodes one boolean top-level property. */
uasset_status decode_bool(const uasset_package* package, const uasset_tagged_stream_range& stream,
                      uint32_t ordinal, const char* field, uint8_t& value, bool& skipped,
                      uasset_error* error) {
    skipped = false;
    PropertyValueOwner owner(nullptr, &uasset_property_value_release);
    uasset_value_node_info root;
    const uasset_status status = decode_root(package, stream, ordinal, owner, root, error);
    if (status != UASSET_OK) {
        return status;
    }
    if (root_is_skipped(root)) {
        skipped = true;
        return UASSET_OK;
    }
    bool decoded = false;
    const libuasset::Status node_status = node_bool(owner.get(), root, decoded);
    if (!node_status) {
        const std::string message = std::string(field) + " is not a boolean property value";
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY, message.c_str(),
                            GWpReflectedSection);
    }
    value = decoded ? 1U : 0U;
    return UASSET_OK;
}

/** Decodes RuntimeHash and validates its stored package index. */
uasset_status decode_runtime_hash(const uasset_package* package, const uasset_tagged_stream_range& stream,
                              uint32_t ordinal, std::int32_t& out_ref, bool& skipped,
                              uasset_error* error) {
    skipped = false;
    PropertyValueOwner owner(nullptr, &uasset_property_value_release);
    uasset_value_node_info root;
    const uasset_status status = decode_root(package, stream, ordinal, owner, root, error);
    if (status != UASSET_OK) {
        return status;
    }
    if (root_is_skipped(root)) {
        skipped = true;
        return UASSET_OK;
    }
    if (root.kind != UASSET_VALUE_OBJECT_REF) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "RuntimeHash is not a strong object reference value",
                            GWpReflectedSection);
    }
    std::int32_t ref = 0;
    const libuasset::Status node_status = node_object_ref(root, ref);
    if (!node_status) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "RuntimeHash is not an object reference value", GWpReflectedSection);
    }
    const Package& source = package->package;
    const libuasset::PackageIndexClassification classified = libuasset::classify_package_index(
        ref, static_cast<std::int32_t>(source.exports.entries().size()),
        static_cast<std::int32_t>(source.imports.entries().size()));
    if (!classified.valid) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "RuntimeHash reference package index is outside package tables",
                            GWpReflectedSection);
    }
    out_ref = ref;
    return UASSET_OK;
}

/** Decodes DataLayersLogicOperator stored as enum/FName or numeric scalar. */
uasset_status decode_logic_operator(const uasset_package* package, const uasset_tagged_stream_range& stream,
                                uint32_t ordinal, uasset_world_partition_reflected_info& out,
                                bool& skipped, uasset_error* error) {
    skipped = false;
    PropertyValueOwner owner(nullptr, &uasset_property_value_release);
    uasset_value_node_info root;
    const uasset_status status = decode_root(package, stream, ordinal, owner, root, error);
    if (status != UASSET_OK) {
        return status;
    }
    if (root_is_skipped(root)) {
        skipped = true;
        return UASSET_OK;
    }
    libuasset::NameRef name;
    if ((root.kind == UASSET_VALUE_ENUM || root.kind == UASSET_VALUE_NAME) && node_name_ref(root, name)) {
        out.has_data_layers_logic_operator = 1U;
        out.has_data_layers_logic_operator_name = 1U;
        out.data_layers_logic_operator_name.index = name.index;
        out.data_layers_logic_operator_name.number = name.number;
        return UASSET_OK;
    }
    if (!numeric_kind_supported(root)) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "DataLayersLogicOperator is neither an FName/enum nor numeric scalar",
                            GWpReflectedSection);
    }
    std::int64_t numeric = 0;
    if (root.kind == UASSET_VALUE_UINT8) {
        numeric = static_cast<std::int64_t>(root.byte_value);
    } else {
        const libuasset::Status node_status = node_int(owner.get(), root, numeric);
        if (!node_status) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "DataLayersLogicOperator numeric value is not an exact integer",
                                GWpReflectedSection);
        }
    }
    out.has_data_layers_logic_operator = 1U;
    out.has_data_layers_logic_operator_numeric = 1U;
    out.data_layers_logic_operator_numeric = numeric;
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_decode_world_partition_reflected(const uasset_package* package,
                                                      uint32_t export_index,
                                                      uasset_world_partition_reflected_info* out,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GWpReflectedSection);
            }
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            PropertyListOwner list(nullptr, &uasset_tagged_property_list_release);
            uasset_status status = open_properties(package, export_index, frame, list, error);
            if (status != UASSET_OK) {
                return status;
            }
            uasset_world_partition_reflected_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);

            const std::uint32_t count = uasset_tagged_property_list_count(list.get());
            bool seen_fields[sizeof(GReflectedFields) / sizeof(GReflectedFields[0])] = {};
            for (std::uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
                uasset_tagged_property_info property;
                std::memset(&property, 0, sizeof(property));
                status = uasset_tagged_property_list_get(list.get(), ordinal, &property, error);
                if (status != UASSET_OK) {
                    return status;
                }
                const ValueResult<std::string> name = libuasset::resolve_name_ref(
                    package->package, {property.name.index, property.name.number});
                if (!name) {
                    return set_error(error, name.error());
                }
                const ReflectedFieldSpec* spec = find_reflected_field(*name);
                if (spec == nullptr) {
                    ++result.unknown_property_count;
                    result.unknown_value_size += property.value_size;
                    continue;
                }
                const std::size_t field_index =
                    static_cast<std::size_t>(spec - &GReflectedFields[0]);
                if (seen_fields[field_index]) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY, spec->duplicate_error,
                                        GWpReflectedSection);
                }
                seen_fields[field_index] = true;
                if (property.array_index != 0) {
                    const std::string message =
                        std::string(spec->name) + " has a nonzero ArrayIndex for a scalar field";
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY, message.c_str(),
                                        GWpReflectedSection);
                }
                if (property.skipped_serialize != 0U) {
                    continue;
                }
                bool skipped = false;
                switch (spec->kind) {
                case ReflectedFieldKind::boolean:
                    status = decode_bool(package, frame.stream, ordinal, spec->name,
                                         result.*(spec->value_member), skipped, error);
                    if (status != UASSET_OK) {
                        return status;
                    }
                    if (!skipped) {
                        result.*(spec->present_member) = 1U;
                    }
                    break;
                case ReflectedFieldKind::runtime_hash:
                    status = decode_runtime_hash(package, frame.stream, ordinal,
                                                 result.runtime_hash_ref, skipped, error);
                    if (status != UASSET_OK) {
                        return status;
                    }
                    if (!skipped) {
                        result.*(spec->present_member) = 1U;
                    }
                    break;
                case ReflectedFieldKind::logic_operator:
                    status = decode_logic_operator(package, frame.stream, ordinal, result, skipped,
                                                   error);
                    if (status != UASSET_OK) {
                        return status;
                    }
                    break;
                case ReflectedFieldKind::opaque:
                    result.*(spec->present_member) = 1U;
                    ++result.opaque_property_count;
                    result.opaque_value_size += property.value_size;
                    break;
                }
            }
            *out = result;
            return UASSET_OK;
        },
        GWpReflectedSection, "Unexpected UWorldPartition reflected property decode failure");
}
