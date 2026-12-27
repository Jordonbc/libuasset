// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/enum_object.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/advanced/objects/c_api_object_payload_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "objects/object_payload.h"
#include "package/package_object_class.h"
#include "property/properties.h"

/** Owned enum object snapshot. */
struct uasset_enum_object {
    uasset_enum_object_info info{};
    std::string class_path;
    uasset_tagged_stream_range range{};
    std::vector<uasset_enum_object_property_info> properties;
};

namespace {

constexpr const char* GSection = "enum-object";

using libuasset::NameRef;
using libuasset::TaggedPropertyTag;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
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

uasset_status require_enum(const uasset_enum_object* object, uasset_error* error) noexcept {
    if (object == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Enum object is required",
                            GSection);
    }
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_decode_enum_object(const uasset_package* package,
                                                uint32_t export_index,
                                                uasset_enum_object** out_object,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_object == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            ValueResult<libuasset::ObjectPayloadSnapshot> frame =
                libuasset::decode_object_payload(package->package, export_index);
            if (!frame) {
                return set_error(error, frame.error());
            }
            std::string class_path = frame->class_path;
            const std::size_t separator = class_path.find_last_of(".:");
            const std::string_view minor =
                separator == std::string::npos
                    ? std::string_view(class_path)
                    : std::string_view(class_path).substr(separator + 1U);
            uasset_enum_object_class class_kind = UASSET_ENUM_OBJECT_UNKNOWN;
            if (frame->info.family == libuasset::ObjectPayloadFamily::enum_type) {
                if (minor == "Enum") {
                    class_kind = UASSET_ENUM_OBJECT_ENUM;
                } else if (minor == "UserDefinedEnum") {
                    class_kind = UASSET_ENUM_OBJECT_USER_DEFINED;
                }
            }
            if (class_kind == UASSET_ENUM_OBJECT_UNKNOWN) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export is not a UEnum/UUserDefinedEnum class-family object",
                                    GSection);
            }
            std::unique_ptr<uasset_enum_object> result = std::make_unique<uasset_enum_object>();
            result->info.struct_size = static_cast<std::uint32_t>(sizeof(result->info));
            result->info.class_kind = static_cast<std::uint32_t>(class_kind);
            result->info.family = static_cast<std::uint32_t>(frame->info.family);
            result->info.object_flags = frame->info.object_flags;
            result->info.class_ref = frame->info.class_ref;
            result->info.payload_size = frame->info.payload_size;
            result->info.script_offset = frame->info.script_offset;
            result->info.script_size = frame->info.script_size;
            result->info.native_tail_offset = frame->info.native_tail_offset;
            result->info.native_tail_size = frame->info.native_tail_size;
            for (std::size_t index = 0U; index < 4U; ++index) {
                result->info.lazy_guid_words[index] = frame->info.lazy_guid_words[index];
            }
            result->info.has_script_block = frame->info.has_script_block ? 1U : 0U;
            result->info.has_lazy_marker = frame->info.has_lazy_marker ? 1U : 0U;
            result->info.has_lazy_guid = frame->info.has_lazy_guid ? 1U : 0U;
            result->info.is_class_default_object = frame->info.is_class_default_object ? 1U : 0U;
            result->class_path = std::move(class_path);
            result->range = {frame->info.script_offset, frame->info.script_size, export_index, 1U};
            if (result->info.has_script_block != 0U) {
                std::span<const std::uint8_t> payload;
                if (!package->package.get_export_payload(export_index, payload) ||
                    result->range.offset > payload.size() ||
                    result->range.length > payload.size() - result->range.offset) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                        "Export payload is unavailable for script range", GSection);
                }
                const std::span<const std::uint8_t> script =
                    payload.subspan(static_cast<std::size_t>(result->range.offset),
                                    static_cast<std::size_t>(result->range.length));
                const libuasset::VersionView versions(package->package.summary.versions,
                                                      package->package.summary.custom_versions);
                libuasset::Diagnostics diagnostics;
                ValueResult<libuasset::TaggedPropertyStream> parsed =
                    libuasset::parse_tagged_property_stream(
                        script, true, versions, package->package.names, package->package.limits,
                        diagnostics, package->package.byte_swapped, false);
                if (!parsed) {
                    return set_error(error, parsed.error());
                }
                if (parsed->consumed_size != script.size()) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                        "Script stream does not end at None", GSection);
                }
                std::uint32_t ordinal = 0U;
                for (const TaggedPropertyTag& tag : parsed->properties) {
                    if (tag.terminator) {
                        break;
                    }
                    uasset_enum_object_property_info info{};
                    info.struct_size =
                        static_cast<std::uint32_t>(sizeof(uasset_enum_object_property_info));
                    info.property_ordinal = ordinal++;
                    info.declared_size = tag.size;
                    info.array_index = tag.has_array_index ? tag.array_index : 0;
                    info.name = public_name(tag.name);
                    info.root_type = public_name(tag_root_type(tag));
                    info.tag_offset = result->range.offset + tag.tag_offset;
                    info.tag_size = tag.tag_size;
                    if (tag.has_value_bytes) {
                        info.value_offset = result->range.offset + tag.value_offset;
                        info.value_size = tag.value_size;
                        info.has_value_bytes = 1U;
                    }
                    info.has_array_index = tag.has_array_index ? 1U : 0U;
                    info.has_property_guid = tag.has_property_guid ? 1U : 0U;
                    info.skipped_serialize = tag.skipped_serialize ? 1U : 0U;
                    if (tag.has_property_guid) {
                        copy_guid_words(tag.property_guid, info.property_guid);
                    }
                    result->properties.push_back(info);
                }
            }
            result->info.property_count = static_cast<std::uint32_t>(result->properties.size());
            *out_object = result.release();
            return UASSET_OK;
        },
        GSection, "Unexpected enum object decode failure");
}

uasset_status uasset_enum_object_get_info(const uasset_enum_object* object,
                                          uasset_enum_object_info* out_info, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_enum(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Info output is required",
                                    GSection);
            }
            *out_info = object->info;
            out_info->struct_size = sizeof(*out_info);
            return UASSET_OK;
        },
        GSection, "Unexpected enum object info read failure");
}

uasset_status uasset_enum_object_get_class_path(const uasset_enum_object* object,
                                                uasset_string* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_enum(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "String output is required", GSection);
            }
            return make_uasset_string(object->class_path, out, error);
        },
        GSection, "Unexpected enum class path failure");
}

uint32_t uasset_enum_object_property_count(const uasset_enum_object* object) {
    return object == nullptr ? 0U : static_cast<uint32_t>(object->properties.size());
}

uasset_status uasset_enum_object_get_property(const uasset_enum_object* object, uint32_t ordinal,
                                              uasset_enum_object_property_info* out,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_enum(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr || ordinal >= object->properties.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid enum property ordinal or output", GSection);
            }
            *out = object->properties[ordinal];
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected enum property read failure");
}

uasset_status uasset_enum_object_lookup_properties(const uasset_package* package,
                                                   const uasset_enum_object* object,
                                                   const uasset_property_lookup_key* key,
                                                   uasset_property_lookup_result** out_result,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_enum(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (package == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Package is required",
                                    GSection);
            }
            return uasset_package_lookup_export_properties(package, object->range.export_index, key,
                                                           out_result, error);
        },
        GSection, "Unexpected enum property lookup failure");
}

uasset_status uasset_enum_object_decode_property_value(const uasset_package* package,
                                                       const uasset_enum_object* object,
                                                       uint32_t property_ordinal,
                                                       uasset_property_value** out_value,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_enum(object, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (package == nullptr || out_value == nullptr ||
                property_ordinal >= object->properties.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid package, property ordinal or output", GSection);
            }
            const uasset_tagged_stream_range range = object->range;
            return uasset_package_decode_property_value(package, &range, property_ordinal,
                                                        out_value, error);
        },
        GSection, "Unexpected enum property value decode failure");
}

void uasset_enum_object_release(uasset_enum_object* object) {
    delete object;
}
