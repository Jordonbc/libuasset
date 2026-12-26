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
    std::uint32_t id;
    ExpectedKind kind;
};

/** Field identity table keyed by property name and expected type family. */
const std::vector<FieldSpec>& field_specs() {
    static const std::vector<FieldSpec> specs = {
        {"BlueprintGuid", UASSET_BLUEPRINT_FIELD_BLUEPRINT_GUID, ExpectedKind::guid_struct},
        {"ParentClass", UASSET_BLUEPRINT_FIELD_PARENT_CLASS, ExpectedKind::object_ref},
        {"GeneratedClass", UASSET_BLUEPRINT_FIELD_GENERATED_CLASS, ExpectedKind::object_ref},
        {"SkeletonGeneratedClass", UASSET_BLUEPRINT_FIELD_SKELETON_GENERATED_CLASS,
         ExpectedKind::object_ref},
        {"BlueprintType", UASSET_BLUEPRINT_FIELD_BLUEPRINT_TYPE, ExpectedKind::byte_enum},
        {"bRecompileOnLoad", UASSET_BLUEPRINT_FIELD_B_RECOMPILE_ON_LOAD, ExpectedKind::boolean},
        {"BlueprintSystemVersion", UASSET_BLUEPRINT_FIELD_BLUEPRINT_SYSTEM_VERSION,
         ExpectedKind::int32},
        {"SimpleConstructionScript", UASSET_BLUEPRINT_FIELD_SIMPLE_CONSTRUCTION_SCRIPT,
         ExpectedKind::object_ref},
        {"UbergraphPages", UASSET_BLUEPRINT_FIELD_UBERGRAPH_PAGES, ExpectedKind::array},
        {"FunctionGraphs", UASSET_BLUEPRINT_FIELD_FUNCTION_GRAPHS, ExpectedKind::array},
        {"DelegateSignatureGraphs", UASSET_BLUEPRINT_FIELD_DELEGATE_SIGNATURE_GRAPHS,
         ExpectedKind::array},
        {"MacroGraphs", UASSET_BLUEPRINT_FIELD_MACRO_GRAPHS, ExpectedKind::array},
        {"ComponentTemplates", UASSET_BLUEPRINT_FIELD_COMPONENT_TEMPLATES, ExpectedKind::array},
        {"Timelines", UASSET_BLUEPRINT_FIELD_TIMELINES, ExpectedKind::array},
        {"ComponentClassOverrides", UASSET_BLUEPRINT_FIELD_COMPONENT_CLASS_OVERRIDES,
         ExpectedKind::array},
        {"InheritableComponentHandler", UASSET_BLUEPRINT_FIELD_INHERITABLE_COMPONENT_HANDLER,
         ExpectedKind::object_ref},
        {"NewVariables", UASSET_BLUEPRINT_FIELD_NEW_VARIABLES, ExpectedKind::array},
        {"GeneratedVariables", UASSET_BLUEPRINT_FIELD_GENERATED_VARIABLES, ExpectedKind::array},
        {"CategorySorting", UASSET_BLUEPRINT_FIELD_CATEGORY_SORTING, ExpectedKind::array},
        {"ImportedNamespaces", UASSET_BLUEPRINT_FIELD_IMPORTED_NAMESPACES, ExpectedKind::set},
        {"ImplementedInterfaces", UASSET_BLUEPRINT_FIELD_IMPLEMENTED_INTERFACES, ExpectedKind::array},
        {"LastEditedDocuments", UASSET_BLUEPRINT_FIELD_LAST_EDITED_DOCUMENTS, ExpectedKind::array},
        {"Bookmarks", UASSET_BLUEPRINT_FIELD_BOOKMARKS, ExpectedKind::map},
        {"BookmarkNodes", UASSET_BLUEPRINT_FIELD_BOOKMARK_NODES, ExpectedKind::any},
        {"ComponentTemplateNameIndex", UASSET_BLUEPRINT_FIELD_COMPONENT_TEMPLATE_NAME_INDEX,
         ExpectedKind::map},
        {"Extensions", UASSET_BLUEPRINT_FIELD_EXTENSIONS, ExpectedKind::array},
        {"Status", UASSET_BLUEPRINT_FIELD_BLUEPRINT_STATUS, ExpectedKind::string},
        {"BlueprintDisplayName", UASSET_BLUEPRINT_FIELD_BLUEPRINT_DISPLAY_NAME, ExpectedKind::string},
        {"BlueprintDescription", UASSET_BLUEPRINT_FIELD_BLUEPRINT_DESCRIPTION, ExpectedKind::string},
        {"BlueprintNamespace", UASSET_BLUEPRINT_FIELD_BLUEPRINT_NAMESPACE, ExpectedKind::string},
        {"BlueprintCategory", UASSET_BLUEPRINT_FIELD_BLUEPRINT_CATEGORY, ExpectedKind::string},
        {"HideCategories", UASSET_BLUEPRINT_FIELD_HIDE_CATEGORIES, ExpectedKind::any},
        {"bDeprecate", UASSET_BLUEPRINT_FIELD_B_DEPRECATE, ExpectedKind::boolean},
        {"ShouldCookPropertyGuidsValue", UASSET_BLUEPRINT_FIELD_SHOULD_COOK_PROPERTY_GUIDS,
         ExpectedKind::boolean},
        {"bShouldCookPropertyGuidsValue", UASSET_BLUEPRINT_FIELD_SHOULD_COOK_PROPERTY_GUIDS,
         ExpectedKind::boolean},
        {"CompileMode", UASSET_BLUEPRINT_FIELD_COMPILE_MODE, ExpectedKind::byte_enum},
        {"bHasBeenRegenerated", UASSET_BLUEPRINT_FIELD_B_HAS_BEEN_REGENERATED, ExpectedKind::boolean},
        {"bIsRegeneratingOnLoad", UASSET_BLUEPRINT_FIELD_B_IS_REGENERATING_ON_LOAD,
         ExpectedKind::boolean},
        {"bBeingCompiled", UASSET_BLUEPRINT_FIELD_B_BEING_COMPILED, ExpectedKind::boolean},
        {"bQueuedForCompilation", UASSET_BLUEPRINT_FIELD_B_QUEUED_FOR_COMPILATION,
         ExpectedKind::boolean},
        {"IntermediateGeneratedGraphs", UASSET_BLUEPRINT_FIELD_INTERMEDIATE_GENERATED_GRAPHS,
         ExpectedKind::any},
        {"EventGraphs", UASSET_BLUEPRINT_FIELD_EVENT_GRAPHS, ExpectedKind::any},
        {"PRIVATE_CachedMacroInfo", UASSET_BLUEPRINT_FIELD_PRIVATE_CACHED_MACRO_INFO,
         ExpectedKind::any},
        {"OldToNewComponentTemplateNames", UASSET_BLUEPRINT_FIELD_OLD_TO_NEW_COMPONENT_TEMPLATE_NAMES,
         ExpectedKind::any},
        {"PropertyGuids", UASSET_BLUEPRINT_FIELD_PROPERTY_GUIDS, ExpectedKind::map},
        {"CookedPropertyGuids", UASSET_BLUEPRINT_FIELD_COOKED_PROPERTY_GUIDS, ExpectedKind::map},
        {"NumReplicatedProperties", UASSET_BLUEPRINT_FIELD_NUM_REPLICATED_PROPERTIES,
         ExpectedKind::int32},
        {"bHasCookedComponentInstancingData",
         UASSET_BLUEPRINT_FIELD_B_HAS_COOKED_COMPONENT_INSTANCING_DATA, ExpectedKind::boolean},
        {"bSupportsDynamicInstancedReference",
         UASSET_BLUEPRINT_FIELD_B_SUPPORTS_DYNAMIC_INSTANCED_REFERENCE, ExpectedKind::boolean},
        {"bIsSparseClassDataSerializable", UASSET_BLUEPRINT_FIELD_B_IS_SPARSE_CLASS_DATA_SERIALIZABLE,
         ExpectedKind::boolean},
        {"bIsInternalClass", UASSET_BLUEPRINT_FIELD_B_IS_INTERNAL_CLASS, ExpectedKind::boolean},
        {"bIsNativePropertyInitFastPathDisabled",
         UASSET_BLUEPRINT_FIELD_B_IS_NATIVE_PROPERTY_INIT_FAST_PATH_DISABLED, ExpectedKind::boolean},
        {"DynamicBindingObjects", UASSET_BLUEPRINT_FIELD_DYNAMIC_BINDING_OBJECTS, ExpectedKind::array},
        {"FieldNotifies", UASSET_BLUEPRINT_FIELD_FIELD_NOTIFIES, ExpectedKind::array},
        {"UberGraphFunction", UASSET_BLUEPRINT_FIELD_UBER_GRAPH_FUNCTION, ExpectedKind::object_ref},
        {"FastCallPairs_DEPRECATED", UASSET_BLUEPRINT_FIELD_FAST_CALL_PAIRS_DEPRECATED,
         ExpectedKind::array},
        {"OverridenArchetypeForCDO", UASSET_BLUEPRINT_FIELD_OVERRIDEN_ARCHETYPE_FOR_CDO,
         ExpectedKind::object_ref},
        {"CalledFunctions", UASSET_BLUEPRINT_FIELD_CALLED_FUNCTIONS, ExpectedKind::array},
        {"CookedComponentInstancingData", UASSET_BLUEPRINT_FIELD_COOKED_COMPONENT_INSTANCING_DATA,
         ExpectedKind::map},
        {"TargetSkeleton", UASSET_BLUEPRINT_FIELD_TARGET_SKELETON, ExpectedKind::object_ref},
        {"Groups", UASSET_BLUEPRINT_FIELD_GROUPS, ExpectedKind::array},
        {"bIsTemplate", UASSET_BLUEPRINT_FIELD_B_IS_TEMPLATE, ExpectedKind::boolean},
        {"bUseMultiThreadedAnimationUpdate",
         UASSET_BLUEPRINT_FIELD_B_USE_MULTITHREADED_ANIMATION_UPDATE, ExpectedKind::boolean},
        {"bWarnAboutBlueprintUsage", UASSET_BLUEPRINT_FIELD_B_WARN_ABOUT_BLUEPRINT_USAGE,
         ExpectedKind::boolean},
        {"bEnableLinkedAnimLayerInstanceSharing",
         UASSET_BLUEPRINT_FIELD_B_ENABLE_LINKED_ANIM_LAYER_INSTANCE_SHARING, ExpectedKind::boolean},
        {"Bindings", UASSET_BLUEPRINT_FIELD_BINDINGS, ExpectedKind::array},
        {"Animations", UASSET_BLUEPRINT_FIELD_ANIMATIONS, ExpectedKind::array},
        {"WidgetVariableNameToGuidMap", UASSET_BLUEPRINT_FIELD_WIDGET_VARIABLE_NAME_TO_GUID_MAP,
         ExpectedKind::map},
        {"PaletteCategory", UASSET_BLUEPRINT_FIELD_PALETTE_CATEGORY, ExpectedKind::string},
        {"bCanCallInitializedWithoutPlayerContext",
         UASSET_BLUEPRINT_FIELD_B_CAN_CALL_INITIALIZED_WITHOUT_PLAYER_CONTEXT, ExpectedKind::boolean},
        {"WidgetTree", UASSET_BLUEPRINT_FIELD_WIDGET_TREE, ExpectedKind::object_ref},
        {"WidgetGeneratedClass", UASSET_BLUEPRINT_FIELD_WIDGET_GENERATED_CLASS,
         ExpectedKind::object_ref},
        {"DisplayNameMap", UASSET_BLUEPRINT_FIELD_DISPLAY_NAME_MAP, ExpectedKind::map},
        {"Guid", UASSET_BLUEPRINT_FIELD_USER_STRUCT_GUID, ExpectedKind::guid_struct},
        {"Status", UASSET_BLUEPRINT_FIELD_USER_STRUCT_STATUS, ExpectedKind::byte_plain},
        {"PropertyIDs", UASSET_BLUEPRINT_FIELD_PROPERTY_IDS, ExpectedKind::array},
        {"EditorData", UASSET_BLUEPRINT_FIELD_EDITOR_DATA, ExpectedKind::object_ref},
        {"Data", UASSET_BLUEPRINT_FIELD_USER_STRUCT_DATA, ExpectedKind::any},
        {"Schema", UASSET_BLUEPRINT_FIELD_SCHEMA, ExpectedKind::object_ref},
        {"Nodes", UASSET_BLUEPRINT_FIELD_NODES, ExpectedKind::array},
        {"bEditable", UASSET_BLUEPRINT_FIELD_B_EDITABLE, ExpectedKind::boolean},
        {"bAllowDeletion", UASSET_BLUEPRINT_FIELD_B_ALLOW_DELETION, ExpectedKind::boolean},
        {"bAllowRenaming", UASSET_BLUEPRINT_FIELD_B_ALLOW_RENAMING, ExpectedKind::boolean},
        {"SubGraphs", UASSET_BLUEPRINT_FIELD_SUBGRAPHS, ExpectedKind::array},
        {"GraphGuid", UASSET_BLUEPRINT_FIELD_GRAPH_GUID, ExpectedKind::guid_struct},
        {"InterfaceGuid", UASSET_BLUEPRINT_FIELD_INTERFACE_GUID, ExpectedKind::guid_struct},
        {"DeprecatedPins", UASSET_BLUEPRINT_FIELD_DEPRECATED_PINS, ExpectedKind::any},
        {"NodePosX", UASSET_BLUEPRINT_FIELD_NODE_POS_X, ExpectedKind::int32},
        {"NodePosY", UASSET_BLUEPRINT_FIELD_NODE_POS_Y, ExpectedKind::int32},
        {"NodeWidth", UASSET_BLUEPRINT_FIELD_NODE_WIDTH, ExpectedKind::int32},
        {"NodeHeight", UASSET_BLUEPRINT_FIELD_NODE_HEIGHT, ExpectedKind::int32},
        {"AdvancedPinDisplay", UASSET_BLUEPRINT_FIELD_ADVANCED_PIN_DISPLAY, ExpectedKind::byte_enum},
        {"EnabledState", UASSET_BLUEPRINT_FIELD_ENABLED_STATE, ExpectedKind::byte_enum},
        {"NodeComment", UASSET_BLUEPRINT_FIELD_NODE_COMMENT, ExpectedKind::string},
        {"ErrorType", UASSET_BLUEPRINT_FIELD_ERROR_TYPE, ExpectedKind::int32},
        {"ErrorMsg", UASSET_BLUEPRINT_FIELD_ERROR_MSG, ExpectedKind::string},
        {"NodeGuid", UASSET_BLUEPRINT_FIELD_NODE_GUID, ExpectedKind::guid_struct}};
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
std::uint32_t match_field_identity(const ReflectedTag& record) {
    if (record.tag.has_array_index && record.tag.array_index != 0) {
        return UASSET_BLUEPRINT_FIELD_UNKNOWN;
    }
    for (const FieldSpec& spec : field_specs()) {
        if (spec.name == record.effective_name && type_matches(spec.kind, record.tag)) {
            return spec.id;
        }
    }
    return UASSET_BLUEPRINT_FIELD_UNKNOWN;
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
    if (root == nullptr || root->kind != UASSET_VALUE_MAP) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "GUID map value is not a decoded MapProperty", GSection));
    }
    for (const std::uint32_t pair : child_nodes(document, 0U)) {
        const DecodedValueNode* pair_node = node_at(document, pair);
        if (pair_node == nullptr || pair_node->kind != UASSET_VALUE_MAP_PAIR ||
            pair_node->role != UASSET_VALUE_ROLE_MAP_ENTRY) {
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
                                                    const uasset_object_property_frame& frame,
                                                    std::uint32_t kind, std::string class_path) {
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export payload is unavailable", GSection));
    }
    if (frame.stream.offset > payload.size() ||
        frame.stream.length > payload.size() - frame.stream.offset ||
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
        payload.begin() + static_cast<std::ptrdiff_t>(frame.stream.offset),
        payload.begin() + static_cast<std::ptrdiff_t>(frame.stream.offset + frame.stream.length));
    result.trailing_bytes.assign(
        payload.begin() + static_cast<std::ptrdiff_t>(frame.native_tail_offset), payload.end());

    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed = parse_tagged_property_stream(
        result.stream_bytes, frame.stream.class_stream != 0U, versions, package.names,
        package.limits, diagnostics, package.byte_swapped, true);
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
            record.decode_state = UASSET_BLUEPRINT_TAG_CUSTOM;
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
            const bool root_unknown =
                !record.document.nodes.empty() && record.document.nodes[0].kind == UASSET_VALUE_UNKNOWN;
            record.decode_state =
                root_unknown ? UASSET_BLUEPRINT_TAG_OPAQUE_UNSUPPORTED : UASSET_BLUEPRINT_TAG_DECODED;
        } else if (decoded.error().category == ErrorCategory::malformed_property ||
                   decoded.error().category == ErrorCategory::malformed_structure) {
            return std::unexpected(decoded.error());
        } else {
            record.decode_state = UASSET_BLUEPRINT_TAG_OPAQUE_UNSUPPORTED;
        }
        result.tags.push_back(std::move(record));
    }

    for (std::size_t index = 0U; index < result.tags.size(); ++index) {
        const ReflectedTag& record = result.tags[index];
        if (record.stored_name == "PropertyGuids" && (record.root_type_name == "MapProperty") &&
            record.decode_state == UASSET_BLUEPRINT_TAG_DECODED) {
            const Status extracted = extract_map_entries(record.document, result.property_guids);
            if (!extracted) {
                return std::unexpected(extracted.error());
            }
        }
        if (record.stored_name == "CookedPropertyGuids" &&
            (record.root_type_name == "MapProperty") &&
            record.decode_state == UASSET_BLUEPRINT_TAG_DECODED) {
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
        record.field_id = match_field_identity(record);
    }
    return result;
}

const ReflectedTag* find_tag(const ReflectedObject& object, std::uint32_t field_id) {
    for (const ReflectedTag& record : object.tags) {
        if (record.field_id == field_id) {
            return &record;
        }
    }
    return nullptr;
}

ReflectedTag* find_tag_mutable(ReflectedObject& object, std::uint32_t field_id) {
    for (ReflectedTag& record : object.tags) {
        if (record.field_id == field_id) {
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
        return UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    const ValueResult<std::string> path = resolve_object_path(package, class_index, {});
    if (!path) {
        return UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    if (package_ascii_name_equal(*path, GBlueprintPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? UASSET_BLUEPRINT_OBJECT_BLUEPRINT
                   : UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    if (package_ascii_name_equal(*path, GBlueprintCorePath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? UASSET_BLUEPRINT_OBJECT_BLUEPRINT_CORE
                   : UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    if (package_ascii_name_equal(*path, GBlueprintGeneratedClassPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? UASSET_BLUEPRINT_OBJECT_BLUEPRINT_GENERATED_CLASS
                   : UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    if (package_ascii_name_equal(*path, GAnimBlueprintPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? UASSET_BLUEPRINT_OBJECT_ANIM_BLUEPRINT
                   : UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    if (package_ascii_name_equal(*path, GAnimBlueprintGeneratedClassPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? UASSET_BLUEPRINT_OBJECT_ANIM_BP_GENERATED_CLASS
                   : UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    if (package_ascii_name_equal(*path, GWidgetBlueprintPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? UASSET_BLUEPRINT_OBJECT_WIDGET_BLUEPRINT
                   : UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    if (package_ascii_name_equal(*path, GWidgetBlueprintGeneratedClassPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? UASSET_BLUEPRINT_OBJECT_WIDGET_BP_GENERATED_CLASS
                   : UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    if (package_ascii_name_equal(*path, GUserDefinedEnumPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? UASSET_BLUEPRINT_OBJECT_USER_DEFINED_ENUM
                   : UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    if (package_ascii_name_equal(*path, GUserDefinedStructPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? UASSET_BLUEPRINT_OBJECT_USER_DEFINED_STRUCT
                   : UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    if (package_ascii_name_equal(*path, GBlueprintExtensionPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? UASSET_BLUEPRINT_OBJECT_EXTENSION
                   : UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    if (package_ascii_name_equal(*path, GEdGraphPath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? UASSET_BLUEPRINT_OBJECT_ED_GRAPH
                   : UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    if (package_ascii_name_equal(*path, GEdGraphNodePath)) {
        return verified_native_class_path(package, class_index, *path)
                   ? UASSET_BLUEPRINT_OBJECT_ED_GRAPH_NODE
                   : UASSET_BLUEPRINT_OBJECT_UNKNOWN;
    }
    return UASSET_BLUEPRINT_OBJECT_UNKNOWN;
}

} // namespace libuasset::blueprint_reflected
