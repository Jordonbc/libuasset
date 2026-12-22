#include "blueprint_objects_decode.h"

#include <string_view>
#include <utility>

#include "binary_io.h"
#include "blueprint_value_node.h"
#include "package_object_class.h"
#include "properties.h"
#include "property_values.h"
#include "property_values_detail.h"

namespace libuasset::blueprint_objects {
namespace {

constexpr const char* GSection = "blueprint";
constexpr std::int32_t kMaxVariableEntries = 65536;
constexpr std::size_t kMinVariableStreamBytes = 8U;
constexpr std::string_view GInterfacePath = "/Script/CoreUObject.Interface";
constexpr std::string_view GFunctionLibraryPath = "/Script/Engine.BlueprintFunctionLibrary";

/** Parses an ArrayProperty of nested tagged FBPVariableDescription streams. */
ValueResult<std::vector<blueprint_variable::DecodedVariable>> decode_variable_array(
    const Package& package, std::span<const std::uint8_t> bytes, const BlueprintFormat& format) {
    BinaryReader reader(bytes, format.swapped);
    std::int32_t count = 0;
    const Status count_status = reader.read_i32(count);
    if (!count_status) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Variable array count is truncated", GSection));
    }
    if (count < 0 || count > kMaxVariableEntries) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Variable array count is invalid", GSection));
    }
    const std::uint64_t unsigned_count = static_cast<std::uint64_t>(count);
    if (unsigned_count > reader.remaining() / kMinVariableStreamBytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Variable array count exceeds remaining bytes",
                                          GSection));
    }
    std::vector<blueprint_variable::DecodedVariable> result;
    result.reserve(static_cast<std::size_t>(unsigned_count));
    for (std::int32_t index = 0; index < count; ++index) {
        const std::span<const std::uint8_t> remaining =
            bytes.subspan(static_cast<std::size_t>(reader.position()));
        std::size_t consumed = 0U;
        ValueResult<blueprint_variable::DecodedVariable> variable =
            blueprint_variable::decode_variable(package, remaining, format, consumed);
        if (!variable) {
            return std::unexpected(variable.error());
        }
        if (consumed == 0U || consumed > remaining.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Variable stream consumed an invalid extent",
                                              GSection));
        }
        const Status skipped = reader.skip(consumed);
        if (!skipped) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Variable stream exceeds its array value", GSection));
        }
        result.push_back(std::move(*variable));
    }
    if (!reader.at_end()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Variable array has trailing bytes", GSection));
    }
    return result;
}

/** Decodes an optional variable collection reflected tag. */
Status decode_collection(const Package& package, const BlueprintFormat& format,
                         blueprint_reflected::ReflectedObject& reflected,
                         std::uint32_t field_id, VariableCollection& out) {
    blueprint_reflected::ReflectedTag* record =
        blueprint_reflected::find_tag_mutable(reflected, field_id);
    if (record == nullptr) {
        return {};
    }
    out.present = true;
    const std::uint64_t end = record->tag.value_offset + record->tag.value_size;
    if (end > reflected.stream_bytes.size() ||
        record->tag.value_offset > reflected.stream_bytes.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                          "Variable array tag exceeds the reflected stream", GSection));
    }
    const std::span<const std::uint8_t> value_bytes(
        reflected.stream_bytes.data() + static_cast<std::size_t>(record->tag.value_offset),
        static_cast<std::size_t>(record->tag.value_size));
    ValueResult<std::vector<blueprint_variable::DecodedVariable>> decoded =
        decode_variable_array(package, value_bytes, format);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    out.entries = std::move(*decoded);
    record->decode_state = LU_BLUEPRINT_TAG_CUSTOM;
    record->document = DecodedPropertyValue{};
    return {};
}

/** Reads a numeric node as a float. */
bool numeric_float(const DecodedPropertyValue& document, std::uint32_t node_index, float& out) {
    using namespace blueprint_value;
    const DecodedValueNode* node = node_at(document, node_index);
    if (node == nullptr) {
        return false;
    }
    switch (node->numeric.kind) {
    case LU_NUMERIC_FLOAT:
        out = node->numeric.value.f32;
        return true;
    case LU_NUMERIC_DOUBLE:
        out = static_cast<float>(node->numeric.value.f64);
        return true;
    default:
        return false;
    }
}

/** Decodes UAnimBlueprint Groups array entries from a decoded document. */
void extract_anim_groups(const DecodedPropertyValue& document,
                         std::vector<AnimGroupEntry>& out_groups) {
    using namespace blueprint_value;
    const DecodedValueNode* root = node_at(document, 0U);
    if (root == nullptr || root->kind != LU_VALUE_ARRAY) {
        return;
    }
    for (const std::uint32_t element_index : child_nodes(document, 0U)) {
        const DecodedValueNode* element = node_at(document, element_index);
        if (element == nullptr || element->kind != LU_VALUE_STRUCT) {
            continue;
        }
        AnimGroupEntry entry;
        for (const std::uint32_t field_index : child_nodes(document, element_index)) {
            const DecodedValueNode* field = node_at(document, field_index);
            if (field == nullptr) {
                continue;
            }
            const std::string field_name = text_from_span(document, field->property_name_text);
            if (field_name == "Name" && field->kind == LU_VALUE_NAME) {
                const ValueResult<NameRef> name = node_to_name(document, field_index);
                const ValueResult<std::string> text = node_to_string(document, field_index);
                if (name && text) {
                    entry.name = *name;
                    entry.name_text = *text;
                    entry.has_name = true;
                }
            } else if (field_name == "Color" && field->kind == LU_VALUE_STRUCT) {
                float components[4] = {0.0F, 0.0F, 0.0F, 0.0F};
                bool complete = true;
                for (const std::uint32_t component_index : child_nodes(document, field_index)) {
                    const DecodedValueNode* component = node_at(document, component_index);
                    if (component == nullptr) {
                        complete = false;
                        continue;
                    }
                    const std::string component_name =
                        text_from_span(document, component->property_name_text);
                    std::size_t slot = 4U;
                    if (component_name == "R") {
                        slot = 0U;
                    } else if (component_name == "G") {
                        slot = 1U;
                    } else if (component_name == "B") {
                        slot = 2U;
                    } else if (component_name == "A") {
                        slot = 3U;
                    }
                    if (slot < 4U && !numeric_float(document, component_index, components[slot])) {
                        complete = false;
                    }
                }
                if (complete) {
                    for (std::size_t slot = 0; slot < 4U; ++slot) {
                        entry.rgba[slot] = components[slot];
                    }
                    entry.has_color = true;
                }
            }
        }
        if (entry.has_name || entry.has_color) {
            out_groups.push_back(entry);
        }
    }
}

/** Decodes UUserDefinedEnum DisplayNameMap text entries. */
void extract_display_names(const DecodedPropertyValue& document,
                           std::vector<DisplayNameEntry>& out_entries) {
    using namespace blueprint_value;
    const DecodedValueNode* root = node_at(document, 0U);
    if (root == nullptr || root->kind != LU_VALUE_MAP) {
        return;
    }
    for (const std::uint32_t pair_index : child_nodes(document, 0U)) {
        const DecodedValueNode* pair = node_at(document, pair_index);
        if (pair == nullptr || pair->kind != LU_VALUE_MAP_PAIR ||
            pair->role != LU_VALUE_ROLE_MAP_ENTRY) {
            continue;
        }
        const std::vector<std::uint32_t> parts = child_nodes(document, pair_index);
        if (parts.size() != 2U) {
            continue;
        }
        const ValueResult<NameRef> name = node_to_name(document, parts[0]);
        const ValueResult<std::string> name_text = node_to_string(document, parts[0]);
        if (!name || !name_text) {
            continue;
        }
        DisplayNameEntry entry;
        entry.name = *name;
        entry.name_text = *name_text;
        entry.has_value = true;
        const ValueResult<std::string> display = materialize_text_node(document, parts[1]);
        if (display) {
            entry.display_text = *display;
            entry.has_text = true;
        }
        out_entries.push_back(std::move(entry));
    }
}

/** Reads a GUID struct field from a nested element byte slice. */
ValueResult<Guid> parse_struct_guid_field(const Package& package,
                                          const BlueprintFormat& format,
                                          const TaggedPropertyTag& tag,
                                          std::span<const std::uint8_t> value) {
    const ValueResult<PropertyTypeSpec> type = value_detail::build_property_type_spec(package, tag);
    if (!type || type->name != "StructProperty" || type->children.empty()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "PropertyIDs GUID field is not a StructProperty", GSection));
    }
    const std::string& struct_name = type->children[0].name;
    if (struct_name != "Guid" && struct_name != "FGuid") {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "PropertyIDs GUID field has unexpected struct type",
                                          GSection));
    }
    if (value.size() != 16U) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "PropertyIDs GUID field is not sixteen bytes", GSection));
    }
    BinaryReader reader(value, format.swapped);
    Guid guid;
    const Status read = reader.read_guid(guid);
    if (!read || !reader.at_end()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "PropertyIDs GUID field is truncated", GSection));
    }
    return guid;
}

/** Decodes UUserDefinedStruct PropertyIDs array elements. */
Status decode_property_ids(const Package& package, const BlueprintFormat& format,
                           std::span<const std::uint8_t> bytes,
                           std::vector<PropertyIdEntry>& out_entries) {
    BinaryReader reader(bytes, format.swapped);
    std::int32_t count = 0;
    const Status count_status = reader.read_i32(count);
    if (!count_status) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "PropertyIDs count is truncated", GSection));
    }
    if (count < 0 || count > 65536) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "PropertyIDs count is invalid", GSection));
    }
    out_entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        const std::span<const std::uint8_t> remaining =
            bytes.subspan(static_cast<std::size_t>(reader.position()));
        const VersionView versions(package.summary.versions, package.summary.custom_versions);
        Diagnostics diagnostics;
        ValueResult<TaggedPropertyStream> element = parse_tagged_property_stream(
            remaining, false, versions, package.names, ParseLimits{}, diagnostics, format.swapped,
            true);
        if (!element) {
            return std::unexpected(element.error());
        }
        const std::span<const std::uint8_t> element_bytes =
            remaining.subspan(0U, static_cast<std::size_t>(element->consumed_size));
        PropertyIdEntry entry;
        for (const TaggedPropertyTag& tag : element->properties) {
            if (tag.terminator) {
                continue;
            }
            const std::uint64_t end = tag.value_offset + tag.value_size;
            if (end > element_bytes.size() || tag.value_offset > element_bytes.size()) {
                return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                  "PropertyIDs field exceeds element stream",
                                                  GSection));
            }
            const std::span<const std::uint8_t> value = element_bytes.subspan(
                static_cast<std::size_t>(tag.value_offset),
                static_cast<std::size_t>(tag.value_size));
            if (tag.root_type_name == "StructProperty" && !entry.has_guid) {
                ValueResult<Guid> guid = parse_struct_guid_field(package, format, tag, value);
                if (!guid) {
                    return std::unexpected(guid.error());
                }
                entry.guid = *guid;
                entry.has_guid = true;
            } else if (tag.root_type_name == "NameProperty" && !entry.has_name) {
                if (value.size() != 8U) {
                    return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                      "PropertyIDs name field is not 8 bytes",
                                                      GSection));
                }
                BinaryReader name_reader(value, format.swapped);
                NameRef name{};
                const Status name_status = name_reader.read_name_ref(name);
                if (!name_status) {
                    return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                      "PropertyIDs name field is malformed",
                                                      GSection));
                }
                const Status valid = package.names.validate_reference(name, ParseLimits{});
                if (!valid) {
                    return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                      "PropertyIDs name reference is out of range",
                                                      GSection));
                }
                const ValueResult<std::string> text = package.names.resolve_utf8(name);
                if (!text) {
                    return std::unexpected(make_error(ErrorCategory::malformed_property,
                                                      "PropertyIDs name text is unavailable",
                                                      GSection));
                }
                entry.name = name;
                entry.name_text = *text;
                entry.has_name = true;
            }
        }
        const Status skipped = reader.skip(element->consumed_size);
        if (!skipped) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "PropertyIDs element exceeds array bytes", GSection));
        }
        out_entries.push_back(std::move(entry));
    }
    if (!reader.at_end()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "PropertyIDs array has trailing bytes", GSection));
    }
    return {};
}

/** Infers interface/function-library Blueprint kind from ParentClass path. */
std::uint32_t infer_blueprint_variant(const Package& package,
                                      const blueprint_reflected::ReflectedObject& reflected,
                                      std::uint32_t base_kind) {
    if (base_kind != LU_BLUEPRINT_OBJECT_BLUEPRINT &&
        base_kind != LU_BLUEPRINT_OBJECT_BLUEPRINT_CORE) {
        return base_kind;
    }
    const blueprint_reflected::ReflectedTag* parent =
        blueprint_reflected::find_tag(reflected, LU_BLUEPRINT_FIELD_PARENT_CLASS);
    if (parent == nullptr || parent->decode_state != LU_BLUEPRINT_TAG_DECODED ||
        parent->document.nodes.empty()) {
        return base_kind;
    }
    const ValueResult<std::int32_t> reference =
        blueprint_value::node_to_package_index(parent->document, 0U);
    if (!reference) {
        return base_kind;
    }
    const ValueResult<std::string> path = resolve_object_path(package, *reference, {});
    if (!path) {
        return base_kind;
    }
    if (package_ascii_name_equal(*path, GInterfacePath)) {
        return LU_BLUEPRINT_OBJECT_INTERFACE_BLUEPRINT;
    }
    if (package_ascii_name_equal(*path, GFunctionLibraryPath)) {
        return LU_BLUEPRINT_OBJECT_FUNCTION_LIBRARY;
    }
    return base_kind;
}

} // namespace

ValueResult<DecodedObject> decode_blueprint_object(const Package& package,
                                                   std::uint32_t export_index,
                                                   const lu_object_property_frame& frame,
                                                   const BlueprintFormat& format) {
    if (export_index >= package.exports.entries().size()) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Export index is out of range", GSection));
    }
    const ExportEntry& entry = package.exports.entries()[export_index];
    const std::uint32_t base_kind = blueprint_reflected::classify_object_path(package,
                                                                               entry.class_index);
    if (base_kind == LU_BLUEPRINT_OBJECT_UNKNOWN) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Export class path is not a supported Blueprint-family object", GSection));
    }
    const ValueResult<std::string> class_path = resolve_object_path(package, entry.class_index, {});
    if (!class_path) {
        return std::unexpected(class_path.error());
    }
    ValueResult<blueprint_reflected::ReflectedObject> reflected =
        blueprint_reflected::parse_reflected_object(package, export_index, frame, base_kind,
                                                    *class_path);
    if (!reflected) {
        return std::unexpected(reflected.error());
    }
    DecodedObject decoded;
    decoded.reflected = std::move(*reflected);

    Status status = decode_collection(package, format, decoded.reflected,
                                      LU_BLUEPRINT_FIELD_NEW_VARIABLES,
                                      decoded.new_variables);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = decode_collection(package, format, decoded.reflected,
                               LU_BLUEPRINT_FIELD_GENERATED_VARIABLES,
                               decoded.generated_variables);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (blueprint_reflected::ReflectedTag* widget_map =
            blueprint_reflected::find_tag_mutable(
                decoded.reflected, LU_BLUEPRINT_FIELD_WIDGET_VARIABLE_NAME_TO_GUID_MAP);
        widget_map != nullptr &&
        widget_map->decode_state == LU_BLUEPRINT_TAG_DECODED) {
        const Status extracted = blueprint_reflected::extract_guid_map(
            widget_map->document, decoded.widget_variable_guids);
        if (!extracted) {
            return std::unexpected(extracted.error());
        }
    }
    if (const blueprint_reflected::ReflectedTag* groups =
            blueprint_reflected::find_tag(decoded.reflected, LU_BLUEPRINT_FIELD_GROUPS);
        groups != nullptr && groups->decode_state == LU_BLUEPRINT_TAG_DECODED) {
        extract_anim_groups(groups->document, decoded.anim_groups);
    }
    if (const blueprint_reflected::ReflectedTag* names =
            blueprint_reflected::find_tag(decoded.reflected,
                                          LU_BLUEPRINT_FIELD_DISPLAY_NAME_MAP);
        names != nullptr && names->decode_state == LU_BLUEPRINT_TAG_DECODED) {
        extract_display_names(names->document, decoded.display_names);
    }
    if (blueprint_reflected::ReflectedTag* ids =
            blueprint_reflected::find_tag_mutable(decoded.reflected,
                                                  LU_BLUEPRINT_FIELD_PROPERTY_IDS);
        ids != nullptr) {
        const std::uint64_t end = ids->tag.value_offset + ids->tag.value_size;
        if (end > decoded.reflected.stream_bytes.size() ||
            ids->tag.value_offset > decoded.reflected.stream_bytes.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "PropertyIDs tag exceeds the reflected stream",
                                              GSection));
        }
        const std::span<const std::uint8_t> value_bytes(
            decoded.reflected.stream_bytes.data() +
                static_cast<std::size_t>(ids->tag.value_offset),
            static_cast<std::size_t>(ids->tag.value_size));
        const Status decoded_ids =
            decode_property_ids(package, format, value_bytes, decoded.property_ids);
        if (!decoded_ids) {
            return std::unexpected(decoded_ids.error());
        }
        ids->decode_state = LU_BLUEPRINT_TAG_CUSTOM;
        ids->document = DecodedPropertyValue{};
    }
    decoded.reflected.kind =
        infer_blueprint_variant(package, decoded.reflected, decoded.reflected.kind);
    return decoded;
}

} // namespace libuasset::blueprint_objects
