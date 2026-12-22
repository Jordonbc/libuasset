#include "libuasset/libuasset_property_lookup.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "libuasset/libuasset_object_payload.h"
#include "object_payload.h"
#include "properties.h"

/** Owned property lookup result. */
struct lu_property_lookup_result {
    lu_tagged_stream_range range{};
    std::vector<lu_property_lookup_match> matches;
};

namespace {

constexpr const char* GSection = "property-lookup";
constexpr std::uint32_t GAllKeyFlags =
    LU_PROPERTY_KEY_HAS_NAME | LU_PROPERTY_KEY_HAS_PROPERTY_GUID |
    LU_PROPERTY_KEY_HAS_ARRAY_INDEX | LU_PROPERTY_KEY_HAS_ROOT_TYPE;

using libuasset::NameRef;
using libuasset::Package;
using libuasset::TaggedPropertyTag;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

lu_name_ref public_name(const NameRef& reference) noexcept {
    lu_name_ref result{};
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

void copy_guid_words(const libuasset::Guid& guid, std::uint8_t (&out)[16]) noexcept {
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0U; word < 4U; ++word) {
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>(
                (words[word] >> (8U * static_cast<unsigned>(byte))) & 0xFFU);
        }
    }
}

NameRef tag_root_type(const TaggedPropertyTag& tag) noexcept {
    if (tag.modern && !tag.type_tree.empty()) {
        return tag.type_tree.front().name;
    }
    return tag.legacy_type;
}

bool key_matches(const Package& package, const lu_property_lookup_key& key,
                 const TaggedPropertyTag& tag) {
    (void)package;
    const std::uint32_t flags = key.flags;
    if ((flags & LU_PROPERTY_KEY_HAS_NAME) != 0U &&
        (tag.name.index != key.name.index || tag.name.number != key.name.number)) {
        return false;
    }
    if ((flags & LU_PROPERTY_KEY_HAS_PROPERTY_GUID) != 0U) {
        if (!tag.has_property_guid) {
            return false;
        }
        std::uint8_t bytes[16] = {};
        copy_guid_words(tag.property_guid, bytes);
        if (std::memcmp(bytes, key.property_guid, sizeof(bytes)) != 0) {
            return false;
        }
    }
    if ((flags & LU_PROPERTY_KEY_HAS_ARRAY_INDEX) != 0U) {
        const std::int32_t index = tag.has_array_index ? tag.array_index : 0;
        if (index != key.array_index) {
            return false;
        }
    }
    if ((flags & LU_PROPERTY_KEY_HAS_ROOT_TYPE) != 0U) {
        const NameRef root = tag_root_type(tag);
        if (root.index != key.root_type.index || root.number != key.root_type.number) {
            return false;
        }
    }
    return true;
}

} // namespace

lu_status lu_package_lookup_export_properties(const lu_package* package, uint32_t export_index,
                                              const lu_property_lookup_key* key,
                                              lu_property_lookup_result** out_result,
                                              lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || key == nullptr || out_result == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, key and output are required", GSection);
            }
            if (key->struct_size != sizeof(*key)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Lookup key struct_size is invalid", GSection);
            }
            if ((key->flags & ~GAllKeyFlags) != 0U || key->flags == 0U) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Lookup key must specify between one and four valid criteria",
                                    GSection);
            }
            const std::vector<libuasset::ExportEntry>& exports = package->package.exports.entries();
            if (export_index >= exports.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            const Package& source = package->package;
            std::unique_ptr<lu_property_lookup_result> result =
                std::make_unique<lu_property_lookup_result>();
            ValueResult<libuasset::ObjectPayloadSnapshot> frame =
                libuasset::decode_object_payload(source, export_index);
            bool has_script = false;
            if (frame) {
                has_script = frame->info.has_script_block != 0U;
                result->range.offset = frame->info.script_offset;
                result->range.length = frame->info.script_size;
                result->range.export_index = export_index;
                result->range.class_stream = 1U;
            } else {
                const bool empty_script_range =
                    source.summary.versions.ue5_at_least(
                        libuasset::ue5_version::kScriptSerializationOffset) &&
                    exports[export_index].has_script_offsets &&
                    exports[export_index].script_serialization_start_offset == 0 &&
                    exports[export_index].script_serialization_end_offset == 0;
                if (!empty_script_range) {
                    return set_error(error, frame.error());
                }
            }
            if (has_script) {
                std::span<const std::uint8_t> payload;
                if (!source.get_export_payload(export_index, payload) ||
                    result->range.offset > payload.size() ||
                    result->range.length > payload.size() - result->range.offset) {
                    return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                        "Export payload is unavailable for script range", GSection);
                }
                const std::span<const std::uint8_t> script =
                    payload.subspan(static_cast<std::size_t>(result->range.offset),
                                    static_cast<std::size_t>(result->range.length));
                const libuasset::VersionView versions(source.summary.versions,
                                                      source.summary.custom_versions);
                libuasset::Diagnostics diagnostics;
                ValueResult<libuasset::TaggedPropertyStream> parsed =
                    libuasset::parse_tagged_property_stream(
                        script, true, versions, source.names, libuasset::ParseLimits{},
                        diagnostics, source.byte_swapped, false);
                if (!parsed) {
                    return set_error(error, parsed.error());
                }
                if (parsed->consumed_size != script.size()) {
                    return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                        "Script stream does not end at None", GSection);
                }
                std::uint32_t property_ordinal = 0U;
                for (const TaggedPropertyTag& tag : parsed->properties) {
                    if (tag.terminator) {
                        break;
                    }
                    const std::uint32_t ordinal = property_ordinal++;
                    if (!key_matches(source, *key, tag)) {
                        continue;
                    }
                    lu_property_lookup_match match{};
                    match.struct_size = static_cast<std::uint32_t>(sizeof(match));
                    match.property_ordinal = ordinal;
                    match.match_flags = key->flags;
                    match.declared_size = tag.size;
                    match.name = public_name(tag.name);
                    match.root_type = public_name(tag_root_type(tag));
                    match.array_index = tag.has_array_index ? tag.array_index : 0;
                    match.tag_offset = result->range.offset + tag.tag_offset;
                    match.tag_size = tag.tag_size;
                    if (tag.has_value_bytes) {
                        match.value_offset = result->range.offset + tag.value_offset;
                        match.value_size = tag.value_size;
                        match.has_value_bytes = 1U;
                    }
                    match.has_array_index = tag.has_array_index ? 1U : 0U;
                    match.has_property_guid = tag.has_property_guid ? 1U : 0U;
                    match.skipped_serialize = tag.skipped_serialize ? 1U : 0U;
                    if (tag.has_property_guid) {
                        copy_guid_words(tag.property_guid, match.property_guid);
                    }
                    match.ambiguous = 0U;
                    match.duplicate_name = 0U;
                    result->matches.push_back(match);
                }
            }
            const bool ambiguous = result->matches.size() > 1U;
            for (std::size_t index = 0U; index < result->matches.size(); ++index) {
                lu_property_lookup_match& match = result->matches[index];
                if (ambiguous) {
                    match.ambiguous = 1U;
                }
                for (std::size_t prior = 0U; prior < index; ++prior) {
                    const lu_property_lookup_match& earlier = result->matches[prior];
                    if (earlier.name.index == match.name.index &&
                        earlier.name.number == match.name.number &&
                        earlier.array_index == match.array_index) {
                        match.duplicate_name = 1U;
                        break;
                    }
                }
            }
            *out_result = result.release();
            return LU_OK;
        },
        GSection, "Unexpected property lookup failure");
}

uint32_t lu_property_lookup_result_count(const lu_property_lookup_result* result) {
    return result == nullptr ? 0U : static_cast<uint32_t>(result->matches.size());
}

lu_status lu_property_lookup_result_get(const lu_property_lookup_result* result,
                                        uint32_t match_index, lu_property_lookup_match* out,
                                        lu_error* error) {
    if (result == nullptr || out == nullptr || match_index >= result->matches.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Invalid property lookup match index or output", GSection);
    }
    *out = result->matches[match_index];
    out->struct_size = sizeof(*out);
    if (error != nullptr) {
        lu_error_clear(error);
    }
    return LU_OK;
}

lu_status lu_property_lookup_result_decode_value(const lu_package* package,
                                                 const lu_property_lookup_result* result,
                                                 uint32_t match_index,
                                                 lu_property_value** out_value, lu_error* error) {
    if (package == nullptr || result == nullptr || out_value == nullptr ||
        match_index >= result->matches.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Invalid package, lookup result, match index or output", GSection);
    }
    const lu_tagged_stream_range range = result->range;
    return lu_package_decode_property_value(package, &range,
                                            result->matches[match_index].property_ordinal,
                                            out_value, error);
}

void lu_property_lookup_result_release(lu_property_lookup_result* result) { delete result; }
