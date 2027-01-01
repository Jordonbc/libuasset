// SPDX-License-Identifier: MPL-2.0

#include "blueprint/blueprint_node_native.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "blueprint/blueprint_pin_layout.h"
#include "blueprint/blueprint_wire.h"
#include "format/binary_io.h"
#include "package/package_lookup.h"
#include "package/package_object_class.h"
#include "property/object_property_frame.h"
#include "world/class_ancestry.h"

namespace libuasset::blueprint_native {
namespace {

constexpr const char* GSection = blueprint_wire::GBlueprintSection;
constexpr std::int32_t GEdGraphPinOptimized = 4;
constexpr std::int32_t GUserPinsModernUe4 = 456;
constexpr std::int32_t GPinsStoreFName = 31;
constexpr std::uint64_t GMaxUserPinCount = 65536U;
constexpr std::string_view GEdGraphEnginePath = "/Script/Engine.EdGraph";
constexpr std::string_view GEdGraphNodeEnginePath = "/Script/Engine.EdGraphNode";
constexpr std::string_view GBlueprintGraphModule = "/Script/BlueprintGraph";
constexpr std::string_view GBlueprintGraphPrefix = "/Script/BlueprintGraph.";
constexpr std::string_view GEngineModule = "/Script/Engine";
constexpr std::string_view GK2NodePrefix = "K2Node_";
constexpr std::string_view GEdGraphNodePrefix = "EdGraphNode_";

/** Returns true when text starts with the supplied ASCII prefix. */
bool has_prefix(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.compare(0U, prefix.size(), prefix) == 0U;
}

/** Documented native K2Node_/EdGraphNode_ subclass name predicate (superclass external). */
bool is_documented_node_native_name(std::string_view class_name) {
    if (has_prefix(class_name, GK2NodePrefix)) {
        return class_name.size() > GK2NodePrefix.size();
    }
    if (has_prefix(class_name, GEdGraphNodePrefix)) {
        return class_name.size() > GEdGraphNodePrefix.size();
    }
    return false;
}

/** Documented native class payload kind for one canonical class path. */
PayloadKind payload_kind_from_path(std::string_view path) {
    if (package_ascii_name_equal(path, "/Script/BlueprintGraph.K2Node_EditablePinBase")) {
        return PayloadKind::editable_pin_base;
    }
    if (package_ascii_name_equal(path,
                                 "/Script/BlueprintGraph.DEPRECATED_K2Node_CastPatchToType")) {
        return PayloadKind::cast_patch_to_type;
    }
    if (package_ascii_name_equal(path, "/Script/BlueprintGraph.K2Node_DynamicCast")) {
        return PayloadKind::dynamic_cast_node;
    }
    if (package_ascii_name_equal(path, "/Script/BlueprintGraph.K2Node_BitmaskLiteral")) {
        return PayloadKind::bitmask_literal;
    }
    if (package_ascii_name_equal(path, "/Script/BlueprintGraph.K2Node_GameplayCueEvent")) {
        return PayloadKind::gameplay_cue_event;
    }
    return PayloadKind::none;
}

/** Splits a canonical path into module and object name. */
bool split_module_class(std::string_view path, std::string_view& module, std::string_view& name) {
    const std::size_t dot = path.find_last_of('.');
    if (dot == std::string_view::npos || dot == 0U || dot + 1U >= path.size()) {
        return false;
    }
    module = path.substr(0U, dot);
    name = path.substr(dot + 1U);
    return true;
}

/** True when class_index is a verified native BlueprintGraph K2Node_* class. */
bool is_verified_blueprint_graph_k2node(const Package& package, std::int32_t class_index,
                                        std::string_view path) {
    if (!has_prefix(path, GBlueprintGraphPrefix)) {
        return false;
    }
    const std::string_view class_name = path.substr(GBlueprintGraphPrefix.size());
    if (is_documented_node_native_name(class_name) ||
        class_name.find("K2Node_") != std::string_view::npos) {
        return is_exact_native_class(package, class_index, GBlueprintGraphModule, class_name);
    }
    return false;
}

/** Error propagating malformed references only; semantic outcomes stay non-errors. */
bool is_reference_error(const Error& error) {
    return error.category == ErrorCategory::malformed_structure ||
           error.category == ErrorCategory::invalid_argument;
}

/** Builds a malformed_property error in the Blueprint section. */
Error malformed(std::string message, std::uint64_t offset = 0U) {
    return make_error(ErrorCategory::malformed_property, std::move(message), GSection, offset);
}

/** Decodes the EditablePinBase FUserPinInfo array at the supplied native span. */
Status decode_editable_pin_payload(const Package& package, std::span<const std::uint8_t> tail,
                                   const BlueprintFormat& format, DecodedClassPayload& out,
                                   std::uint64_t& out_consumed) {
    const bool use_fname = format.framework_object_version >= GPinsStoreFName;
    BinaryReader reader(tail, format.swapped);
    std::int32_t count = 0;
    if (!blueprint_wire::read_i32_field(reader, "UserPinCount", count)) {
        return std::unexpected(malformed("FUserPinInfo count is truncated"));
    }
    if (count < 0 || static_cast<std::uint64_t>(count) > GMaxUserPinCount) {
        return std::unexpected(malformed("FUserPinInfo count is out of range"));
    }
    out.user_pins.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        DecodedUserPinInfo info;
        if (use_fname) {
            const ValueResult<NameRef> reference =
                blueprint_wire::decode_validated_name_ref(reader, package, "PinName");
            if (!reference) {
                return std::unexpected(reference.error());
            }
            info.pin_name_is_fname = true;
            info.pin_name_ref = *reference;
            const ValueResult<std::string> text = package.names.resolve_utf8(*reference);
            if (!text) {
                return std::unexpected(malformed("PinName: unresolved name reference"));
            }
            info.pin_name = *text;
        } else {
            const ValueResult<FString> raw = reader.read_fstring(package.limits);
            if (!raw) {
                return std::unexpected(blueprint_wire::reader_error(raw.error(), "PinName"));
            }
            const ValueResult<std::string> text = raw->to_utf8();
            if (!text) {
                return std::unexpected(blueprint_wire::reader_error(text.error(), "PinName"));
            }
            info.pin_name = *text;
        }
        const std::span<const std::uint8_t> remaining =
            tail.subspan(static_cast<std::size_t>(reader.position()),
                         static_cast<std::size_t>(reader.remaining()));
        std::size_t type_consumed = 0U;
        ValueResult<DecodedBlueprintPinType> pin_type =
            decode_blueprint_pin_type(package, remaining, format, type_consumed);
        if (!pin_type) {
            return std::unexpected(pin_type.error());
        }
        if (!reader.skip(type_consumed)) {
            return std::unexpected(malformed("PinType: truncated FEdGraphPinType"));
        }
        info.pin_type = std::move(*pin_type);
        if (!blueprint_wire::read_u8_field(reader, "Direction", info.direction)) {
            return std::unexpected(malformed("FUserPinInfo direction is truncated"));
        }
        const ValueResult<FString> default_raw = reader.read_fstring(package.limits);
        if (!default_raw) {
            return std::unexpected(
                blueprint_wire::reader_error(default_raw.error(), "PinDefaultValue"));
        }
        const ValueResult<std::string> default_text = default_raw->to_utf8();
        if (!default_text) {
            return std::unexpected(
                blueprint_wire::reader_error(default_text.error(), "PinDefaultValue"));
        }
        info.pin_default_value = *default_text;
        out.user_pins.push_back(std::move(info));
    }
    out_consumed = static_cast<std::uint64_t>(reader.position());
    return {};
}

/** Rejects pre-456 FUserPinInfo layouts whose old form is unspecified. */
Status require_modern_user_pins(const BlueprintFormat& format) {
    if (format.file_version_ue4 < GUserPinsModernUe4) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "FUserPinInfo layout before VER_UE4_SERIALIZE_PINTYPE_CONST is not specified",
            GSection));
    }
    return {};
}

/** Decodes documented class payload after the Pins array. */
Status decode_class_payload(const Package& package, PayloadKind kind,
                            std::span<const std::uint8_t> tail, const BlueprintFormat& format,
                            DecodedClassPayload& out, std::uint64_t& out_consumed) {
    out.kind = kind;
    out_consumed = 0U;
    switch (kind) {
    case PayloadKind::none:
    case PayloadKind::bitmask_literal:
    case PayloadKind::gameplay_cue_event:
        return {};
    case PayloadKind::editable_pin_base:
    case PayloadKind::cast_patch_to_type: {
        const Status modern = require_modern_user_pins(format);
        if (!modern) {
            return std::unexpected(modern.error());
        }
        return decode_editable_pin_payload(package, tail, format, out, out_consumed);
    }
    case PayloadKind::dynamic_cast_node: {
        // shortcut: current enum-byte form only; legacy gate ordinal is unspecified,
        // use the explicit form API when the gate is caller-verified
        if (tail.empty()) {
            return std::unexpected(malformed("UK2Node_DynamicCast PureState byte is missing"));
        }
        out.pure_state = tail[0];
        out.has_pure_state = true;
        out_consumed = 1U;
        return {};
    }
    }
    return {};
}

} // namespace

PayloadKind payload_kind_for_class(std::string_view class_path) {
    return payload_kind_from_path(class_path);
}

ValueResult<std::vector<DecodedUserPinInfo>>
decode_user_pin_infos(const Package& package, std::span<const std::uint8_t> data,
                      const BlueprintFormat& format, std::size_t& out_consumed) {
    const Status modern = require_modern_user_pins(format);
    if (!modern) {
        return std::unexpected(modern.error());
    }
    DecodedClassPayload payload;
    std::uint64_t consumed = 0U;
    const Status status = decode_editable_pin_payload(package, data, format, payload, consumed);
    if (!status) {
        return std::unexpected(status.error());
    }
    out_consumed = static_cast<std::size_t>(consumed);
    return std::move(payload.user_pins);
}

ClassResolution classify_class(const Package& package, std::int32_t class_index,
                               const uasset_external_schema_context* context) {
    ClassResolution result;
    result.error.category = ErrorCategory::none;
    if (class_index == 0) {
        return result;
    }
    const ValueResult<std::string> path = resolve_object_path(package, class_index, {});
    if (!path) {
        // Unprovable local object paths are a semantic unknown, not malformed data.
        if (path.error().category != ErrorCategory::malformed_structure &&
            path.error().category != ErrorCategory::invalid_argument) {
            return result;
        }
        result.error = path.error();
        return result;
    }
    result.class_path = *path;
    if (package_ascii_name_equal(*path, GEdGraphEnginePath)) {
        if (is_exact_native_class(package, class_index, GEngineModule, "EdGraph")) {
            result.family = ClassFamily::graph;
            result.exact = true;
        }
        return result;
    }
    if (package_ascii_name_equal(*path, GEdGraphNodeEnginePath)) {
        if (is_exact_native_class(package, class_index, GEngineModule, "EdGraphNode")) {
            result.family = ClassFamily::node;
            result.exact = true;
        }
        return result;
    }
    const ClassAncestryResult graph =
        resolve_class_ancestry(package, nullptr, class_index, GEdGraphEnginePath, context);
    if (is_reference_error(graph.error)) {
        result.error = graph.error;
        return result;
    }
    if (graph.state == ClassAncestryState::confirmed_compatible) {
        result.family = ClassFamily::graph;
        result.exact = false;
        result.payload = payload_kind_from_path(*path);
        return result;
    }
    const ClassAncestryResult node =
        resolve_class_ancestry(package, nullptr, class_index, GEdGraphNodeEnginePath, context);
    if (is_reference_error(node.error)) {
        result.error = node.error;
        return result;
    }
    if (node.state == ClassAncestryState::confirmed_compatible) {
        result.family = ClassFamily::node;
        result.exact = false;
        result.payload = payload_kind_from_path(*path);
        return result;
    }
    // Documented native K2Node_*/EdGraphNode_* subclasses whose superclass chain
    // lives in an external engine module. A class proven to descend from another
    // root (for example Actor) is rejected instead of admitted by name.
    std::string_view module;
    std::string_view class_name;
    if (split_module_class(*path, module, class_name) &&
        is_verified_blueprint_graph_k2node(package, class_index, *path) &&
        node.state != ClassAncestryState::confirmed_incompatible) {
        result.family = ClassFamily::node;
        result.exact = false;
        result.documented_native = true;
        result.payload = payload_kind_from_path(*path);
    }
    return result;
}

ValueResult<DecodedNodeNative> decode_node_native(const Package& package,
                                                  std::uint32_t export_index,
                                                  const BlueprintFormat& format,
                                                  const uasset_external_schema_context* context) {
    if (export_index >= package.exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = package.exports[export_index];
    ClassResolution classification = classify_class(package, entry.class_index, context);
    if (classification.error.category != ErrorCategory::none) {
        return std::unexpected(classification.error);
    }
    if (classification.family == ClassFamily::unknown) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Export class is not a proven UEdGraphNode family class",
                                          GSection));
    }
    if (classification.family != ClassFamily::node) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Export class is not a UEdGraphNode", GSection));
    }
    ValueResult<ObjectPropertyFrameRead> frame = read_export_property_frame(package, export_index);
    if (!frame) {
        return std::unexpected(frame.error());
    }
    if (frame->is_class_default_object) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "CDO bodies do not carry the UEdGraphNode native Pins array", GSection));
    }
    if (format.blueprints_object_version < GEdGraphPinOptimized) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Pins array before EdGraphPinOptimized is unsupported",
                                          GSection));
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(malformed("Export payload is unavailable"));
    }
    if (frame->native_tail_offset > payload.size()) {
        return std::unexpected(malformed("Node native tail offset exceeds payload"));
    }
    const std::uint64_t pins_offset = frame->native_tail_offset;
    if (pins_offset == payload.size()) {
        return std::unexpected(malformed("Node payload lacks the required native Pins array"));
    }
    DecodedNodeNative out;
    out.classification = classification;
    out.pins_offset = pins_offset;
    std::size_t consumed = 0U;
    const std::span<const std::uint8_t> tail =
        payload.subspan(static_cast<std::size_t>(pins_offset));
    ValueResult<DecodedBlueprintPinList> pins =
        decode_blueprint_pin_array(package, tail, format, consumed);
    if (!pins) {
        return std::unexpected(pins.error());
    }
    out.pins = std::move(*pins);
    out.pins_size = consumed;
    const std::uint64_t class_offset = pins_offset + out.pins_size;
    out.class_payload_offset = class_offset;
    const std::span<const std::uint8_t> class_tail =
        payload.subspan(static_cast<std::size_t>(class_offset));
    std::uint64_t class_consumed = 0U;
    Status class_status = decode_class_payload(package, classification.payload, class_tail, format,
                                               out.class_payload, class_consumed);
    if (!class_status) {
        return std::unexpected(class_status.error());
    }
    out.class_payload_size = class_consumed;
    const std::uint64_t tail_start = class_offset + class_consumed;
    out.opaque_tail.assign(payload.begin() + static_cast<std::ptrdiff_t>(tail_start),
                           payload.end());
    // Exact UEdGraphNode and documented native payloads have no specified
    // trailing fields; undocumented derived nodes preserve unknown tails above.
    const bool documented_fixed =
        classification.exact || classification.payload != PayloadKind::none;
    if (documented_fixed && !out.opaque_tail.empty()) {
        return std::unexpected(malformed("Native Pins array does not consume the native tail"));
    }
    return out;
}

ValueResult<std::vector<std::uint8_t>>
encode_user_pin_infos(const Package& package, std::span<const EncUserPinInfo> entries,
                      const BlueprintFormat& format) {
    const Status modern = require_modern_user_pins(format);
    if (!modern) {
        return std::unexpected(modern.error());
    }
    if (entries.size() > GMaxUserPinCount) {
        return std::unexpected(malformed("FUserPinInfo count is out of range"));
    }
    const bool use_fname = format.framework_object_version >= GPinsStoreFName;
    BinaryWriter writer(format.swapped);
    writer.write_i32(static_cast<std::int32_t>(entries.size()));
    for (const EncUserPinInfo& entry : entries) {
        if (use_fname) {
            const Status validation =
                package.names.validate_reference(entry.pin_name, package.limits);
            if (!validation) {
                return std::unexpected(malformed("PinName: invalid FName reference"));
            }
            writer.write_name_ref(entry.pin_name);
        } else {
            std::string_view text =
                entry.pin_name_text.data == nullptr
                    ? std::string_view()
                    : std::string_view(entry.pin_name_text.data, entry.pin_name_text.size);
            if (text.empty() && entry.pin_name.index == 0U && entry.pin_name.number == 0U) {
                text = std::string_view();
            } else if (entry.pin_name_text.data == nullptr && entry.pin_name_text.size == 0U) {
                const Status validation =
                    package.names.validate_reference(entry.pin_name, package.limits);
                if (!validation) {
                    return std::unexpected(malformed("PinName: invalid FName reference"));
                }
                const ValueResult<std::string> resolved =
                    package.names.resolve_utf8(entry.pin_name);
                if (!resolved) {
                    return std::unexpected(malformed("PinName: unresolved FName"));
                }
                text = *resolved;
            }
            const ValueResult<FString> parsed = FString::from_utf8(text);
            if (!parsed || !writer.write_fstring(*parsed)) {
                return std::unexpected(malformed("PinName: FString encode failed"));
            }
        }
        ValueResult<std::vector<std::uint8_t>> type_bytes =
            blueprint_encode::encode_pin_type(package, entry.pin_type, format);
        if (!type_bytes) {
            return std::unexpected(type_bytes.error());
        }
        writer.write_bytes(std::span<const std::uint8_t>(*type_bytes));
        writer.write_u8(entry.direction);
        const std::string_view default_text =
            entry.pin_default_value.data == nullptr
                ? std::string_view()
                : std::string_view(entry.pin_default_value.data, entry.pin_default_value.size);
        const ValueResult<FString> default_encoded = FString::from_utf8(default_text);
        if (!default_encoded || !writer.write_fstring(*default_encoded)) {
            return std::unexpected(malformed("PinDefaultValue: FString encode failed"));
        }
    }
    return writer.take_bytes();
}

} // namespace libuasset::blueprint_native
