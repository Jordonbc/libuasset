// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"

namespace libuasset {

/** Structured failure reason for private object payload framing decoding. */
enum class ObjectPayloadDecodeFailure : std::uint32_t {
    /** Decode succeeded. */
    none = 0,
    /** Caller supplied an invalid argument or export index. */
    invalid_argument,
    /** Package version is not a supported UE5 version. */
    unsupported_version,
    /** Framing layout or class/version combination is unsupported. */
    unsupported_layout,
    /** Required authoritative script-offset context is missing. */
    missing_context,
    /** Payload bytes violate documented framing rules. */
    malformed,
    /** Internal inconsistency or propagation failure. */
    internal
};

/** Private framing classification of one export payload. */
enum class ExportPayloadState : std::uint32_t {
    /** Frame decoded with no opaque tail. */
    decoded = 0,
    /** Frame decoded with preserved opaque native tail bytes. */
    decoded_opaque_tail = 1,
    /** Export payload has zero bytes. */
    empty = 2,
    /** Framing version or layout is unsupported. */
    unsupported_framing = 3,
    /** Required package context is missing. */
    missing_context = 4,
    /** Payload bytes violate documented framing rules. */
    malformed = 5
};

/** Private native structure support classification of one export. */
enum class ExportNativeSupport : std::uint32_t {
    /** Native UStruct-family layout decoded. */
    supported = 0,
    /** Class path has no verified native layout decoder. */
    unsupported_class = 1,
    /** Export is not a non-CDO UStruct-family object frame. */
    wrong_frame = 2,
    /** Payload framing or native fields are malformed. */
    malformed = 3
};

/** Private object payload family classified from class path and flags. */
enum class ObjectPayloadFamily : std::uint32_t {
    /** Class path could not be resolved to a documented family. */
    unknown = 0,
    /** Exact ordinary CoreUObject.Object. */
    object = 1,
    /** Exact CoreUObject.Class object (class_index 0 or verified import). */
    exact_uclass = 2,
    /** Class-derived object (including Engine.BlueprintGeneratedClass). */
    class_type = 3,
    /** CoreUObject.ScriptStruct schema object. */
    struct_type = 4,
    /** CoreUObject.Function object. */
    function = 5,
    /** UEnum/UUserDefinedEnum family object (reflected tags only). */
    enum_type = 6,
    /** Exact CoreUObject.Field object. */
    field = 7
};

/** C-neutral object payload framing fields backing the public C ABI. */
struct ObjectPayloadInfo {
    /** Decoded object payload family. */
    ObjectPayloadFamily family = ObjectPayloadFamily::unknown;
    /** Raw stored export object flags, unchanged. */
    std::uint32_t object_flags = 0U;
    /** Export class package index. */
    std::int32_t class_ref = 0;
    /** Export super package index. */
    std::int32_t super_ref = 0;
    /** Export template package index. */
    std::int32_t template_ref = 0;
    /** Export outer package index. */
    std::int32_t outer_ref = 0;
    /** Complete export payload byte length. */
    std::uint64_t payload_size = 0U;
    /** Start of opaque native prefix before the script block. */
    std::uint64_t prefix_offset = 0U;
    /** Byte length of the opaque native prefix. */
    std::uint64_t prefix_size = 0U;
    /** Start of the tagged script-property stream. */
    std::uint64_t script_offset = 0U;
    /** Byte length of the tagged script-property stream (including None). */
    std::uint64_t script_size = 0U;
    /** Start of the lazy-object GUID marker (zero when not present). */
    std::uint64_t marker_offset = 0U;
    /** Marker length in bytes: 0, 4 (no GUID) or 20 (with GUID). */
    std::uint64_t marker_size = 0U;
    /** First byte after framing known to this snapshot. */
    std::uint64_t native_tail_offset = 0U;
    /** Uninterpreted payload byte count from native_tail_offset to end. */
    std::uint64_t native_tail_size = 0U;
    /** Lazy GUID words in native byte order; zero unless has_lazy_guid. */
    std::array<std::uint32_t, 4> lazy_guid_words{};
    /** True when the export carries the class-default-object flag. */
    bool is_class_default_object = false;
    /** True when the export entry stores script offset fields. */
    bool has_script_offset_fields = false;
    /** True when a validated tagged script stream is present. */
    bool has_script_block = false;
    /** True when the lazy marker is present and validated. */
    bool has_lazy_marker = false;
    /** True when the marker carries a nonzero FGuid. */
    bool has_lazy_guid = false;
    /** True for a root class-control stream (UObject scripts). */
    bool script_has_class_control_gate = false;
};

/** Owned object payload framing snapshot backing the public C ABI. */
struct ObjectPayloadSnapshot {
    /** Private framing fields. */
    ObjectPayloadInfo info{};
    /** Resolved class path text; empty when class_index is the exact UClass sentinel. */
    std::string class_path;
    /** Exact copy of the export payload bytes for read-only boundary access. */
    std::vector<std::uint8_t> payload_bytes;
};

/**
 * Decodes the documented UObject payload framing of one export.
 *
 * @param package Loaded package supplying export entries and versions.
 * @param export_index Export table index.
 * @return Snapshot or malformed/unsupported Error.
 */
ValueResult<ObjectPayloadSnapshot> decode_object_payload(const Package& package,
                                                         std::uint32_t export_index);

/**
 * Decodes the object payload framing without copying the payload bytes.
 *
 * @param package Loaded package supplying export entries and versions.
 * @param export_index Export table index.
 * @param out_failure Receives the structured decode failure reason.
 * @return Snapshot with empty payload_bytes or malformed/unsupported Error.
 */
ValueResult<ObjectPayloadSnapshot> decode_payload_frame(const Package& package,
                                                        std::uint32_t export_index,
                                                        ObjectPayloadDecodeFailure& out_failure);

/**
 * Classifies one export's payload framing without failing on unsupported or
 * malformed payloads.
 *
 * @param package Loaded package supplying export entries and versions.
 * @param export_index Export table index.
 * @param out_state Receives the classified framing state.
 * @param out_info Receives the framing record when the frame decoded.
 * @param out_detail Receives the underlying error when not decoded/empty.
 * @return Success or invalid-argument/internal Error.
 */
Status classify_export_payload(const Package& package, std::uint32_t export_index,
                               ExportPayloadState& out_state, ObjectPayloadInfo& out_info,
                               Error& out_detail);

/**
 * Classifies native UStruct-family structure support for one export.
 *
 * @param package Loaded package supplying export entries and versions.
 * @param export_index Export table index.
 * @param out_support Receives the classified support state.
 * @return Success or invalid-argument/internal Error.
 */
Status classify_export_native_support(const Package& package, std::uint32_t export_index,
                                      ExportNativeSupport& out_support);

/** C-neutral request for composing one complete object export payload. */
struct ObjectPayloadFrameInput {
    /** True when a script region is present between prefix and marker/tail. */
    bool has_script = false;
    /** True to emit the lazy-object GUID marker. */
    bool include_marker = false;
    /** True when the lazy marker carries a nonzero GUID. */
    bool has_lazy_guid = false;
    /** Lazy GUID words in native host order. */
    std::array<std::uint32_t, 4> lazy_guid_words{};
    /** Opaque native prefix bytes before the script region. */
    std::span<const std::uint8_t> prefix;
    /** Complete script bytes, required when has_script is true. */
    std::span<const std::uint8_t> script;
    /** Opaque native tail bytes after the marker/tail frame. */
    std::span<const std::uint8_t> tail;
};

/**
 * Validates marker, GUID and exact-UClass prefix framing constraints.
 *
 * @param has_script True when a script region is present.
 * @param include_marker True to emit the lazy marker.
 * @param has_lazy_guid True when the marker carries a GUID.
 * @param lazy_guid_words Lazy GUID words in native host order.
 * @param has_prefix True when a nonzero prefix is present.
 * @return Success or invalid-argument Error.
 */
Status validate_object_payload_frame(bool has_script, bool include_marker, bool has_lazy_guid,
                                     const std::array<std::uint32_t, 4>& lazy_guid_words,
                                     bool has_prefix);

/**
 * Composes one complete object export payload from validated frame regions.
 *
 * Emits prefix, script, optional byte-order-aware lazy marker and tail in stored
 * package byte order. Marker constraints and size overflow are validated.
 *
 * @param package Package supplying stored byte order.
 * @param input Frame regions and marker request.
 * @return Payload bytes or invalid-argument Error.
 */
ValueResult<std::vector<std::uint8_t>> compose_object_payload(const Package& package,
                                                              const ObjectPayloadFrameInput& input);

} // namespace libuasset
