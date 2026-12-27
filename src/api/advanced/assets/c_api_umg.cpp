// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/umg.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "package/package.h"
#include "package/package_tables.h"
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/values.h>

struct uasset_umg_widget_tree {
    uasset_umg_widget_tree_info info{};
    std::vector<std::int32_t> all_widgets;
};

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "umg";
constexpr const char* GWidgetTreeClass = "/Script/UMG.WidgetTree";
constexpr const char* GWidgetBlueprintClass = "/Script/UMG.WidgetBlueprint";
constexpr const char* GWidgetBgcClass = "/Script/UMG.WidgetBlueprintGeneratedClass";
constexpr const char* GUserWidgetClass = "/Script/UMG.UserWidget";
constexpr const char* GWidgetTreeField = "WidgetTree";
constexpr const char* GRootWidgetField = "RootWidget";
constexpr const char* GAllWidgetsField = "AllWidgets";
constexpr const char* GObjectPropertyType = "ObjectProperty";
constexpr const char* GArrayPropertyType = "ArrayProperty";
constexpr std::uint32_t GMaxUmgWidgets = 1U << 20;

using PropertyListOwner =
    std::unique_ptr<uasset_tagged_property_list, decltype(&uasset_tagged_property_list_release)>;
using PropertyValueOwner =
    std::unique_ptr<uasset_property_value, decltype(&uasset_property_value_release)>;

/** Owns a tagged-property list for the duration of one export read. */
PropertyListOwner own_property_list(uasset_tagged_property_list* list) noexcept {
    return PropertyListOwner(list, &uasset_tagged_property_list_release);
}

/** Owns a decoded property value for the duration of one field read. */
PropertyValueOwner own_property_value(uasset_property_value* value) noexcept {
    return PropertyValueOwner(value, &uasset_property_value_release);
}

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

/** Resolves the class path of one export and classifies supported UMG kinds. */
uasset_status classify_export_class(const libuasset::Package& package, std::uint32_t export_index,
                                    std::uint32_t& holder_kind, std::string& class_path,
                                    uasset_error* error) {
    if (export_index >= package.exports.entries().size())
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range");
    const libuasset::ExportEntry& entry = package.exports.entries()[export_index];
    const ValueResult<std::string> resolved =
        libuasset::resolve_object_path(package, entry.class_index, {});
    if (!resolved)
        return set_error(error, resolved.error());
    class_path = *resolved;
    if (class_path == GWidgetBlueprintClass)
        holder_kind = UASSET_UMG_WIDGET_HOLDER_WIDGET_BLUEPRINT;
    else if (class_path == GWidgetBgcClass)
        holder_kind = UASSET_UMG_WIDGET_HOLDER_WIDGET_BLUEPRINT_GENERATED_CLASS;
    else if (class_path == GUserWidgetClass)
        holder_kind = UASSET_UMG_WIDGET_HOLDER_USER_WIDGET;
    else
        holder_kind = UASSET_UMG_WIDGET_HOLDER_UNKNOWN;
    return UASSET_OK;
}

/** Finds one unique top-level reflected field by exact resolved name. */
uasset_status find_named_field(const libuasset::Package& package,
                               const uasset_tagged_property_list* list, const char* wanted,
                               bool& found, std::uint32_t& ordinal,
                               uasset_tagged_property_info& out, uasset_error* error) {
    found = false;
    ordinal = 0U;
    std::memset(&out, 0, sizeof(out));
    const std::uint32_t count = uasset_tagged_property_list_count(list);
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_tagged_property_info candidate;
        std::memset(&candidate, 0, sizeof(candidate));
        const uasset_status status =
            uasset_tagged_property_list_get(list, index, &candidate, error);
        if (status != UASSET_OK)
            return status;
        const ValueResult<std::string> name =
            libuasset::resolve_name_ref(package, {candidate.name.index, candidate.name.number});
        if (!name)
            return set_error(error, name.error());
        if (*name != wanted)
            continue;
        if (found)
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "Duplicate UMG tagged field identity");
        if (candidate.has_array_index != 0U && candidate.array_index != 0)
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "Array-indexed UMG tagged field is unsupported");
        found = true;
        ordinal = index;
        out = candidate;
    }
    return UASSET_OK;
}

/** Validates that a selected field tag is a reflected property of one type. */
uasset_status validate_field_tag(const libuasset::Package& package,
                                 const uasset_tagged_property_info& tag, const char* expected_type,
                                 bool& skipped, uasset_error* error) {
    skipped = false;
    if (tag.has_unknown_flags != 0U || tag.binary_or_native_serialize != 0U)
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Unsupported UMG field tag flags or serialization");
    const ValueResult<std::string> root_type =
        libuasset::resolve_name_ref(package, {tag.root_type.index, tag.root_type.number});
    if (!root_type)
        return set_error(error, root_type.error());
    if (*root_type != expected_type)
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "UMG field has an unexpected property type");
    if (tag.skipped_serialize != 0U) {
        skipped = true;
        return UASSET_OK;
    }
    if (tag.has_value_bytes == 0U)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "UMG field has no serialized value bytes");
    return UASSET_OK;
}

/** Checks that a stored package index is classified by the package tables. */
uasset_status validate_package_reference(const uasset_package* package, std::int32_t ref,
                                         uasset_error* error) {
    uasset_reference_kind kind = UASSET_REFERENCE_INVALID;
    std::int32_t resolved_index = -1;
    const uasset_status status = uasset_package_classify_reference(
        const_cast<uasset_package*>(package), ref, &kind, &resolved_index, error);
    if (status != UASSET_OK)
        return status;
    if (kind == UASSET_REFERENCE_INVALID)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "UMG object reference package index is invalid");
    return UASSET_OK;
}

/** Decodes one object-reference property value into its stored package index. */
uasset_status decode_object_reference_value(const uasset_package* package,
                                            const uasset_tagged_stream_range& stream,
                                            std::uint32_t ordinal, std::int32_t& out_ref,
                                            uasset_error* error) {
    uasset_property_value* raw = nullptr;
    const uasset_status status =
        uasset_package_decode_property_value(package, &stream, ordinal, &raw, error);
    if (status != UASSET_OK)
        return status;
    const PropertyValueOwner value = own_property_value(raw);
    uasset_value_node_info root;
    std::memset(&root, 0, sizeof(root));
    const uasset_status node_status = uasset_property_value_get_node(raw, 0U, &root, error);
    if (node_status != UASSET_OK)
        return node_status;
    if (root.kind != UASSET_VALUE_OBJECT_REF || root.has_package_index == 0U)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "UMG field value is not an ordinary object reference");
    const uasset_status ref_status = validate_package_reference(package, root.package_index, error);
    if (ref_status != UASSET_OK)
        return ref_status;
    out_ref = root.package_index;
    return UASSET_OK;
}

/** Decodes one ArrayProperty of object references in stored element order. */
uasset_status decode_object_reference_array_value(const uasset_package* package,
                                                  const uasset_tagged_stream_range& stream,
                                                  std::uint32_t ordinal,
                                                  std::vector<std::int32_t>& out_refs,
                                                  uasset_error* error) {
    out_refs.clear();
    uasset_property_value* raw = nullptr;
    const uasset_status status =
        uasset_package_decode_property_value(package, &stream, ordinal, &raw, error);
    if (status != UASSET_OK)
        return status;
    const PropertyValueOwner value = own_property_value(raw);
    uasset_value_node_info root;
    std::memset(&root, 0, sizeof(root));
    const uasset_status root_status = uasset_property_value_get_node(raw, 0U, &root, error);
    if (root_status != UASSET_OK)
        return root_status;
    if (root.kind != UASSET_VALUE_ARRAY)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "UMG field value is not an ArrayProperty");
    const std::size_t max_entries = libuasset::bounded_limit(
        libuasset::effective_max_entries(package->package.limits), GMaxUmgWidgets);
    if (root.element_count > max_entries)
        return set_error(error, libuasset::bounded_limit_error(
                                    libuasset::ErrorCategory::malformed_property,
                                    "UMG object-reference array count exceeds configured bounds",
                                    GSection, "all_widgets", max_entries));
    std::vector<std::int32_t> refs;
    refs.reserve(static_cast<std::size_t>(root.element_count));
    std::uint32_t child_index = root.first_child;
    std::uint64_t collected = 0U;
    const std::uint32_t node_count = uasset_property_value_node_count(raw);
    while (child_index != UASSET_VALUE_NO_INDEX) {
        if (collected >= root.element_count || collected >= max_entries ||
            child_index >= node_count)
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "UMG object-reference array framing is inconsistent");
        uasset_value_node_info child;
        std::memset(&child, 0, sizeof(child));
        const uasset_status child_status =
            uasset_property_value_get_node(raw, child_index, &child, error);
        if (child_status != UASSET_OK)
            return child_status;
        if (child.role != UASSET_VALUE_ROLE_ELEMENT || child.kind != UASSET_VALUE_OBJECT_REF ||
            child.has_package_index == 0U)
            return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                        "UMG array element is not an ordinary object reference");
        const uasset_status ref_status =
            validate_package_reference(package, child.package_index, error);
        if (ref_status != UASSET_OK)
            return ref_status;
        refs.push_back(child.package_index);
        ++collected;
        child_index = child.next_sibling;
    }
    if (collected != root.element_count)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "UMG object-reference array element count is inconsistent");
    out_refs = std::move(refs);
    return UASSET_OK;
}

/** Opens the reflected top-level properties of one export. */
uasset_status open_export_properties(const uasset_package* package, std::uint32_t export_index,
                                     uasset_object_property_frame& frame, PropertyListOwner& list,
                                     uasset_error* error) {
    uasset_tagged_property_list* raw = nullptr;
    const uasset_status status = uasset_package_read_export_properties(
        const_cast<uasset_package*>(package), export_index, &frame, &raw, error);
    if (status != UASSET_OK)
        return status;
    list = own_property_list(raw);
    if (list == nullptr)
        return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                    "UMG export property list is unavailable");
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_decode_umg_widget_tree_ref(const uasset_package* package,
                                                        uint32_t export_index,
                                                        uasset_umg_widget_tree_ref_info* out,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            std::uint32_t holder_kind = UASSET_UMG_WIDGET_HOLDER_UNKNOWN;
            std::string class_path;
            uasset_status status = classify_export_class(package->package, export_index,
                                                         holder_kind, class_path, error);
            if (status != UASSET_OK)
                return status;
            if (holder_kind == UASSET_UMG_WIDGET_HOLDER_UNKNOWN)
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Export class is not a supported UMG widget holder");
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            PropertyListOwner list = own_property_list(nullptr);
            status = open_export_properties(package, export_index, frame, list, error);
            if (status != UASSET_OK)
                return status;
            bool found = false;
            std::uint32_t ordinal = 0U;
            uasset_tagged_property_info field;
            status = find_named_field(package->package, list.get(), GWidgetTreeField, found,
                                      ordinal, field, error);
            if (status != UASSET_OK)
                return status;
            uasset_umg_widget_tree_ref_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.holder_kind = holder_kind;
            if (found) {
                bool skipped = false;
                status = validate_field_tag(package->package, field, GObjectPropertyType, skipped,
                                            error);
                if (status != UASSET_OK)
                    return status;
                if (!skipped) {
                    std::int32_t widget_tree_ref = 0;
                    status = decode_object_reference_value(package, frame.stream, ordinal,
                                                           widget_tree_ref, error);
                    if (status != UASSET_OK)
                        return status;
                    result.widget_tree_ref = widget_tree_ref;
                    result.has_widget_tree = 1U;
                }
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected UMG widget-tree reference decode failure");
}

uasset_status uasset_package_decode_umg_widget_tree(const uasset_package* package,
                                                    uint32_t export_index,
                                                    uasset_umg_widget_tree** out,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            std::uint32_t holder_kind = UASSET_UMG_WIDGET_HOLDER_UNKNOWN;
            std::string class_path;
            uasset_status status = classify_export_class(package->package, export_index,
                                                         holder_kind, class_path, error);
            if (status != UASSET_OK)
                return status;
            if (class_path != GWidgetTreeClass)
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Export class is not /Script/UMG.WidgetTree");
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            PropertyListOwner list = own_property_list(nullptr);
            status = open_export_properties(package, export_index, frame, list, error);
            if (status != UASSET_OK)
                return status;
            uasset_umg_widget_tree decoded;
            std::memset(&decoded.info, 0, sizeof(decoded.info));
            decoded.info.struct_size = sizeof(decoded.info);

            bool found = false;
            std::uint32_t ordinal = 0U;
            uasset_tagged_property_info field;
            status = find_named_field(package->package, list.get(), GRootWidgetField, found,
                                      ordinal, field, error);
            if (status != UASSET_OK)
                return status;
            if (found) {
                bool skipped = false;
                status = validate_field_tag(package->package, field, GObjectPropertyType, skipped,
                                            error);
                if (status != UASSET_OK)
                    return status;
                if (!skipped) {
                    std::int32_t root_ref = 0;
                    status = decode_object_reference_value(package, frame.stream, ordinal, root_ref,
                                                           error);
                    if (status != UASSET_OK)
                        return status;
                    decoded.info.root_widget_ref = root_ref;
                    decoded.info.has_root_widget = 1U;
                }
            }

            found = false;
            ordinal = 0U;
            std::memset(&field, 0, sizeof(field));
            status = find_named_field(package->package, list.get(), GAllWidgetsField, found,
                                      ordinal, field, error);
            if (status != UASSET_OK)
                return status;
            if (found) {
                bool skipped = false;
                status =
                    validate_field_tag(package->package, field, GArrayPropertyType, skipped, error);
                if (status != UASSET_OK)
                    return status;
                if (!skipped) {
                    std::vector<std::int32_t> all_widgets;
                    status = decode_object_reference_array_value(package, frame.stream, ordinal,
                                                                 all_widgets, error);
                    if (status != UASSET_OK)
                        return status;
                    decoded.all_widgets = std::move(all_widgets);
                    decoded.info.all_widgets_count =
                        static_cast<std::uint32_t>(decoded.all_widgets.size());
                    decoded.info.has_all_widgets = 1U;
                }
            }

            uasset_umg_widget_tree* handle = new uasset_umg_widget_tree(std::move(decoded));
            *out = handle;
            return UASSET_OK;
        },
        GSection, "Unexpected UMG widget-tree decode failure");
}

uasset_status uasset_umg_widget_tree_get_info(const uasset_umg_widget_tree* tree,
                                              uasset_umg_widget_tree_info* out,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (tree == nullptr || out == nullptr)
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Tree handle and output are required");
            *out = tree->info;
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected UMG widget-tree info read failure");
}

uasset_status uasset_umg_widget_tree_get_all_widget(const uasset_umg_widget_tree* tree,
                                                    uint32_t index, int32_t* out_ref,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (tree == nullptr || out_ref == nullptr || index >= tree->all_widgets.size())
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Tree handle, index and output are required");
            *out_ref = tree->all_widgets[index];
            return UASSET_OK;
        },
        GSection, "Unexpected UMG AllWidgets reference read failure");
}

void uasset_umg_widget_tree_release(uasset_umg_widget_tree* tree) {
    delete tree;
}
