// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "blueprint/blueprint_decode.h"
#include "blueprint/blueprint_encode.h"
#include "blueprint/blueprint_format.h"
#include "core/error.h"
#include "format/binary_types.h"
#include "package/package.h"

struct uasset_external_schema_context;

namespace libuasset::blueprint_native {

/** Blueprint graph object family resolved for one class reference. */
enum class ClassFamily : std::uint32_t { unknown = 0U, graph = 1U, node = 2U };

/** Documented native class payload kind after the UEdGraphNode Pins array. */
enum class PayloadKind : std::uint32_t {
    none = 0U,
    editable_pin_base = 1U,
    cast_patch_to_type = 2U,
    dynamic_cast_node = 3U,
    bitmask_literal = 4U,
    gameplay_cue_event = 5U
};

/** Resolution of one export class package index into the graph/node family. */
struct ClassResolution {
    /** Resolved family, or unknown when unrelated/unproven/unresolvable. */
    ClassFamily family = ClassFamily::unknown;
    /** True when the class is the exact UEdGraph/UEdGraphNode native class. */
    bool exact = false;
    /** True when a documented native K2Node/EdGraphNode subclass matched by name. */
    bool documented_native = false;
    /** Resolved canonical class path. */
    std::string class_path;
    /** Documented native payload kind for the resolved class. */
    PayloadKind payload = PayloadKind::none;
    /** Error only for malformed stored class reference data; category none otherwise. */
    Error error;
};

/** One decoded FUserPinInfo entry of UK2Node_EditablePinBase. */
struct DecodedUserPinInfo {
    /** Resolved PinName text (FName at Framework >= 31, FString before). */
    std::string pin_name;
    /** Stored PinName FName reference when the modern FName form was used. */
    NameRef pin_name_ref;
    /** True when PinName was stored as FName. */
    bool pin_name_is_fname = false;
    /** Decoded FEdGraphPinType. */
    DecodedBlueprintPinType pin_type;
    /** Stored EDirection byte. */
    std::uint8_t direction = 0U;
    /** Resolved PinDefaultValue text. */
    std::string pin_default_value;
};

/** Documented native class payload decoded after the Pins array. */
struct DecodedClassPayload {
    /** Documented payload kind. */
    PayloadKind kind = PayloadKind::none;
    /** Decoded FUserPinInfo entries for editable_pin_base. */
    std::vector<DecodedUserPinInfo> user_pins;
    /** Stored PureState enum byte for dynamic_cast. */
    std::uint8_t pure_state = 0U;
    /** True when the PureState byte was present. */
    bool has_pure_state = false;
};

/** Complete native node payload decode result. */
struct DecodedNodeNative {
    /** Resolved class. */
    ClassResolution classification;
    /** Native Pins array offset in export-payload bytes. */
    std::uint64_t pins_offset = 0U;
    /** Bytes consumed by the Pins array. */
    std::uint64_t pins_size = 0U;
    /** Class payload offset in export-payload bytes. */
    std::uint64_t class_payload_offset = 0U;
    /** Bytes consumed by the documented class payload. */
    std::uint64_t class_payload_size = 0U;
    /** Decoded owning-node Pins array. */
    DecodedBlueprintPinList pins;
    /** Decoded class payload. */
    DecodedClassPayload class_payload;
    /** Opaque class tail bytes after documented payload consumption. */
    std::vector<std::uint8_t> opaque_tail;
};

/** Caller-supplied FUserPinInfo descriptor for editable-pin-base encoding. */
struct EncUserPinInfo {
    /** UTF-8 PinName text for the legacy pre-31 FString form. */
    blueprint_encode::TextInput pin_name_text;
    /** PinName FName reference for Framework >= PinsStoreFName (31). */
    NameRef pin_name;
    /** FEdGraphPinType descriptor. */
    blueprint_encode::PinTypeDesc pin_type;
    /** EDirection byte value. */
    std::uint8_t direction = 0U;
    /** UTF-8 PinDefaultValue text. */
    blueprint_encode::TextInput pin_default_value;
};

/**
 * Classifies one export class package index into the graph/node family.
 *
 * Uses exact native UEdGraph/UEdGraphNode verification, authoritative
 * local/context class ancestry against /Script/Engine.EdGraph and
 * /Script/Engine.EdGraphNode, and documented K2Node_ and EdGraphNode_ native
 * subclasses of the BlueprintGraph module whose superclass chain is not in the
 * package. Unrelated classes (for example Actor-derived classes) and unproven
 * graph subclasses resolve to unknown. The returned error category is non-none
 * only for malformed stored references.
 *
 * @param package Package owning the class reference.
 * @param class_index Raw class package index.
 * @param context Optional external schema context.
 * @return Resolution outcome.
 */
ClassResolution classify_class(const Package& package, std::int32_t class_index,
                               const uasset_external_schema_context* context);

/**
 * Resolves the documented native payload kind for a canonical class path.
 *
 * @param class_path Canonical class path.
 * @return Documented payload kind; none when no class-specific payload is specified.
 */
PayloadKind payload_kind_for_class(std::string_view class_path);

/**
 * Decodes one node export's Pins array, documented class payload and opaque tail.
 *
 * The export class must be a proven UEdGraphNode family class. Exact
 * UEdGraphNode and documented native payload classes reject trailing native
 * bytes; undocumented derived classes preserve unknown trailing bytes as
 * opaque_tail. CDO bodies and pre-EdGraphPinOptimized formats return
 * unsupported_operation. Malformed counts, bounds, byte order and trailing
 * rules fail; unsupported legacy class payload layouts fail closed.
 * DynamicCast automatic decoding uses the current enum-byte form only because
 * the legacy gate ordinal is unspecified; explicit form APIs cover legacy
 * bool32 payloads.
 *
 * @param package Package owning the export.
 * @param export_index Zero-based export table index.
 * @param format Validated Blueprint format snapshot.
 * @param context Optional external schema context.
 * @return Decoded native node payload or Error.
 */
ValueResult<DecodedNodeNative> decode_node_native(const Package& package,
                                                  std::uint32_t export_index,
                                                  const BlueprintFormat& format,
                                                  const uasset_external_schema_context* context);

/**
 * Decodes a UK2Node_EditablePinBase FUserPinInfo array.
 *
 * @param package Package supplying name and import/export tables.
 * @param data Borrowed array bytes.
 * @param format Validated Blueprint format snapshot.
 * @param out_consumed Receives bytes consumed on success.
 * @return Decoded entries or unsupported/malformed Error.
 */
ValueResult<std::vector<DecodedUserPinInfo>>
decode_user_pin_infos(const Package& package, std::span<const std::uint8_t> data,
                      const BlueprintFormat& format, std::size_t& out_consumed);

/**
 * Encodes a UK2Node_EditablePinBase FUserPinInfo array.
 *
 * @param package Package supplying name and import/export tables.
 * @param entries Caller-supplied entries in wire order.
 * @param format Validated Blueprint format snapshot.
 * @return Encoded array bytes or unsupported/malformed Error.
 */
ValueResult<std::vector<std::uint8_t>>
encode_user_pin_infos(const Package& package, std::span<const EncUserPinInfo> entries,
                      const BlueprintFormat& format);

} // namespace libuasset::blueprint_native
