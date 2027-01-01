// SPDX-License-Identifier: MPL-2.0

#include "blueprint/blueprint_objects_decode.h"

#include <string>
#include <string_view>
#include <utility>

#include "blueprint/blueprint_value_node.h"
#include "blueprint/blueprint_wire.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "package/package_lookup.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "property/properties.h"
#include "property/property_values.h"
#include "property/property_values_detail.h"

namespace libuasset::blueprint_objects {
namespace {

constexpr const char* GSection = "blueprint";
constexpr std::int32_t GMaxVariableEntries = 65536;
constexpr std::size_t GMinVariableStreamBytes = 8U;
constexpr std::size_t GMinPropertyIdStreamBytes = 8U;
constexpr std::string_view GInterfacePath = "/Script/CoreUObject.Interface";
constexpr std::string_view GFunctionLibraryPath = "/Script/Engine.BlueprintFunctionLibrary";

/** Parses an ArrayProperty of nested tagged FBPVariableDescription streams. */
ValueResult<std::vector<blueprint_variable::DecodedVariable>>
decode_variable_array(const Package& package, std::span<const std::uint8_t> bytes,
                      const BlueprintFormat& format) {
    BinaryReader reader(bytes, format.swapped);
    std::int32_t count = 0;
    const Status count_status = reader.read_i32(count);
    if (!count_status) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Variable array count is truncated", GSection));
    }
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Variable array count is invalid", GSection));
    }
    const std::size_t max_entries =
        libuasset::bounded_limit(libuasset::effective_max_entries(package.limits),
                                 static_cast<std::size_t>(GMaxVariableEntries));
    if (static_cast<std::uint32_t>(count) > max_entries) {
        return std::unexpected(libuasset::bounded_limit_error(
            ErrorCategory::malformed_property,
            "Variable array count exceeds the configured entry limit", GSection, 0U, "variables",
            max_entries));
    }
    const std::uint64_t unsigned_count = static_cast<std::uint64_t>(count);
    if (unsigned_count > reader.remaining() / GMinVariableStreamBytes) {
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
                         blueprint_reflected::ReflectedField field, VariableCollection& out) {
    blueprint_reflected::ReflectedTag* record =
        blueprint_reflected::find_tag_mutable(reflected, field);
    if (record == nullptr) {
        return {};
    }
    out.present = true;
    const std::uint64_t end = record->tag.value_offset + record->tag.value_size;
    if (end > reflected.stream_bytes.size() ||
        record->tag.value_offset > reflected.stream_bytes.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Variable array tag exceeds the reflected stream",
                                          GSection));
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
    record->state = blueprint_reflected::ReflectedTagState::custom;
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
    case NumericKind::float32:
        out = node->numeric.value.f32;
        return true;
    case NumericKind::float64:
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
    if (root == nullptr || root->kind != GValueKindArray) {
        return;
    }
    for (const std::uint32_t element_index : child_nodes(document, 0U)) {
        const DecodedValueNode* element = node_at(document, element_index);
        if (element == nullptr || element->kind != GValueKindStruct) {
            continue;
        }
        AnimGroupEntry entry;
        for (const std::uint32_t field_index : child_nodes(document, element_index)) {
            const DecodedValueNode* field = node_at(document, field_index);
            if (field == nullptr) {
                continue;
            }
            const std::string field_name = text_from_span(document, field->property_name_text);
            if (field_name == "Name" && field->kind == GValueKindName) {
                const ValueResult<NameRef> name = node_to_name(document, field_index);
                const ValueResult<std::string> text = node_to_string(document, field_index);
                if (name && text) {
                    entry.name = *name;
                    entry.name_text = *text;
                    entry.has_name = true;
                }
            } else if (field_name == "Color" && field->kind == GValueKindStruct) {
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
    if (root == nullptr || root->kind != GValueKindMap) {
        return;
    }
    for (const std::uint32_t pair_index : child_nodes(document, 0U)) {
        const DecodedValueNode* pair = node_at(document, pair_index);
        if (pair == nullptr || pair->kind != GValueKindMapPair ||
            pair->role != GValueRoleMapEntry) {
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
ValueResult<Guid> parse_struct_guid_field(const Package& package, const BlueprintFormat& format,
                                          const TaggedPropertyTag& tag,
                                          std::span<const std::uint8_t> value) {
    const ValueResult<PropertyTypeSpec> type = value_detail::build_property_type_spec(package, tag);
    if (!type || type->name != "StructProperty" || type->children.empty()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "PropertyIDs GUID field is not a StructProperty",
                                          GSection));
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
    const std::optional<Guid> guid = blueprint_wire::decode_guid_bytes(value, format.swapped);
    if (!guid) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "PropertyIDs GUID field is truncated", GSection));
    }
    return *guid;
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
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "PropertyIDs count is invalid", GSection));
    }
    const std::size_t max_entries =
        libuasset::bounded_limit(libuasset::effective_max_entries(package.limits),
                                 static_cast<std::size_t>(GMaxVariableEntries));
    if (static_cast<std::uint32_t>(count) > max_entries) {
        return std::unexpected(
            libuasset::bounded_limit_error(ErrorCategory::malformed_property,
                                           "PropertyIDs count exceeds the configured entry limit",
                                           GSection, 0U, "property_ids", max_entries));
    }
    if (static_cast<std::uint64_t>(count) > reader.remaining() / GMinPropertyIdStreamBytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "PropertyIDs count exceeds remaining bytes", GSection));
    }
    out_entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        const std::span<const std::uint8_t> remaining =
            bytes.subspan(static_cast<std::size_t>(reader.position()));
        const VersionView versions(package.summary.versions, package.summary.custom_versions);
        Diagnostics diagnostics;
        ValueResult<TaggedPropertyStream> element =
            parse_tagged_property_stream(remaining, false, versions, package.names, package.limits,
                                         diagnostics, format.swapped, true);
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
            const std::span<const std::uint8_t> value =
                element_bytes.subspan(static_cast<std::size_t>(tag.value_offset),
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
                const Status valid = package.names.validate_reference(name, package.limits);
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

/** Reads a strict 32-bit generic bool from a native tail. */
Status read_tail_bool(BinaryReader& reader, std::uint64_t payload_offset, bool& out) {
    bool value = false;
    const Status status = reader.read_bool32(value);
    if (!status) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Legacy Blueprint native bool is truncated or invalid",
                                          GSection, payload_offset));
    }
    out = value;
    return {};
}

/** Reads one signed package reference from a native tail and validates it. */
Status read_tail_ref(const Package& package, BinaryReader& reader, std::uint64_t payload_offset,
                     const char* field, std::int32_t& out) {
    std::int32_t value = 0;
    const Status read = reader.read_i32(value);
    if (!read) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " is truncated", GSection,
                                          payload_offset));
    }
    const PackageIndexClassification classified = classify_package_index_for(package, value);
    if (!classified.valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          std::string(field) + " package index is out of range",
                                          GSection, payload_offset));
    }
    out = value;
    return {};
}

/** Returns true for UBlueprintGeneratedClass-derived object kinds. */
bool is_generated_class_kind(std::uint32_t kind) {
    return kind == blueprint_reflected::object_kind::blueprint_generated_class ||
           kind == blueprint_reflected::object_kind::anim_bp_generated_class ||
           kind == blueprint_reflected::object_kind::widget_bp_generated_class;
}

/** Returns true for UBlueprintCore-derived object kinds carrying legacy core fields. */
bool has_blueprint_core_native_tail(std::uint32_t kind) {
    return kind == blueprint_reflected::object_kind::blueprint ||
           kind == blueprint_reflected::object_kind::blueprint_core ||
           kind == blueprint_reflected::object_kind::anim_blueprint ||
           kind == blueprint_reflected::object_kind::widget_blueprint ||
           kind == blueprint_reflected::object_kind::interface_blueprint ||
           kind == blueprint_reflected::object_kind::function_library;
}

/** Parses documented legacy UBlueprintCore native fields from trailing bytes. */
Status parse_legacy_core_tail(const Package& package, const BlueprintFormat& format,
                              const ObjectGateContext& context, DecodedObject& decoded) {
    if (!has_blueprint_core_native_tail(decoded.reflected.kind) ||
        decoded.reflected.frame.is_class_default_object) {
        return {};
    }
    const std::span<const std::uint8_t> tail(decoded.reflected.trailing_bytes);
    BinaryReader reader(tail, package.byte_swapped);
    const std::uint64_t base = decoded.reflected.frame.native_tail_offset;
    constexpr std::int32_t kLegacyAuthoritativeGate = 35;
    constexpr std::int32_t kLegacySkeletonVersionLimit = 240;
    constexpr std::int32_t kLegacyTemporaryTransientVersion = 221;
    if (format.framework_object_version < kLegacyAuthoritativeGate) {
        bool discarded = false;
        const std::uint64_t offset = base + reader.position();
        const Status status = read_tail_bool(reader, offset, discarded);
        if (!status) {
            return status;
        }
        decoded.has_legacy_discarded_bool = true;
        decoded.legacy_discarded_bool = discarded;
    }
    if (format.file_version_ue4 < kLegacySkeletonVersionLimit &&
        format.file_version_ue4 != kLegacyTemporaryTransientVersion) {
        std::int32_t skeleton_ref = 0;
        const std::uint64_t skeleton_offset = base + reader.position();
        Status status = read_tail_ref(package, reader, skeleton_offset,
                                      "Legacy SkeletonGeneratedClass", skeleton_ref);
        if (!status) {
            return status;
        }
        decoded.has_legacy_skeleton = true;
        decoded.legacy_skeleton_ref = skeleton_ref;
        if (skeleton_ref != 0 && !context.legacy_regenerating_on_load) {
            std::int32_t generated_ref = 0;
            const std::uint64_t generated_offset = base + reader.position();
            status = read_tail_ref(package, reader, generated_offset, "Legacy GeneratedClass",
                                   generated_ref);
            if (!status) {
                return status;
            }
            decoded.has_legacy_generated = true;
            decoded.legacy_generated_ref = generated_ref;
        }
    }
    decoded.native_tail_consumed = static_cast<std::uint64_t>(reader.position());
    return {};
}

/** Parses BGC CDO SparseClassDataStruct/sparse-data boundaries. */
Status parse_bgc_sparse_tail(const Package& package, const BlueprintFormat& format,
                             const ObjectGateContext& context, DecodedObject& decoded) {
    if (!is_generated_class_kind(decoded.reflected.kind) ||
        !decoded.reflected.frame.is_class_default_object) {
        return {};
    }
    const std::span<const std::uint8_t> tail(decoded.reflected.trailing_bytes);
    const std::uint64_t base = decoded.reflected.frame.native_tail_offset;
    if (context.sparse_class_data_skipped) {
        decoded.sparse_class_data_skipped = true;
        return {};
    }
    constexpr std::int32_t kSparseStructSerializationVersion = 33;
    if (format.ue5_main_stream_version >= kSparseStructSerializationVersion) {
        if (tail.empty()) {
            if (context.sparse_class_data_struct_unavailable) {
                decoded.sparse_class_data_struct_unavailable = true;
                decoded.sparse_class_data_skipped = true;
            }
            return {};
        }
        BinaryReader reader(tail, package.byte_swapped);
        std::int32_t struct_ref = 0;
        const Status ref_status =
            read_tail_ref(package, reader, base, "SparseClassDataStruct", struct_ref);
        if (!ref_status) {
            return ref_status;
        }
        decoded.has_sparse_class_struct_ref = true;
        decoded.sparse_class_struct_ref = struct_ref;
        decoded.native_tail_consumed = static_cast<std::uint64_t>(reader.position());
        if (context.sparse_class_data_struct_unavailable) {
            decoded.sparse_class_data_struct_unavailable = true;
            decoded.sparse_class_data_skipped = true;
            return {};
        }
        if (struct_ref == 0) {
            /* Null SparseClassDataStruct reference: reader skips to export end. */
            decoded.sparse_class_data_skipped = true;
            return {};
        }
        const bool block_condition =
            context.sparse_class_data_serializable || context.sparse_class_data_cooked;
        if (block_condition && reader.remaining() != 0U) {
            decoded.has_sparse_class_data = true;
            decoded.sparse_class_data_offset = base + decoded.native_tail_consumed;
            decoded.sparse_class_data_size = reader.remaining();
            decoded.native_tail_consumed += reader.remaining();
        }
        return {};
    }
    if (context.sparse_class_data_struct_unavailable) {
        decoded.sparse_class_data_struct_unavailable = true;
        decoded.sparse_class_data_skipped = true;
        return {};
    }
    const bool pre_gate_block =
        context.sparse_class_data_serializable || context.sparse_class_data_cooked;
    if (pre_gate_block && !tail.empty()) {
        decoded.has_sparse_class_data = true;
        decoded.sparse_class_data_offset = base;
        decoded.sparse_class_data_size = tail.size();
        decoded.native_tail_consumed = tail.size();
    }
    return {};
}

/** Applies the UUserDefinedStruct default-instance Data gate/boundary. */
Status process_user_struct_data(const BlueprintFormat& format, const ObjectGateContext& context,
                                DecodedObject& decoded) {
    if (decoded.reflected.kind != blueprint_reflected::object_kind::user_defined_struct) {
        return {};
    }
    blueprint_reflected::ReflectedTag* data = blueprint_reflected::find_tag_mutable(
        decoded.reflected, blueprint_reflected::ReflectedField::user_struct_data);
    if (data == nullptr) {
        return {};
    }
    decoded.has_user_struct_data = true;
    decoded.user_struct_data_offset =
        decoded.reflected.frame.stream_offset + data->tag.value_offset;
    decoded.user_struct_data_size = data->tag.value_size;
    constexpr std::int32_t kUserStructDefaultInstanceFrameworkVersion = 32;
    const bool gate =
        format.framework_object_version >= kUserStructDefaultInstanceFrameworkVersion &&
        context.user_defined_struct_status_up_to_date &&
        !context.user_defined_struct_cdo_or_duplicate;
    decoded.user_struct_data_gate_satisfied = gate;
    decoded.user_struct_data_skipped = !gate;
    if (!gate) {
        data->state = blueprint_reflected::ReflectedTagState::skipped;
        data->document = DecodedPropertyValue{};
        return {};
    }
    if (data->tag.root_type_name != "StructProperty") {
        return std::unexpected(
            make_error(ErrorCategory::malformed_property,
                       "UUserDefinedStruct Data default-instance field is not StructProperty",
                       GSection, decoded.user_struct_data_offset));
    }
    decoded.user_struct_data_decoded =
        data->state == blueprint_reflected::ReflectedTagState::decoded &&
        !data->document.nodes.empty() && data->document.nodes[0].kind != GValueKindUnknown;
    return {};
}

/** Infers interface/function-library Blueprint kind from ParentClass path. */
std::uint32_t infer_blueprint_variant(const Package& package,
                                      const blueprint_reflected::ReflectedObject& reflected,
                                      std::uint32_t base_kind) {
    if (base_kind != blueprint_reflected::object_kind::blueprint &&
        base_kind != blueprint_reflected::object_kind::blueprint_core) {
        return base_kind;
    }
    const blueprint_reflected::ReflectedTag* parent =
        blueprint_reflected::find_tag(reflected, blueprint_reflected::ReflectedField::parent_class);
    if (parent == nullptr || parent->state != blueprint_reflected::ReflectedTagState::decoded ||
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
        return blueprint_reflected::object_kind::interface_blueprint;
    }
    if (package_ascii_name_equal(*path, GFunctionLibraryPath)) {
        return blueprint_reflected::object_kind::function_library;
    }
    return base_kind;
}

} // namespace

ValueResult<DecodedObject> decode_blueprint_object(const Package& package,
                                                   std::uint32_t export_index,
                                                   const blueprint_reflected::ReflectedFrame& frame,
                                                   const BlueprintFormat& format,
                                                   const ObjectGateContext& context) {
    if (export_index >= package.exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = package.exports[export_index];
    const std::uint32_t base_kind =
        blueprint_reflected::classify_object_path(package, entry.class_index);
    if (base_kind == blueprint_reflected::object_kind::unknown) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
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

    Status native_status = parse_legacy_core_tail(package, format, context, decoded);
    if (!native_status) {
        return std::unexpected(native_status.error());
    }
    native_status = parse_bgc_sparse_tail(package, format, context, decoded);
    if (!native_status) {
        return std::unexpected(native_status.error());
    }
    native_status = process_user_struct_data(format, context, decoded);
    if (!native_status) {
        return std::unexpected(native_status.error());
    }

    Status status = decode_collection(package, format, decoded.reflected,
                                      blueprint_reflected::ReflectedField::new_variables,
                                      decoded.new_variables);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = decode_collection(package, format, decoded.reflected,
                               blueprint_reflected::ReflectedField::generated_variables,
                               decoded.generated_variables);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (blueprint_reflected::ReflectedTag* widget_map = blueprint_reflected::find_tag_mutable(
            decoded.reflected,
            blueprint_reflected::ReflectedField::widget_variable_name_to_guid_map);
        widget_map != nullptr &&
        widget_map->state == blueprint_reflected::ReflectedTagState::decoded) {
        const Status extracted = blueprint_reflected::extract_guid_map(
            widget_map->document, decoded.widget_variable_guids);
        if (!extracted) {
            return std::unexpected(extracted.error());
        }
    }
    if (const blueprint_reflected::ReflectedTag* groups = blueprint_reflected::find_tag(
            decoded.reflected, blueprint_reflected::ReflectedField::groups);
        groups != nullptr && groups->state == blueprint_reflected::ReflectedTagState::decoded) {
        extract_anim_groups(groups->document, decoded.anim_groups);
    }
    if (const blueprint_reflected::ReflectedTag* names = blueprint_reflected::find_tag(
            decoded.reflected, blueprint_reflected::ReflectedField::display_name_map);
        names != nullptr && names->state == blueprint_reflected::ReflectedTagState::decoded) {
        extract_display_names(names->document, decoded.display_names);
    }
    if (blueprint_reflected::ReflectedTag* ids = blueprint_reflected::find_tag_mutable(
            decoded.reflected, blueprint_reflected::ReflectedField::property_ids);
        ids != nullptr) {
        const std::uint64_t end = ids->tag.value_offset + ids->tag.value_size;
        if (end > decoded.reflected.stream_bytes.size() ||
            ids->tag.value_offset > decoded.reflected.stream_bytes.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "PropertyIDs tag exceeds the reflected stream",
                                              GSection));
        }
        const std::span<const std::uint8_t> value_bytes(
            decoded.reflected.stream_bytes.data() + static_cast<std::size_t>(ids->tag.value_offset),
            static_cast<std::size_t>(ids->tag.value_size));
        const Status decoded_ids =
            decode_property_ids(package, format, value_bytes, decoded.property_ids);
        if (!decoded_ids) {
            return std::unexpected(decoded_ids.error());
        }
        ids->state = blueprint_reflected::ReflectedTagState::custom;
        ids->document = DecodedPropertyValue{};
    }
    decoded.reflected.kind =
        infer_blueprint_variant(package, decoded.reflected, decoded.reflected.kind);
    return decoded;
}

} // namespace libuasset::blueprint_objects
