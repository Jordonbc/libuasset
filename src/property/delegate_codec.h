// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/versioning.h"
#include "package/package_tables.h"
#include "property/property_values.h"

namespace libuasset {

struct Package;

/** Safety bound for one caller-supplied dynamic delegate payload. */
inline constexpr std::size_t GDelegateMaxPayloadBytes = 16U << 20;
/** Largest multicast invocation count representable in the int32 prefix. */
inline constexpr std::uint32_t GDelegateMaxMulticastCount = 0x7FFFFFFFU;

namespace delegate_detail {

/** Private decoded FScriptDelegate record before public translation. */
struct DecodedDelegateRecord {
    /** Stored signed package index; 0 means unbound. */
    std::int32_t package_index = 0;
    /** Classification in the package tables; valid is false for invalid indices. */
    PackageIndexClassification classification;
    /** Stored function FName reference. */
    NameRef function{};
    /** Nonzero when the function is not None. */
    std::uint8_t has_function_name = 0U;
    /** Nonzero when the record has no target and function None. */
    std::uint8_t is_unbound = 0U;
    /** Nonzero when no function name or no valid target makes the entry compactable. */
    std::uint8_t is_compactable = 0U;
    /** Nonzero when the v262 bHasPayload bool was present on the wire. */
    std::uint8_t has_payload_marker = 0U;
    /** Stored v262 bHasPayload value. */
    std::uint8_t payload_marker = 0U;
    /** Nonzero when the compact v263 function name had a payload suffix. */
    std::uint8_t compact_payload_suffix = 0U;
    /** Nonzero when a payload was present and decoded through a hook. */
    std::uint8_t has_payload = 0U;
    /** Nonzero when the record carried a payload whose bytes consumed 0. */
    std::uint8_t zero_length_payload = 0U;
    /** Payload byte offset relative to the record start, or 0. */
    std::uint64_t payload_offset = 0U;
    /** Exact consumed payload byte count when has_payload is nonzero, or 0. */
    std::uint64_t payload_size = 0U;
    /** Caller semantic schema kind from the payload hook. */
    std::uint32_t payload_schema_kind = 0U;
    /** Caller semantic scalar from the payload hook. */
    std::uint64_t payload_scalar = 0U;
    /** Optional owned decoded payload text. */
    std::optional<std::string> payload_text;
    /** Exact encoded record byte count. */
    std::size_t wire_size = 0U;
};

/** C-neutral caller delegate description for version-framed encoding. */
struct DelegateEncodeSpec {
    std::int32_t package_index = 0;
    NameRef function{};
    bool has_function_name = false;
    bool payload_present = false;
    std::span<const std::uint8_t> payload;
};

/** One caller virtual route to the schema-dependent payload bytes of a record. */
class DelegatePayloadDecoder {
  public:
    virtual ~DelegatePayloadDecoder() = default;

    /** Decodes the payload bytes at reader position and reports their exact length. */
    virtual Status decode(BinaryReader& reader, std::uint64_t record_start,
                          std::uint32_t& schema_kind, std::uint64_t& scalar,
                          std::optional<std::string>& text, std::uint64_t& consumed) = 0;
};

/** One descriptor in a dynamic delegate payload schema descriptor array. */
struct DelegatePayloadFieldDescriptor {
    /** Parameter FName reference. */
    NameRef field_name{};
    /** Property class/type name FName reference. */
    NameRef property_type_name{};
    /** Supplementary type path FName, or None for simple types. */
    NameRef extended_type_name{};
    /** Recursive container inner field descriptors. */
    std::vector<DelegatePayloadFieldDescriptor> inner_fields;
};

/** C-neutral caller description of one dynamic delegate payload field. */
struct DelegatePayloadEncodeField {
    /** Parameter name reference; None permitted for container inner fields. */
    NameRef field_name{};
    /** Property type/class name reference. */
    NameRef property_type_name{};
    /** Supplementary type path reference, or None. */
    NameRef extended_type_name{};
    /** Direct binary value wire bytes for this field. */
    std::span<const std::uint8_t> value_wire;
    /** Recursive inner descriptors for container fields. */
    std::vector<DelegatePayloadEncodeField> inner_fields;
};

/** Decodes one built-in schema descriptor array plus binary payload data. */
ValueResult<DecodedPropertyValue>
decode_builtin_payload_document(const Package& package, std::span<const std::uint8_t> bytes,
                                std::uint64_t& consumed);

/** Creates the built-in schema-derived direct-binary payload decoder. */
std::unique_ptr<DelegatePayloadDecoder> make_builtin_payload_decoder(const Package& package);

/**
 * Encodes one dynamic delegate payload: schema descriptor array followed by
 * binary field data in schema field order, with no length prefix.
 */
ValueResult<std::vector<std::uint8_t>>
encode_builtin_payload(const Package& package, std::span<const DelegatePayloadEncodeField> fields);

/** One decoded multicast entry with its exact wire extent. */
struct DecodedMulticastEntry {
    DecodedDelegateRecord record;
    std::size_t wire_offset = 0U;
};

/** Error section/offset used for failures produced by the shared codec. */
struct DelegateErrorContext {
    /** Section reported on codec-generated errors. */
    const char* section = "script-delegate";
    /** Optional absolute byte offset reported on codec-generated errors. */
    std::optional<std::uint64_t> offset;
};

/** Options controlling one standalone FScriptDelegate record decode. */
struct DelegateDecodeOptions {
    /** Require exact input consumption after the record. */
    bool require_end = false;
    /** Error context for codec-generated failures. */
    DelegateErrorContext error;
};

/** Options controlling one multicast delegate value decode. */
struct MulticastDecodeOptions {
    /** Require exact input consumption after the records. */
    bool require_end = false;
    /** Remove compactable records while preserving survivor order. */
    bool compact_entries = false;
    /** Error context for codec-generated failures. */
    DelegateErrorContext error;
};

/** One decoded record together with its exact wire extent. */
struct DecodedDelegateExtent {
    /** Decoded record fields. */
    DecodedDelegateRecord record;
    /** Exact encoded record byte count. */
    std::size_t wire_size = 0U;
};

/**
 * Decodes one FScriptDelegate record using the package's stored version.
 *
 * The reader must be positioned at the record start. The payload hook is only
 * consulted when the stored version frames payload bytes; a missing hook then
 * yields schema_unresolved without consulting the record's remaining bytes.
 */
ValueResult<DecodedDelegateRecord>
decode_delegate_record(const Package& package, BinaryReader& reader, const VersionView& versions,
                       DelegatePayloadDecoder* payload_decoder, const DelegateErrorContext& error);

/** Decodes one standalone FScriptDelegate value with optional exact consumption. */
ValueResult<DecodedDelegateExtent> decode_delegate_single(const Package& package,
                                                          std::span<const std::uint8_t> bytes,
                                                          const VersionView& versions,
                                                          DelegatePayloadDecoder* payload_decoder,
                                                          const DelegateDecodeOptions& options);

/** Decodes one multicast delegate value with bounded count and optional compaction. */
ValueResult<std::vector<DecodedMulticastEntry>>
decode_multicast_delegate(const Package& package, std::span<const std::uint8_t> bytes,
                          const VersionView& versions, DelegatePayloadDecoder* payload_decoder,
                          const MulticastDecodeOptions& options);

/**
 * Validates one caller delegate description against package tables and limits.
 */
Status validate_delegate_spec(const Package& package, const DelegateEncodeSpec& value,
                              const DelegateErrorContext& error);

/**
 * Appends one delegate record according to the stored payload version.
 */
Status encode_delegate_record(const Package& package, const DelegateEncodeSpec& value,
                              const VersionView& versions, BinaryWriter& writer,
                              const DelegateErrorContext& error);

/**
 * Validates, save-compacts and encodes a multicast invocation list.
 *
 * The caller supplies the already parsed invocation descriptions; compactable
 * entries are removed while preserving survivor order.
 */
Status encode_multicast_delegate(const Package& package,
                                 std::span<const DelegateEncodeSpec> entries,
                                 const VersionView& versions, BinaryWriter& writer,
                                 const DelegateErrorContext& error);

} // namespace delegate_detail

} // namespace libuasset
