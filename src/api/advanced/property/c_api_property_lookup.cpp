// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/property_lookup.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <set>
#include <tuple>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "objects/object_payload.h"
#include "property/properties.h"
#include <libuasset/advanced/objects/object_payload.h>

/** Owned property lookup result. */
struct uasset_property_lookup_result {
    uasset_tagged_stream_range range{};
    std::vector<uasset_property_lookup_match> matches;
};

namespace {

constexpr const char* GSection = "property-lookup";
constexpr std::uint32_t GAllKeyFlags =
    UASSET_PROPERTY_KEY_HAS_NAME | UASSET_PROPERTY_KEY_HAS_PROPERTY_GUID |
    UASSET_PROPERTY_KEY_HAS_ARRAY_INDEX | UASSET_PROPERTY_KEY_HAS_ROOT_TYPE;

using libuasset::NameRef;
using libuasset::Package;
using libuasset::TaggedPropertyTag;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

uasset_name_ref public_name(const NameRef& reference) noexcept {
    uasset_name_ref result{};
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

bool key_matches(const Package& package, const uasset_property_lookup_key& key,
                 const TaggedPropertyTag& tag) {
    (void)package;
    const std::uint32_t flags = key.flags;
    if ((flags & UASSET_PROPERTY_KEY_HAS_NAME) != 0U &&
        (tag.name.index != key.name.index || tag.name.number != key.name.number)) {
        return false;
    }
    if ((flags & UASSET_PROPERTY_KEY_HAS_PROPERTY_GUID) != 0U) {
        if (!tag.has_property_guid) {
            return false;
        }
        std::uint8_t bytes[16] = {};
        copy_guid_words(tag.property_guid, bytes);
        if (std::memcmp(bytes, key.property_guid, sizeof(bytes)) != 0) {
            return false;
        }
    }
    if ((flags & UASSET_PROPERTY_KEY_HAS_ARRAY_INDEX) != 0U) {
        const std::int32_t index = tag.has_array_index ? tag.array_index : 0;
        if (index != key.array_index) {
            return false;
        }
    }
    if ((flags & UASSET_PROPERTY_KEY_HAS_ROOT_TYPE) != 0U) {
        const NameRef root = tag_root_type(tag);
        if (root.index != key.root_type.index || root.number != key.root_type.number) {
            return false;
        }
    }
    return true;
}

} // namespace

uasset_status uasset_package_lookup_export_properties(const uasset_package* package,
                                                      uint32_t export_index,
                                                      const uasset_property_lookup_key* key,
                                                      uasset_property_lookup_result** out_result,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || key == nullptr || out_result == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, key and output are required", GSection);
            }
            if (key->struct_size != sizeof(*key)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Lookup key struct_size is invalid", GSection);
            }
            if ((key->flags & ~GAllKeyFlags) != 0U || key->flags == 0U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Lookup key must specify between one and four valid criteria",
                                    GSection);
            }
            const std::vector<libuasset::ExportEntry>& exports = package->package.exports.entries();
            if (export_index >= exports.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            const Package& source = package->package;
            const bool empty_script_range =
                source.summary.versions.ue5_at_least(
                    libuasset::ue5_version::kScriptSerializationOffset) &&
                exports[export_index].has_script_offsets &&
                exports[export_index].script_serialization_start_offset == 0 &&
                exports[export_index].script_serialization_end_offset == 0;
            std::unique_ptr<uasset_property_lookup_result> result =
                std::make_unique<uasset_property_lookup_result>();
            ValueResult<libuasset::ObjectPayloadSnapshot> frame =
                libuasset::decode_object_payload(source, export_index);
            bool has_script = false;
            if (frame) {
                has_script = frame->info.has_script_block;
                result->range.offset = frame->info.script_offset;
                result->range.length = frame->info.script_size;
                result->range.export_index = export_index;
                result->range.class_stream = 1U;
            } else if (empty_script_range &&
                       frame.error().category == libuasset::ErrorCategory::unsupported_operation) {
                has_script = false;
            } else {
                return set_error(error, frame.error());
            }
            if (has_script) {
                std::span<const std::uint8_t> payload;
                if (!source.get_export_payload(export_index, payload) ||
                    result->range.offset > payload.size() ||
                    result->range.length > payload.size() - result->range.offset) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                        "Export payload is unavailable for script range", GSection);
                }
                const std::span<const std::uint8_t> script =
                    payload.subspan(static_cast<std::size_t>(result->range.offset),
                                    static_cast<std::size_t>(result->range.length));
                const libuasset::VersionView versions(source.summary.versions,
                                                      source.summary.custom_versions);
                libuasset::Diagnostics diagnostics;
                ValueResult<libuasset::TaggedPropertyStream> parsed =
                    libuasset::parse_tagged_property_stream(script, true, versions, source.names,
                                                            source.limits, diagnostics,
                                                            source.byte_swapped, false);
                if (!parsed) {
                    return set_error(error, parsed.error());
                }
                if (parsed->consumed_size != script.size()) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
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
                    uasset_property_lookup_match match{};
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
            std::set<std::tuple<std::uint32_t, std::uint32_t, std::int32_t>> seen_names;
            for (std::size_t index = 0U; index < result->matches.size(); ++index) {
                uasset_property_lookup_match& match = result->matches[index];
                if (ambiguous) {
                    match.ambiguous = 1U;
                }
                if (!seen_names.emplace(match.name.index, match.name.number, match.array_index)
                         .second) {
                    match.duplicate_name = 1U;
                }
            }
            *out_result = result.release();
            return UASSET_OK;
        },
        GSection, "Unexpected property lookup failure");
}

uint32_t uasset_property_lookup_result_count(const uasset_property_lookup_result* result) {
    return result == nullptr ? 0U : static_cast<uint32_t>(result->matches.size());
}

uasset_status uasset_property_lookup_result_get(const uasset_property_lookup_result* result,
                                                uint32_t match_index,
                                                uasset_property_lookup_match* out,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (result == nullptr || out == nullptr || match_index >= result->matches.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid property lookup match index or output", GSection);
            }
            *out = result->matches[match_index];
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected property lookup match read failure");
}

uasset_status uasset_property_lookup_result_decode_value(
    const uasset_package* package, const uasset_property_lookup_result* result,
    uint32_t match_index, uasset_property_value** out_value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || result == nullptr || out_value == nullptr ||
                match_index >= result->matches.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid package, lookup result, match index or output",
                                    GSection);
            }
            const uasset_tagged_stream_range range = result->range;
            const uasset_property_lookup_match& expected = result->matches[match_index];
            std::span<const std::uint8_t> payload;
            if (!package->package.get_export_payload(range.export_index, payload) ||
                range.offset > payload.size() || range.length > payload.size() - range.offset) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "Lookup result export range is no longer valid", GSection);
            }
            const std::span<const std::uint8_t> script = payload.subspan(
                static_cast<std::size_t>(range.offset), static_cast<std::size_t>(range.length));
            const libuasset::VersionView versions(package->package.summary.versions,
                                                  package->package.summary.custom_versions);
            libuasset::Diagnostics diagnostics;
            ValueResult<libuasset::TaggedPropertyStream> parsed =
                libuasset::parse_tagged_property_stream(
                    script, range.class_stream != 0U, versions, package->package.names,
                    package->package.limits, diagnostics, package->package.byte_swapped, false);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            if (parsed->consumed_size != script.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "Lookup result script stream no longer ends at None", GSection);
            }
            std::uint32_t ordinal = 0U;
            const TaggedPropertyTag* selected = nullptr;
            for (const TaggedPropertyTag& tag : parsed->properties) {
                if (tag.terminator) {
                    break;
                }
                if (ordinal == expected.property_ordinal) {
                    selected = &tag;
                    break;
                }
                ++ordinal;
            }
            const NameRef selected_root =
                selected == nullptr ? NameRef{} : tag_root_type(*selected);
            const std::int32_t selected_index =
                selected != nullptr && selected->has_array_index ? selected->array_index : 0;
            bool identity_matches =
                selected != nullptr && selected->name.index == expected.name.index &&
                selected->name.number == expected.name.number &&
                selected_root.index == expected.root_type.index &&
                selected_root.number == expected.root_type.number &&
                selected_index == expected.array_index &&
                (selected->has_property_guid ? 1U : 0U) == expected.has_property_guid &&
                (selected->skipped_serialize ? 1U : 0U) == expected.skipped_serialize;
            if (identity_matches && selected->has_property_guid) {
                std::uint8_t bytes[16] = {};
                copy_guid_words(selected->property_guid, bytes);
                identity_matches = std::memcmp(bytes, expected.property_guid, sizeof(bytes)) == 0;
            }
            if (!identity_matches) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "Lookup result tag identity no longer matches the package "
                                    "property stream",
                                    GSection);
            }
            return uasset_package_decode_property_value(package, &range, expected.property_ordinal,
                                                        out_value, error);
        },
        GSection, "Unexpected property lookup value decode failure");
}

void uasset_property_lookup_result_release(uasset_property_lookup_result* result) {
    delete result;
}
