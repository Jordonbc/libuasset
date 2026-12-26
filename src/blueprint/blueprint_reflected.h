#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "property/properties.h"
#include "property/property_values.h"
#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/property/object_properties.h>

namespace libuasset::blueprint_reflected {

/** One decoded Name -> FGuid map entry. */
struct GuidMapEntry {
    /** Stored Name key reference. */
    NameRef name{};
    /** Resolved key text. */
    std::string name_text;
    /** Stored GUID value. */
    Guid guid{};
};

/** One reflected tag plus optional decoded value document. */
struct ReflectedTag {
    /** Parsed tag metadata and exact wire offsets. */
    TaggedPropertyTag tag;
    /** Resolved stored property name text. */
    std::string stored_name;
    /** Effective name after PropertyGuids redirect resolution. */
    std::string effective_name;
    /** Resolved root type name text. */
    std::string root_type_name;
    /** Rendered complete type tree text. */
    std::string type_tree_text;
    /** Resolved GUID-mapped property name when present. */
    std::string guid_mapped_name;
    /** Matched Blueprint field identity. */
    std::uint32_t field_id = UASSET_BLUEPRINT_FIELD_UNKNOWN;
    /** Public decode state value. */
    std::uint32_t decode_state = UASSET_BLUEPRINT_TAG_DECODED;
    /** Nonzero when a GUID map entry matched this tag's PropertyGuid. */
    bool has_guid_mapped_name = false;
    /** Nonzero when the GUID-mapped name differs from the stored name. */
    bool guid_redirected = false;
    /** Nonzero when the tag carried value bytes. */
    bool has_value_bytes = false;
    /** Nonzero when SkipSerialize was set. */
    bool skipped_serialize = false;
    /** Nonzero for modern complete-type tags. */
    bool modern = false;
    /** Decoded generic value document when decode_state is DECODED/CUSTOM. */
    DecodedPropertyValue document;
};

/** Parsed reflected frame shared by Blueprint objects and graph objects. */
struct ReflectedObject {
    /** Frame metadata from the generic object frame reader. */
    uasset_object_property_frame frame{};
    /** Export table index. */
    std::uint32_t export_index = 0U;
    /** Caller-assigned classification. */
    std::uint32_t kind = 0U;
    /** Resolved export class path. */
    std::string class_path;
    /** Reflected tags in wire order (excluding None). */
    std::vector<ReflectedTag> tags;
    /** Authoritative PropertyGuids map entries. */
    std::vector<GuidMapEntry> property_guids;
    /** CookedPropertyGuids map entries. */
    std::vector<GuidMapEntry> cooked_property_guids;
    /** Exact tagged stream bytes. */
    std::vector<std::uint8_t> stream_bytes;
    /** Trailing bytes after the decoded frame. */
    std::vector<std::uint8_t> trailing_bytes;
};

/**
 * Parses one export's reflected frame into tags and decoded values.
 *
 * The caller supplies the export class path, kind and the frame returned by
 * uasset_package_read_export_properties. Unknown tags and unsupported values are
 * retained with exact bytes; malformed known values fail.
 */
ValueResult<ReflectedObject> parse_reflected_object(const Package& package,
                                                    std::uint32_t export_index,
                                                    const uasset_object_property_frame& frame,
                                                    std::uint32_t kind, std::string class_path);

/** Finds the first tag matching a Blueprint field identity. */
const ReflectedTag* find_tag(const ReflectedObject& object, std::uint32_t field_id);

/** Mutable first-tag-overload used internally by specialized decoders. */
ReflectedTag* find_tag_mutable(ReflectedObject& object, std::uint32_t field_id);

/** Extracts a Name -> FGuid map document into entries. */
Status extract_guid_map(const DecodedPropertyValue& document,
                        std::vector<GuidMapEntry>& out_entries);

/** Classifies one export class path into uasset_blueprint_object_kind. */
std::uint32_t classify_object_path(const Package& package, std::int32_t class_index);

} // namespace libuasset::blueprint_reflected
