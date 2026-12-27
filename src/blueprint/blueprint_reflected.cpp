// SPDX-License-Identifier: MPL-2.0

#include "blueprint/blueprint_reflected.h"

#include <optional>
#include <string_view>
#include <utility>

#include "blueprint/blueprint_value_node.h"
#include "package/package_object_class.h"
#include "property/property_values.h"
#include "property/property_values_detail.h"

namespace libuasset::blueprint_reflected {
namespace {

constexpr const char* GSection = "blueprint";
constexpr std::string_view GBlueprintPath = "/Script/Engine.Blueprint";
constexpr std::string_view GBlueprintCorePath = "/Script/Engine.BlueprintCore";
constexpr std::string_view GBlueprintGeneratedClassPath = "/Script/Engine.BlueprintGeneratedClass";
constexpr std::string_view GAnimBlueprintPath = "/Script/Engine.AnimBlueprint";
constexpr std::string_view GAnimBlueprintGeneratedClassPath =
    "/Script/Engine.AnimBlueprintGeneratedClass";
constexpr std::string_view GWidgetBlueprintPath = "/Script/UMG.WidgetBlueprint";
constexpr std::string_view GWidgetBlueprintGeneratedClassPath =
    "/Script/UMG.WidgetBlueprintGeneratedClass";
constexpr std::string_view GUserDefinedEnumPath = "/Script/Engine.UserDefinedEnum";
constexpr std::string_view GUserDefinedStructPath = "/Script/Engine.UserDefinedStruct";
constexpr std::string_view GBlueprintExtensionPath = "/Script/Engine.BlueprintExtension";
constexpr std::string_view GEdGraphPath = "/Script/Engine.EdGraph";
constexpr std::string_view GEdGraphNodePath = "/Script/Engine.EdGraphNode";

enum class ExpectedKind {
    any,
    object_ref,
    boolean,
    string,
    name,
    text,
    int32,
    int64,
    byte_enum,
    byte_plain,
    guid_struct,
    map,
    array,
    set,
    struct_value
};

struct FieldSpec {
    std::string_view name;
    ReflectedField field;
    ExpectedKind kind;
};

/** Field identity table keyed by property name and expected type family. */
const std::vector<FieldSpec>& field_specs() {
    static const std::vector<FieldSpec> specs = {
        {"BlueprintGuid", ReflectedField::blueprint_guid, ExpectedKind::guid_struct},
        {"ParentClass", ReflectedField::parent_class, ExpectedKind::object_ref},
        {"GeneratedClass", ReflectedField::generated_class, ExpectedKind::object_ref},
        {"SkeletonGeneratedClass", ReflectedField::skeleton_generated_class,
         ExpectedKind::object_ref},
        {"BlueprintType", ReflectedField::blueprint_type, ExpectedKind::byte_enum},
        {"bRecompileOnLoad", ReflectedField::b_recompile_on_load, ExpectedKind::boolean},
        {"BlueprintSystemVersion", ReflectedField::blueprint_system_version, ExpectedKind::int32},
        {"SimpleConstructionScript", ReflectedField::simple_construction_script,
         ExpectedKind::object_ref},
        {"UbergraphPages", ReflectedField::ubergraph_pages, ExpectedKind::array},
        {"FunctionGraphs", ReflectedField::function_graphs, ExpectedKind::array},
        {"DelegateSignatureGraphs", ReflectedField::delegate_signature_graphs, ExpectedKind::array},
        {"MacroGraphs", ReflectedField::macro_graphs, ExpectedKind::array},
        {"ComponentTemplates", ReflectedField::component_templates, ExpectedKind::array},
        {"Timelines", ReflectedField::timelines, ExpectedKind::array},
        {"ComponentClassOverrides", ReflectedField::component_class_overrides, ExpectedKind::array},
        {"InheritableComponentHandler", ReflectedField::inheritable_component_handler,
         ExpectedKind::object_ref},
        {"NewVariables", ReflectedField::new_variables, ExpectedKind::array},
        {"GeneratedVariables", ReflectedField::generated_variables, ExpectedKind::array},
        {"CategorySorting", ReflectedField::category_sorting, ExpectedKind::array},
        {"ImportedNamespaces", ReflectedField::imported_namespaces, ExpectedKind::set},
        {"ImplementedInterfaces", ReflectedField::implemented_interfaces, ExpectedKind::array},
        {"LastEditedDocuments", ReflectedField::last_edited_documents, ExpectedKind::array},
        {"Bookmarks", ReflectedField::bookmarks, ExpectedKind::map},
        {"BookmarkNodes", ReflectedField::bookmark_nodes, ExpectedKind::any},
        {"ComponentTemplateNameIndex", ReflectedField::component_template_name_index,
         ExpectedKind::map},
        {"Extensions", ReflectedField::extensions, ExpectedKind::array},
        {"Status", ReflectedField::blueprint_status, ExpectedKind::string},
        {"BlueprintDisplayName", ReflectedField::blueprint_display_name, ExpectedKind::string},
        {"BlueprintDescription", ReflectedField::blueprint_description, ExpectedKind::string},
        {"BlueprintNamespace", ReflectedField::blueprint_namespace, ExpectedKind::string},
        {"BlueprintCategory", ReflectedField::blueprint_category, ExpectedKind::string},
        {"HideCategories", ReflectedField::hide_categories, ExpectedKind::any},
        {"bDeprecate", ReflectedField::b_deprecate, ExpectedKind::boolean},
        {"ShouldCookPropertyGuidsValue", ReflectedField::should_cook_property_guids,
         ExpectedKind::boolean},
        {"bShouldCookPropertyGuidsValue", ReflectedField::should_cook_property_guids,
         ExpectedKind::boolean},
        {"CompileMode", ReflectedField::compile_mode, ExpectedKind::byte_enum},
        {"bHasBeenRegenerated", ReflectedField::b_has_been_regenerated, ExpectedKind::boolean},
        {"bIsRegeneratingOnLoad", ReflectedField::b_is_regenerating_on_load, ExpectedKind::boolean},
        {"bBeingCompiled", ReflectedField::b_being_compiled, ExpectedKind::boolean},
        {"bQueuedForCompilation", ReflectedField::b_queued_for_compilation, ExpectedKind::boolean},
        {"IntermediateGeneratedGraphs", ReflectedField::intermediate_generated_graphs,
         ExpectedKind::any},
        {"EventGraphs", ReflectedField::event_graphs, ExpectedKind::any},
        {"PRIVATE_CachedMacroInfo", ReflectedField::private_cached_macro_info, ExpectedKind::any},
        {"OldToNewComponentTemplateNames", ReflectedField::old_to_new_component_template_names,
         ExpectedKind::any},
        {"PropertyGuids", ReflectedField::property_guids, ExpectedKind::map},
        {"CookedPropertyGuids", ReflectedField::cooked_property_guids, ExpectedKind::map},
        {"NumReplicatedProperties", ReflectedField::num_replicated_properties, ExpectedKind::int32},
        {"bHasCookedComponentInstancingData",
         ReflectedField::b_has_cooked_component_instancing_data, ExpectedKind::boolean},
        {"bSupportsDynamicInstancedReference",
         ReflectedField::b_supports_dynamic_instanced_reference, ExpectedKind::boolean},
        {"bIsSparseClassDataSerializable", ReflectedField::b_is_sparse_class_data_serializable,
         ExpectedKind::boolean},
        {"bIsInternalClass", ReflectedField::b_is_internal_class, ExpectedKind::boolean},
        {"bIsNativePropertyInitFastPathDisabled",
         ReflectedField::b_is_native_property_init_fast_path_disabled, ExpectedKind::boolean},
        {"DynamicBindingObjects", ReflectedField::dynamic_binding_objects, ExpectedKind::array},
        {"FieldNotifies", ReflectedField::field_notifies, ExpectedKind::array},
        {"UberGraphFunction", ReflectedField::uber_graph_function, ExpectedKind::object_ref},
        {"FastCallPairs_DEPRECATED", ReflectedField::fast_call_pairs_deprecated,
         ExpectedKind::array},
        {"OverridenArchetypeForCDO", ReflectedField::overriden_archetype_for_cdo,
         ExpectedKind::object_ref},
        {"CalledFunctions", ReflectedField::called_functions, ExpectedKind::array},
        {"CookedComponentInstancingData", ReflectedField::cooked_component_instancing_data,
         ExpectedKind::map},
        {"TargetSkeleton", ReflectedField::target_skeleton, ExpectedKind::object_ref},
        {"Groups", ReflectedField::groups, ExpectedKind::array},
        {"bIsTemplate", ReflectedField::b_is_template, ExpectedKind::boolean},
        {"bUseMultiThreadedAnimationUpdate", ReflectedField::b_use_multithreaded_animation_update,
         ExpectedKind::boolean},
        {"bWarnAboutBlueprintUsage", ReflectedField::b_warn_about_blueprint_usage,
         ExpectedKind::boolean},
        {"bEnableLinkedAnimLayerInstanceSharing",
         ReflectedField::b_enable_linked_anim_layer_instance_sharing, ExpectedKind::boolean},
        {"Bindings", ReflectedField::bindings, ExpectedKind::array},
        {"Animations", ReflectedField::animations, ExpectedKind::array},
        {"WidgetVariableNameToGuidMap", ReflectedField::widget_variable_name_to_guid_map,
         ExpectedKind::map},
        {"PaletteCategory", ReflectedField::palette_category, ExpectedKind::string},
        {"bCanCallInitializedWithoutPlayerContext",
         ReflectedField::b_can_call_initialized_without_player_context, ExpectedKind::boolean},
        {"WidgetTree", ReflectedField::widget_tree, ExpectedKind::object_ref},
        {"WidgetGeneratedClass", ReflectedField::widget_generated_class, ExpectedKind::object_ref},
        {"DisplayNameMap", ReflectedField::display_name_map, ExpectedKind::map},
        {"Guid", ReflectedField::user_struct_guid, ExpectedKind::guid_struct},
        {"Status", ReflectedField::user_struct_status, ExpectedKind::byte_plain},
        {"PropertyIDs", ReflectedField::property_ids, ExpectedKind::array},
        {"EditorData", ReflectedField::editor_data, ExpectedKind::object_ref},
        {"Data", ReflectedField::user_struct_data, ExpectedKind::any},
        {"Schema", ReflectedField::schema, ExpectedKind::object_ref},
        {"Nodes", ReflectedField::nodes, ExpectedKind::array},
        {"bEditable", ReflectedField::b_editable, ExpectedKind::boolean},
        {"bAllowDeletion", ReflectedField::b_allow_deletion, ExpectedKind::boolean},
        {"bAllowRenaming", ReflectedField::b_allow_renaming, ExpectedKind::boolean},
        {"SubGraphs", ReflectedField::subgraphs, ExpectedKind::array},
        {"GraphGuid", ReflectedField::graph_guid, ExpectedKind::guid_struct},
        {"InterfaceGuid", ReflectedField::interface_guid, ExpectedKind::guid_struct},
        {"DeprecatedPins", ReflectedField::deprecated_pins, ExpectedKind::any},
        {"NodePosX", ReflectedField::node_pos_x, ExpectedKind::int32},
        {"NodePosY", ReflectedField::node_pos_y, ExpectedKind::int32},
        {"NodeWidth", ReflectedField::node_width, ExpectedKind::int32},
        {"NodeHeight", ReflectedField::node_height, ExpectedKind::int32},
        {"AdvancedPinDisplay", ReflectedField::advanced_pin_display, ExpectedKind::byte_enum},
        {"EnabledState", ReflectedField::enabled_state, ExpectedKind::byte_enum},
        {"NodeComment", ReflectedField::node_comment, ExpectedKind::string},
        {"ErrorType", ReflectedField::error_type, ExpectedKind::int32},
        {"ErrorMsg", ReflectedField::error_msg, ExpectedKind::string},
        {"NodeGuid", ReflectedField::node_guid, ExpectedKind::guid_struct}};
    return specs;
}

/** Returns true for object-reference root type names. */
bool is_object_reference_type(std::string_view name) {
    return name == "ObjectProperty" || name == "ClassProperty" || name == "WeakObjectProperty" ||
           name == "LazyObjectProperty" || name == "InterfaceProperty" ||
           name == "SoftObjectProperty" || name == "SoftClassProperty" ||
           name == "AssetObjectProperty";
}

/** Checks a tag root type against an expected type family. */
bool type_matches(ExpectedKind kind, const TaggedPropertyTag& tag) {
    const std::string_view name = tag.root_type_name;
    switch (kind) {
    case ExpectedKind::any:
        return true;
    case ExpectedKind::object_ref:
        return is_object_reference_type(name);
    case ExpectedKind::boolean:
        return name == "BoolProperty";
    case ExpectedKind::string:
        return name == "StrProperty" || name == "Utf8StrProperty" || name == "AnsiStrProperty";
    case ExpectedKind::name:
        return name == "NameProperty";
    case ExpectedKind::text:
        return name == "TextProperty";
    case ExpectedKind::int32:
        return name == "IntProperty";
    case ExpectedKind::int64:
        return name == "Int64Property" || name == "UInt64Property";
    case ExpectedKind::byte_enum:
        return name == "ByteProperty" || name == "EnumProperty";
    case ExpectedKind::byte_plain:
        return name == "ByteProperty";
    case ExpectedKind::guid_struct:
    case ExpectedKind::struct_value:
        return name == "StructProperty";
    case ExpectedKind::map:
        return name == "MapProperty";
    case ExpectedKind::array:
        return name == "ArrayProperty";
    case ExpectedKind::set:
        return name == "SetProperty";
    }
    return false;
}

/** Resolves the blueprint field identity by effective name and type family. */
ReflectedField match_field_identity(const ReflectedTag& record) {
    if (record.tag.has_array_index && record.tag.array_index != 0) {
        return ReflectedField::unknown;
    }
    for (const FieldSpec& spec : field_specs()) {
        if (spec.name == record.effective_name && type_matches(spec.kind, record.tag)) {
            return spec.field;
        }
    }
    return ReflectedField::unknown;
}

/** Returns true for an ArrayProperty of custom BPVariableDescription structs. */
bool is_variable_array_tag(const TaggedPropertyTag& tag) {
    if (tag.root_type_name != "ArrayProperty" || tag.type_tree.empty()) {
        return false;
    }
    const TypeNameNode& root = tag.type_tree.front();
    if (root.children.size() != 1U) {
        return false;
    }
    const TypeNameNode& inner = root.children[0];
    if (inner.name_text != "StructProperty" || inner.children.empty()) {
        return false;
    }
    const std::string& struct_name = inner.children[0].name_text;
    return struct_name == "BPVariableDescription" || struct_name == "FBPVariableDescription";
}

/** Renders a tag's type tree into text, returning empty on failure. */
std::string render_type_tree(const Package& package, const TaggedPropertyTag& tag) {
    const ValueResult<PropertyTypeSpec> type = value_detail::build_property_type_spec(package, tag);
    if (!type) {
        return std::string();
    }
    return value_detail::render_property_type(*type);
}

/** Extracts Name -> FGuid entries from a decoded MapProperty document. */
Status extract_map_entries(const DecodedPropertyValue& document,
                           std::vector<GuidMapEntry>& out_entries) {
    using namespace blueprint_value;
    const DecodedValueNode* root = node_at(document, 0U);
    if (root == nullptr || root->kind != GValueKindMap) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "GUID map value is not a decoded MapProperty", GSection));
    }
    for (const std::uint32_t pair : child_nodes(document, 0U)) {
        const DecodedValueNode* pair_node = node_at(document, pair);
        if (pair_node == nullptr || pair_node->kind != GValueKindMapPair ||
            pair_node->role != GValueRoleMapEntry) {
            continue;
        }
        const std::vector<std::uint32_t> parts = child_nodes(document, pair);
        if (parts.size() != 2U) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "GUID map entry does not contain key and value",
                                              GSection));
        }
        GuidMapEntry entry;
        ValueResult<NameRef> name = node_to_name(document, parts[0]);
        if (!name) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "GUID map key is not an FName", GSection));
        }
        entry.name = *name;
        ValueResult<std::string> name_text = node_to_string(document, parts[0]);
        if (!name_text) {
            return std::unexpected(name_text.error());
        }
        entry.name_text = std::move(*name_text);
        ValueResult<Guid> guid = node_to_guid(document, parts[1]);
        if (!guid) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "GUID map value is not a native FGuid struct",
                                              GSection));
        }
        entry.guid = *guid;
        out_entries.push_back(std::move(entry));
    }
    return {};
}

/** Looks up a map entry by GUID bytes. */
const GuidMapEntry* find_map_entry_by_guid(const std::vector<GuidMapEntry>& entries,
                                           const Guid& guid) {
    for (const GuidMapEntry& entry : entries) {
        if (entry.guid == guid) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace

ValueResult<ReflectedObject> parse_reflected_object(const Package& package,
                                                    std::uint32_t export_index,
                                                    const ReflectedFrame& frame, std::uint32_t kind,
                                                    std::string class_path) {
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export payload is unavailable", GSection));
    }
    if (frame.stream_offset > payload.size() ||
        frame.stream_length > payload.size() - frame.stream_offset ||
        frame.native_tail_offset > payload.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Blueprint reflected frame exceeds the export payload",
                                          GSection));
    }
    ReflectedObject result;
    result.frame = frame;
    result.export_index = export_index;
    result.kind = kind;
    result.class_path = std::move(class_path);
    result.stream_bytes.assign(
        payload.begin() + static_cast<std::ptrdiff_t>(frame.stream_offset),
        payload.begin() + static_cast<std::ptrdiff_t>(frame.stream_offset + frame.stream_length));
    result.trailing_bytes.assign(
        payload.begin() + static_cast<std::ptrdiff_t>(frame.native_tail_offset), payload.end());

    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed = parse_tagged_property_stream(
        result.stream_bytes, frame.class_stream, versions, package.names, package.limits,
        diagnostics, package.byte_swapped, true);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->consumed_size != result.stream_bytes.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Reflected stream does not end exactly at None",
                                          GSection));
    }

    for (const TaggedPropertyTag& tag : parsed->properties) {
        if (tag.terminator) {
            continue;
        }
        ReflectedTag record;
        record.tag = tag;
        record.stored_name = tag.name_text;
        record.root_type_name = tag.root_type_name;
        record.type_tree_text = render_type_tree(package, tag);
        record.has_value_bytes = tag.has_value_bytes;
        record.skipped_serialize = tag.skipped_serialize;
        record.modern = tag.modern;
        record.effective_name = record.stored_name;

        if (is_variable_array_tag(tag)) {
            record.state = ReflectedTagState::custom;
            result.tags.push_back(std::move(record));
            continue;
        }

        const std::uint64_t value_end = tag.value_offset + tag.value_size;
        if (value_end > result.stream_bytes.size() || tag.value_offset > value_end) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Reflected tag value exceeds the stream", GSection,
                                              tag.value_offset));
        }
        const std::span<const std::uint8_t> value_bytes(
            result.stream_bytes.data() + static_cast<std::size_t>(tag.value_offset),
            static_cast<std::size_t>(tag.value_size));
        ValueResult<DecodedPropertyValue> decoded =
            decode_tagged_property_value(package, tag, value_bytes, package.limits);
        if (decoded) {
            record.document = std::move(*decoded);
            const bool root_unknown = !record.document.nodes.empty() &&
                                      record.document.nodes[0].kind == GValueKindUnknown;
            record.state =
                root_unknown ? ReflectedTagState::opaque_unsupported : ReflectedTagState::decoded;
        } else if (decoded.error().category == ErrorCategory::malformed_property ||
                   decoded.error().category == ErrorCategory::malformed_structure) {
            return std::unexpected(decoded.error());
        } else {
            record.state = ReflectedTagState::opaque_unsupported;
        }
        result.tags.push_back(std::move(record));
    }

    for (std::size_t index = 0U; index < result.tags.size(); ++index) {
        const ReflectedTag& record = result.tags[index];
        if (record.stored_name == "PropertyGuids" && (record.root_type_name == "MapProperty") &&
            record.state == ReflectedTagState::decoded) {
            const Status extracted = extract_map_entries(record.document, result.property_guids);
            if (!extracted) {
                return std::unexpected(extracted.error());
            }
        }
        if (record.stored_name == "CookedPropertyGuids" &&
            (record.root_type_name == "MapProperty") &&
            record.state == ReflectedTagState::decoded) {
            const Status extracted =
                extract_map_entries(record.document, result.cooked_property_guids);
            if (!extracted) {
                return std::unexpected(extracted.error());
            }
        }
    }

    for (ReflectedTag& record : result.tags) {
        if (record.tag.has_property_guid) {
            const GuidMapEntry* mapped =
                find_map_entry_by_guid(result.property_guids, record.tag.property_guid);
            if (mapped != nullptr) {
                record.has_guid_mapped_name = true;
                record.guid_mapped_name = mapped->name_text;
                record.effective_name = mapped->name_text;
                record.guid_redirected = mapped->name_text != record.stored_name;
            }
        }
        record.field = match_field_identity(record);
    }
    return result;
}

const ReflectedTag* find_tag(const ReflectedObject& object, ReflectedField field) {
    for (const ReflectedTag& record : object.tags) {
        if (record.field == field) {
            return &record;
        }
    }
    return nullptr;
}

ReflectedTag* find_tag_mutable(ReflectedObject& object, ReflectedField field) {
    for (ReflectedTag& record : object.tags) {
        if (record.field == field) {
            return &record;
        }
    }
    return nullptr;
}

Status extract_guid_map(const DecodedPropertyValue& document,
                        std::vector<GuidMapEntry>& out_entries) {
    return extract_map_entries(document, out_entries);
}

/** Verifies a resolved native class path against the serialized import chain. */
bool verified_native_class_path(const Package& package, std::int32_t class_index,
                                const std::string& path) {
    const std::size_t separator = path.find_last_of('.');
    if (separator == std::string::npos || separator == 0U || separator + 1U >= path.size()) {
        return false;
    }
    return is_exact_native_class(package, class_index, std::string_view(path).substr(0U, separator),
                                 std::string_view(path).substr(separator + 1U));
}

std::uint32_t classify_object_path(const Package& package, std::int32_t class_index) {
    if (class_index == 0) {
        return object_kind::unknown;
    }
    const ValueResult<std::string> path = resolve_object_path(package, class_index, {});
    if (!path) {
        return object_kind::unknown;
    }
    if (package_ascii_name_equal(*path, GBlueprintPath)) {
        return verified_native_class_path(package, class_index, *path) ? object_kind::blueprint
                                                                       : object_kind::unknown;
    }
    if (package_ascii_name_equal(*path, GBlueprintCorePath)) {
        return verified_native_class_path(package, class_index, *path) ? object_kind::blueprint_core
                                                                       : object_kind::unknown;
    }
    if (package_ascii_name_equal(*path, GBlueprintGeneratedClassPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? object_kind::blueprint_generated_class
                   : object_kind::unknown;
    }
    if (package_ascii_name_equal(*path, GAnimBlueprintPath)) {
        return verified_native_class_path(package, class_index, *path) ? object_kind::anim_blueprint
                                                                       : object_kind::unknown;
    }
    if (package_ascii_name_equal(*path, GAnimBlueprintGeneratedClassPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? object_kind::anim_bp_generated_class
                   : object_kind::unknown;
    }
    if (package_ascii_name_equal(*path, GWidgetBlueprintPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? object_kind::widget_blueprint
                   : object_kind::unknown;
    }
    if (package_ascii_name_equal(*path, GWidgetBlueprintGeneratedClassPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? object_kind::widget_bp_generated_class
                   : object_kind::unknown;
    }
    if (package_ascii_name_equal(*path, GUserDefinedEnumPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? object_kind::user_defined_enum
                   : object_kind::unknown;
    }
    if (package_ascii_name_equal(*path, GUserDefinedStructPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? object_kind::user_defined_struct
                   : object_kind::unknown;
    }
    if (package_ascii_name_equal(*path, GBlueprintExtensionPath)) {
        return verified_native_class_path(package, class_index, *path) ? object_kind::extension
                                                                       : object_kind::unknown;
    }
    if (package_ascii_name_equal(*path, GEdGraphPath)) {
        return verified_native_class_path(package, class_index, *path) ? object_kind::ed_graph
                                                                       : object_kind::unknown;
    }
    if (package_ascii_name_equal(*path, GEdGraphNodePath)) {
        return verified_native_class_path(package, class_index, *path) ? object_kind::ed_graph_node
                                                                       : object_kind::unknown;
    }
    return object_kind::unknown;
}

} // namespace libuasset::blueprint_reflected
