#include <libuasset/advanced/world/world_actor_members.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "package/package.h"
#include "package/package_tables.h"
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/values.h>

/** Opaque decoded AActor array members. */
struct lu_actor_member_arrays {
    /** Fixed presence bits and counts. */
    lu_actor_member_arrays_info info{};
    /** Stored Children package indices in array order. */
    std::vector<std::int32_t> children;
    /** Stored InstanceComponents package indices in array order. */
    std::vector<std::int32_t> instance_components;
    /** Stored BlueprintCreatedComponents package indices in array order. */
    std::vector<std::int32_t> blueprint_created_components;
    /** Stored editor Layers FName references in array order. */
    std::vector<libuasset::NameRef> layers;
    /** Stored DataLayerAssets soft path metadata in array order. */
    std::vector<lu_actor_soft_path_info> data_layer_assets;
    /** Rendered DataLayerAssets paths in array order. */
    std::vector<std::string> data_layer_asset_paths;
};

/** Opaque decoded UActorComponent array members. */
struct lu_actor_component_member_arrays {
    /** Fixed presence bit and count. */
    lu_actor_component_member_arrays_info info{};
    /** Stored AssetUserData package indices in array order. */
    std::vector<std::int32_t> asset_user_data;
};

namespace {

using libuasset::NameRef;
using libuasset::Package;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::OwnedLuString;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world-actor-members";
constexpr const char* GChildrenField = "Children";
constexpr const char* GInstanceComponentsField = "InstanceComponents";
constexpr const char* GBlueprintCreatedComponentsField = "BlueprintCreatedComponents";
constexpr const char* GLayersField = "Layers";
constexpr const char* GDataLayerAssetsField = "DataLayerAssets";
constexpr const char* GAssetUserDataField = "AssetUserData";
constexpr const char* GArrayPropertyType = "ArrayProperty";
constexpr std::uint32_t GMaxActorMemberElements = 1U << 20;

using PropertyListOwner =
    std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)>;
using PropertyValueOwner = std::unique_ptr<lu_property_value, decltype(&lu_property_value_release)>;

/** Owns a tagged-property list for the duration of one export read. */
PropertyListOwner own_property_list(lu_tagged_property_list* list) noexcept {
    return PropertyListOwner(list, &lu_tagged_property_list_release);
}

/** Owns a decoded property value for the duration of one field read. */
PropertyValueOwner own_property_value(lu_property_value* value) noexcept {
    return PropertyValueOwner(value, &lu_property_value_release);
}

/** Reports one actor member reader error through the tagged C ABI helper. */
lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

/** Finds one unique top-level reflected field by exact resolved name. */
lu_status find_named_field(const Package& package, const lu_tagged_property_list* list,
                           const char* wanted, bool& found, std::uint32_t& ordinal,
                           lu_tagged_property_info& out, lu_error* error) {
    found = false;
    ordinal = 0U;
    std::memset(&out, 0, sizeof(out));
    const std::uint32_t count = lu_tagged_property_list_count(list);
    for (std::uint32_t index = 0U; index < count; ++index) {
        lu_tagged_property_info candidate;
        std::memset(&candidate, 0, sizeof(candidate));
        const lu_status status = lu_tagged_property_list_get(list, index, &candidate, error);
        if (status != LU_OK) {
            return status;
        }
        const ValueResult<std::string> name =
            libuasset::resolve_name_ref(package, {candidate.name.index, candidate.name.number});
        if (!name) {
            return set_error(error, name.error());
        }
        if (*name != wanted) {
            continue;
        }
        if (found) {
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "Duplicate actor member tagged field identity");
        }
        if (candidate.has_array_index != 0U && candidate.array_index != 0) {
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "Array-indexed actor member tagged field is unsupported");
        }
        found = true;
        ordinal = index;
        out = candidate;
    }
    return LU_OK;
}

/** Validates that a selected field tag is a reflected ArrayProperty. */
lu_status validate_array_field_tag(const Package& package, const lu_tagged_property_info& tag,
                                   bool& skipped, lu_error* error) {
    skipped = false;
    if (tag.has_unknown_flags != 0U || tag.binary_or_native_serialize != 0U) {
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "Unsupported actor member field tag flags or serialization");
    }
    const ValueResult<std::string> root_type =
        libuasset::resolve_name_ref(package, {tag.root_type.index, tag.root_type.number});
    if (!root_type) {
        return set_error(error, root_type.error());
    }
    if (*root_type != GArrayPropertyType) {
        return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "Actor member field has an unexpected property type");
    }
    if (tag.skipped_serialize != 0U) {
        skipped = true;
        return LU_OK;
    }
    if (tag.has_value_bytes == 0U) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Actor member field has no serialized value bytes");
    }
    return LU_OK;
}

/** Finds one named array field and validates its property tag. */
lu_status find_validated_array_field(const Package& package, const lu_tagged_property_list* list,
                                     const char* wanted, bool& found, bool& skipped,
                                     std::uint32_t& ordinal, lu_tagged_property_info& out,
                                     lu_error* error) {
    found = false;
    skipped = false;
    const lu_status lookup = find_named_field(package, list, wanted, found, ordinal, out, error);
    if (lookup != LU_OK || !found) {
        return lookup;
    }
    return validate_array_field_tag(package, out, skipped, error);
}

/** Checks that a stored package index is classified by the package tables. */
lu_status validate_package_reference(const lu_package* package, std::int32_t ref, lu_error* error) {
    lu_reference_kind kind = LU_REFERENCE_INVALID;
    std::int32_t resolved_index = -1;
    const lu_status status = lu_package_classify_reference(const_cast<lu_package*>(package), ref,
                                                           &kind, &resolved_index, error);
    if (status != LU_OK) {
        return status;
    }
    if (kind == LU_REFERENCE_INVALID) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Actor member object reference package index is invalid");
    }
    return LU_OK;
}

/** Opens the root value node of one decoded field. */
lu_status decode_root_value(const lu_package* package, const lu_tagged_stream_range& stream,
                            std::uint32_t ordinal, PropertyValueOwner& value,
                            lu_value_node_info& root, lu_error* error) {
    lu_property_value* raw = nullptr;
    const lu_status status =
        lu_package_decode_property_value(package, &stream, ordinal, &raw, error);
    if (status != LU_OK) {
        return status;
    }
    value = own_property_value(raw);
    std::memset(&root, 0, sizeof(root));
    const lu_status node_status = lu_property_value_get_node(raw, 0U, &root, error);
    if (node_status != LU_OK) {
        return node_status;
    }
    if (root.kind != LU_VALUE_ARRAY) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Actor member field value is not an ArrayProperty");
    }
    const std::size_t max_entries = libuasset::bounded_limit(
        libuasset::effective_max_entries(package->package.limits), GMaxActorMemberElements);
    if (root.element_count > max_entries) {
        return set_error(error, libuasset::bounded_limit_error(
                                    libuasset::ErrorCategory::malformed_property,
                                    "Actor member array count exceeds configured bounds", GSection,
                                    "actor.member_array", max_entries));
    }
    return LU_OK;
}

/** Reads one array element node and checks its framing against the root count. */
lu_status read_array_element(const lu_property_value* raw, std::uint32_t node_count,
                             const lu_value_node_info& root, std::uint64_t collected,
                             std::size_t max_entries, std::uint32_t& child_index,
                             lu_value_node_info& child, lu_error* error) {
    if (collected >= root.element_count || collected >= max_entries || child_index >= node_count) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Actor member array framing is inconsistent");
    }
    std::memset(&child, 0, sizeof(child));
    const lu_status status = lu_property_value_get_node(raw, child_index, &child, error);
    if (status != LU_OK) {
        return status;
    }
    if (child.role != LU_VALUE_ROLE_ELEMENT) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Actor member array element role is inconsistent");
    }
    return LU_OK;
}

/** Decodes one ArrayProperty of ordinary object references in stored order. */
lu_status decode_object_reference_array_value(const lu_package* package,
                                              const lu_tagged_stream_range& stream,
                                              std::uint32_t ordinal,
                                              std::vector<std::int32_t>& out_refs,
                                              lu_error* error) {
    out_refs.clear();
    PropertyValueOwner value = own_property_value(nullptr);
    lu_value_node_info root;
    lu_status status = decode_root_value(package, stream, ordinal, value, root, error);
    if (status != LU_OK) {
        return status;
    }
    std::vector<std::int32_t> refs;
    const std::size_t max_entries = libuasset::bounded_limit(
        libuasset::effective_max_entries(package->package.limits), GMaxActorMemberElements);
    refs.reserve(static_cast<std::size_t>(root.element_count));
    std::uint32_t child_index = root.first_child;
    std::uint64_t collected = 0U;
    const std::uint32_t node_count = lu_property_value_node_count(value.get());
    while (child_index != LU_VALUE_NO_INDEX) {
        lu_value_node_info child;
        status = read_array_element(value.get(), node_count, root, collected, max_entries,
                                    child_index, child, error);
        if (status != LU_OK) {
            return status;
        }
        if (child.kind != LU_VALUE_OBJECT_REF || child.has_package_index == 0U) {
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "Actor member array element is not an ordinary object reference");
        }
        status = validate_package_reference(package, child.package_index, error);
        if (status != LU_OK) {
            return status;
        }
        refs.push_back(child.package_index);
        ++collected;
        child_index = child.next_sibling;
    }
    if (collected != root.element_count) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Actor member object-reference array count is inconsistent");
    }
    out_refs = std::move(refs);
    return LU_OK;
}

/** Decodes one ArrayProperty of FName values in stored order. */
lu_status decode_name_array_value(const lu_package* package, const lu_tagged_stream_range& stream,
                                  std::uint32_t ordinal, std::vector<NameRef>& out_names,
                                  lu_error* error) {
    out_names.clear();
    PropertyValueOwner value = own_property_value(nullptr);
    lu_value_node_info root;
    lu_status status = decode_root_value(package, stream, ordinal, value, root, error);
    if (status != LU_OK) {
        return status;
    }
    std::vector<NameRef> names;
    const std::size_t max_entries = libuasset::bounded_limit(
        libuasset::effective_max_entries(package->package.limits), GMaxActorMemberElements);
    names.reserve(static_cast<std::size_t>(root.element_count));
    std::uint32_t child_index = root.first_child;
    std::uint64_t collected = 0U;
    const std::uint32_t node_count = lu_property_value_node_count(value.get());
    while (child_index != LU_VALUE_NO_INDEX) {
        lu_value_node_info child;
        status = read_array_element(value.get(), node_count, root, collected, max_entries,
                                    child_index, child, error);
        if (status != LU_OK) {
            return status;
        }
        if (child.kind != LU_VALUE_NAME || child.has_name_ref == 0U) {
            return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                        "Actor member array element is not an FName value");
        }
        names.push_back({child.name_ref.index, child.name_ref.number});
        ++collected;
        child_index = child.next_sibling;
    }
    if (collected != root.element_count) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Actor member FName array count is inconsistent");
    }
    out_names = std::move(names);
    return LU_OK;
}

/** Reads the rendered reference path of one soft object reference node. */
lu_status read_soft_path_text(const lu_property_value* value, std::uint32_t node_index,
                              std::string& out_path, lu_error* error) {
    OwnedLuString text;
    const lu_status status =
        lu_property_value_get_reference_path(value, node_index, text.out(), error);
    if (status != LU_OK) {
        return status;
    }
    const lu_string& path = text.value();
    if (path.data == nullptr) {
        out_path.clear();
    } else {
        out_path.assign(path.data, path.length);
    }
    return LU_OK;
}

/** Decodes one ArrayProperty of soft object references in stored order. */
lu_status decode_soft_object_array_value(const lu_package* package,
                                         const lu_tagged_stream_range& stream,
                                         std::uint32_t ordinal,
                                         std::vector<lu_actor_soft_path_info>& out_paths,
                                         std::vector<std::string>& out_rendered, lu_error* error) {
    out_paths.clear();
    out_rendered.clear();
    PropertyValueOwner value = own_property_value(nullptr);
    lu_value_node_info root;
    lu_status status = decode_root_value(package, stream, ordinal, value, root, error);
    if (status != LU_OK) {
        return status;
    }
    std::vector<lu_actor_soft_path_info> paths;
    std::vector<std::string> rendered;
    const std::size_t max_entries = libuasset::bounded_limit(
        libuasset::effective_max_entries(package->package.limits), GMaxActorMemberElements);
    paths.reserve(static_cast<std::size_t>(root.element_count));
    rendered.reserve(static_cast<std::size_t>(root.element_count));
    std::uint32_t child_index = root.first_child;
    std::uint64_t collected = 0U;
    const std::uint32_t node_count = lu_property_value_node_count(value.get());
    while (child_index != LU_VALUE_NO_INDEX) {
        lu_value_node_info child;
        status = read_array_element(value.get(), node_count, root, collected, max_entries,
                                    child_index, child, error);
        if (status != LU_OK) {
            return status;
        }
        if (child.kind != LU_VALUE_SOFT_OBJECT_REF) {
            return fail(error, LU_ERROR_UNSUPPORTED_OPERATION,
                        "Actor member DataLayerAssets element is not a soft object reference");
        }
        lu_actor_soft_path_info path;
        std::memset(&path, 0, sizeof(path));
        path.struct_size = sizeof(path);
        path.table_index = child.table_index;
        path.has_table_index = child.table_index >= 0 ? 1U : 0U;
        path.has_soft_path_names = child.has_soft_path_names;
        path.soft_package_name = {child.soft_package_name.index, child.soft_package_name.number};
        path.soft_asset_name = {child.soft_asset_name.index, child.soft_asset_name.number};
        std::string text;
        status = read_soft_path_text(value.get(), child_index, text, error);
        if (status != LU_OK) {
            return status;
        }
        paths.push_back(path);
        rendered.push_back(std::move(text));
        ++collected;
        child_index = child.next_sibling;
    }
    if (collected != root.element_count) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Actor member soft-object array count is inconsistent");
    }
    out_paths = std::move(paths);
    out_rendered = std::move(rendered);
    return LU_OK;
}

/** Opens reflected top-level properties for one export. */
lu_status open_export_properties(const lu_package* package, std::uint32_t export_index,
                                 lu_object_property_frame& frame, PropertyListOwner& list,
                                 lu_error* error) {
    if (export_index >= package->package.exports.entries().size()) {
        return fail(error, LU_ERROR_INVALID_ARGUMENT, "Export index is out of range");
    }
    lu_tagged_property_list* raw = nullptr;
    const lu_status status = lu_package_read_export_properties(const_cast<lu_package*>(package),
                                                               export_index, &frame, &raw, error);
    if (status != LU_OK) {
        return status;
    }
    list = own_property_list(raw);
    if (list == nullptr) {
        return fail(error, LU_ERROR_MALFORMED_PROPERTY,
                    "Actor member export property list is unavailable");
    }
    return LU_OK;
}

/** Decodes one actor member object-reference array field into a handle. */
lu_status decode_actor_object_field(const lu_package* package, const lu_tagged_property_list* list,
                                    const lu_tagged_stream_range& stream, const char* field_name,
                                    uint8_t& out_has, std::vector<std::int32_t>& out_refs,
                                    lu_error* error) {
    bool found = false;
    bool skipped = false;
    std::uint32_t ordinal = 0U;
    lu_tagged_property_info field;
    lu_status status = find_validated_array_field(package->package, list, field_name, found,
                                                  skipped, ordinal, field, error);
    if (status != LU_OK) {
        return status;
    }
    if (found && !skipped) {
        status = decode_object_reference_array_value(package, stream, ordinal, out_refs, error);
        if (status != LU_OK) {
            return status;
        }
        out_has = 1U;
    }
    return LU_OK;
}

} // namespace

lu_status lu_package_decode_actor_member_arrays(const lu_package* package, uint32_t export_index,
                                                lu_actor_member_arrays** out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Package and output are required");
            }
            lu_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            PropertyListOwner list = own_property_list(nullptr);
            lu_status status = open_export_properties(package, export_index, frame, list, error);
            if (status != LU_OK) {
                return status;
            }
            lu_actor_member_arrays decoded;
            std::memset(&decoded.info, 0, sizeof(decoded.info));
            decoded.info.struct_size = sizeof(decoded.info);

            status = decode_actor_object_field(package, list.get(), frame.stream, GChildrenField,
                                               decoded.info.has_children, decoded.children, error);
            if (status != LU_OK) {
                return status;
            }
            decoded.info.children_count = static_cast<std::uint32_t>(decoded.children.size());

            status = decode_actor_object_field(
                package, list.get(), frame.stream, GInstanceComponentsField,
                decoded.info.has_instance_components, decoded.instance_components, error);
            if (status != LU_OK) {
                return status;
            }
            decoded.info.instance_components_count =
                static_cast<std::uint32_t>(decoded.instance_components.size());

            status = decode_actor_object_field(package, list.get(), frame.stream,
                                               GBlueprintCreatedComponentsField,
                                               decoded.info.has_blueprint_created_components,
                                               decoded.blueprint_created_components, error);
            if (status != LU_OK) {
                return status;
            }
            decoded.info.blueprint_created_components_count =
                static_cast<std::uint32_t>(decoded.blueprint_created_components.size());

            bool found = false;
            bool skipped = false;
            std::uint32_t ordinal = 0U;
            lu_tagged_property_info field;
            status = find_validated_array_field(package->package, list.get(), GLayersField, found,
                                                skipped, ordinal, field, error);
            if (status != LU_OK) {
                return status;
            }
            if (found && !skipped) {
                status =
                    decode_name_array_value(package, frame.stream, ordinal, decoded.layers, error);
                if (status != LU_OK) {
                    return status;
                }
                decoded.info.has_layers = 1U;
            }
            decoded.info.layers_count = static_cast<std::uint32_t>(decoded.layers.size());

            status = find_validated_array_field(package->package, list.get(), GDataLayerAssetsField,
                                                found, skipped, ordinal, field, error);
            if (status != LU_OK) {
                return status;
            }
            if (found && !skipped) {
                status = decode_soft_object_array_value(package, frame.stream, ordinal,
                                                        decoded.data_layer_assets,
                                                        decoded.data_layer_asset_paths, error);
                if (status != LU_OK) {
                    return status;
                }
                decoded.info.has_data_layer_assets = 1U;
            }
            decoded.info.data_layer_assets_count =
                static_cast<std::uint32_t>(decoded.data_layer_assets.size());

            lu_actor_member_arrays* handle = new lu_actor_member_arrays(std::move(decoded));
            *out = handle;
            return LU_OK;
        },
        GSection, "Unexpected actor member arrays decode failure");
}

lu_status lu_actor_member_arrays_get_info(const lu_actor_member_arrays* arrays,
                                          lu_actor_member_arrays_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (arrays == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Actor member handle and output are required");
            }
            *out = arrays->info;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected actor member arrays info read failure");
}

lu_status lu_actor_member_arrays_get_child(const lu_actor_member_arrays* arrays, uint32_t index,
                                           int32_t* out_ref, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (arrays == nullptr || out_ref == nullptr || index >= arrays->children.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Actor member handle, index and output are required");
            }
            *out_ref = arrays->children[index];
            return LU_OK;
        },
        GSection, "Unexpected actor Children reference read failure");
}

lu_status lu_actor_member_arrays_get_instance_component(const lu_actor_member_arrays* arrays,
                                                        uint32_t index, int32_t* out_ref,
                                                        lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (arrays == nullptr || out_ref == nullptr ||
                index >= arrays->instance_components.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Actor member handle, index and output are required");
            }
            *out_ref = arrays->instance_components[index];
            return LU_OK;
        },
        GSection, "Unexpected InstanceComponents reference read failure");
}

lu_status lu_actor_member_arrays_get_blueprint_created_component(
    const lu_actor_member_arrays* arrays, uint32_t index, int32_t* out_ref, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (arrays == nullptr || out_ref == nullptr ||
                index >= arrays->blueprint_created_components.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Actor member handle, index and output are required");
            }
            *out_ref = arrays->blueprint_created_components[index];
            return LU_OK;
        },
        GSection, "Unexpected BlueprintCreatedComponents reference read failure");
}

lu_status lu_actor_member_arrays_get_layer(const lu_actor_member_arrays* arrays, uint32_t index,
                                           lu_name_ref* out_name, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (arrays == nullptr || out_name == nullptr || index >= arrays->layers.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Actor member handle, index and output are required");
            }
            out_name->index = arrays->layers[index].index;
            out_name->number = arrays->layers[index].number;
            return LU_OK;
        },
        GSection, "Unexpected actor Layers reference read failure");
}

lu_status lu_actor_member_arrays_get_data_layer_asset_info(const lu_actor_member_arrays* arrays,
                                                           uint32_t index,
                                                           lu_actor_soft_path_info* out,
                                                           lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (arrays == nullptr || out == nullptr || index >= arrays->data_layer_assets.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Actor member handle, index and output are required");
            }
            *out = arrays->data_layer_assets[index];
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected DataLayerAssets soft path info read failure");
}

lu_status lu_actor_member_arrays_get_data_layer_asset_path(const lu_actor_member_arrays* arrays,
                                                           uint32_t index, lu_string* out_path,
                                                           lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (arrays == nullptr || out_path == nullptr ||
                index >= arrays->data_layer_asset_paths.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Actor member handle, index and output are required");
            }
            return make_lu_string(arrays->data_layer_asset_paths[index], out_path, error);
        },
        GSection, "Unexpected DataLayerAssets soft path text read failure");
}

void lu_actor_member_arrays_release(lu_actor_member_arrays* arrays) {
    delete arrays;
}

lu_status lu_package_decode_actor_component_member_arrays(const lu_package* package,
                                                          uint32_t export_index,
                                                          lu_actor_component_member_arrays** out,
                                                          lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT, "Package and output are required");
            }
            lu_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            PropertyListOwner list = own_property_list(nullptr);
            lu_status status = open_export_properties(package, export_index, frame, list, error);
            if (status != LU_OK) {
                return status;
            }
            lu_actor_component_member_arrays decoded;
            std::memset(&decoded.info, 0, sizeof(decoded.info));
            decoded.info.struct_size = sizeof(decoded.info);

            bool found = false;
            bool skipped = false;
            std::uint32_t ordinal = 0U;
            lu_tagged_property_info field;
            status = find_validated_array_field(package->package, list.get(), GAssetUserDataField,
                                                found, skipped, ordinal, field, error);
            if (status != LU_OK) {
                return status;
            }
            if (found && !skipped) {
                status = decode_object_reference_array_value(package, frame.stream, ordinal,
                                                             decoded.asset_user_data, error);
                if (status != LU_OK) {
                    return status;
                }
                decoded.info.has_asset_user_data = 1U;
            }
            decoded.info.asset_user_data_count =
                static_cast<std::uint32_t>(decoded.asset_user_data.size());

            lu_actor_component_member_arrays* handle =
                new lu_actor_component_member_arrays(std::move(decoded));
            *out = handle;
            return LU_OK;
        },
        GSection, "Unexpected actor component member arrays decode failure");
}

lu_status lu_actor_component_member_arrays_get_info(const lu_actor_component_member_arrays* arrays,
                                                    lu_actor_component_member_arrays_info* out,
                                                    lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (arrays == nullptr || out == nullptr) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Component member handle and output are required");
            }
            *out = arrays->info;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected actor component member arrays info read failure");
}

lu_status
lu_actor_component_member_arrays_get_asset_user_data(const lu_actor_component_member_arrays* arrays,
                                                     uint32_t index, int32_t* out_ref,
                                                     lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (arrays == nullptr || out_ref == nullptr ||
                index >= arrays->asset_user_data.size()) {
                return fail(error, LU_ERROR_INVALID_ARGUMENT,
                            "Component member handle, index and output are required");
            }
            *out_ref = arrays->asset_user_data[index];
            return LU_OK;
        },
        GSection, "Unexpected AssetUserData reference read failure");
}

void lu_actor_component_member_arrays_release(lu_actor_component_member_arrays* arrays) {
    delete arrays;
}
