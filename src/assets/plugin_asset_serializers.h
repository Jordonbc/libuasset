// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/serialization_archive.h"

namespace libuasset {

/** Capability kind of one plugin serializer entry (21.3 §1). */
enum class PluginAssetCapability {
    unknown,
    native_payload,
    structured,
    migration_only,
    no_payload,
    external_blocked,
};

/** Direction-independent branch selection for plugin payload contracts. */
struct PluginAssetContext {
    bool swapped = false;
    bool cooking = false;
    bool legacy = false;
    std::int32_t gate_version[2] = {0, 0};
    bool has_gate_version[2] = {false, false};
    ParseLimits limits{};

    /** Returns the selected custom-version gate value when supplied. */
    std::optional<std::int32_t> gate(std::size_t index) const noexcept {
        return index < 2U && has_gate_version[index]
                   ? std::optional<std::int32_t>(gate_version[index])
                   : std::nullopt;
    }
};

/**
 * One statically declared payload contract family.
 *
 * Entries are keyed by canonical class/struct path and cover the families in
 * 21.3 §2-§20. Families without a typed payload codec (migration/fixup,
 * external, or layouts with engine-internal nested structures) report their
 * classification and have no codec tag.
 */
struct PluginAssetEntry {
    const char* bare_name;
    PluginAssetCapability capability;
    bool is_struct;
    bool calls_super;
    bool stamps_custom_version;
    bool has_opaque_data;
    bool is_part_a;
    std::uint32_t gate_count;
    const char* codec;
};

/** Looks up one entry by canonical path or bare name (ASCII case-insensitive). */
const PluginAssetEntry* find_plugin_asset_entry(std::string_view class_path) noexcept;

/** Compares a payload's stored path or bare name against the entry identity. */
bool plugin_asset_identity_matches(std::string_view stored, std::string_view bare) noexcept;

/** Returns the full plugin asset registry (static storage). */
std::span<const PluginAssetEntry> plugin_asset_entries() noexcept;

/** Decoded typed tail facts shared by all codec families. */
struct PluginDecodedPayload {
    std::string class_path;
    /** Offset where unconsumed opaque bytes begin (equal to input size if none). */
    std::uint64_t tail_offset = 0;
    /** True when the contract requires the tail to be preserved opaque. */
    bool tail_opaque_required = false;
    /** Typed scalar/string fields keyed by contract field name. */
    struct ScalarField {
        std::string name;
        std::int64_t integer = 0;
        double real = 0.0;
        std::string text;
        enum class Kind { integer, real, text, boolean } kind = Kind::integer;
    };
    std::vector<ScalarField> fields;

    void set_integer(std::string name, std::int64_t value);
    void set_unsigned(std::string name, std::uint64_t value);
    void set_real(std::string name, double value);
    void set_text(std::string name, std::string value);
    void set_bool(std::string name, bool value);
    const ScalarField* find(std::string_view name) const noexcept;
};

/**
 * Decodes a statically specified payload by codec tag (21.3 §2-§20).
 *
 * @param codec Registry codec tag.
 * @param context Branch and version-gate context.
 * @param bytes Caller-owned payload bytes.
 * @return Decoded payload and opaque tail bounds, or a parse error.
 */
ValueResult<PluginDecodedPayload> decode_plugin_asset_part_a(std::string_view codec,
                                                             const PluginAssetContext& context,
                                                             std::span<const std::uint8_t> bytes);

/**
 * Encodes a decoded payload plus optional opaque tail bytes.
 *
 * @param codec Registry codec tag.
 * @param context Branch and version-gate context.
 * @param payload Previously decoded payload fields.
 * @param tail Opaque trailing bytes appended verbatim.
 * @return Encoded bytes or an error.
 */
ValueResult<std::vector<std::uint8_t>>
encode_plugin_asset_part_a(std::string_view codec, const PluginAssetContext& context,
                           const PluginDecodedPayload& payload, std::span<const std::uint8_t> tail);

} // namespace libuasset
