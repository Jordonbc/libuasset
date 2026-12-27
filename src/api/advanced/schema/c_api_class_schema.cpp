// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/schema/class_schema.h>

#include <cstdint>
#include <limits>
#include <memory>
#include <string>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "schema/class_schema.h"

/** Owned class schema registry handle. */
struct uasset_class_schema_registry {
    libuasset::ClassSchemaRegistry registry;
};

/** Owned decoded class layout result handle. */
struct uasset_class_object_decode {
    libuasset::ClassDecodeSnapshot snapshot;
};

namespace {

constexpr const char* GSection = "class-schema";

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

bool valid_text(const char* text) noexcept {
    return text != nullptr && text[0] != '\0';
}

uasset_status require_registry(const uasset_class_schema_registry* registry,
                               uasset_error* error) noexcept {
    if (registry == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Class schema registry is required", GSection);
    }
    return UASSET_OK;
}

uasset_status require_decode(const uasset_class_object_decode* decode,
                             uasset_error* error) noexcept {
    if (decode == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Decoded class result is required", GSection);
    }
    return UASSET_OK;
}

/** Projects one private decode summary to the public C ABI layout. */
uasset_class_object_decode_info project_info(const libuasset::ClassDecodeInfo& info) noexcept {
    uasset_class_object_decode_info result{};
    result.struct_size = static_cast<std::uint32_t>(sizeof(result));
    result.export_index = info.export_index;
    result.class_ref = info.class_ref;
    result.object_flags = info.object_flags;
    result.family = static_cast<std::uint32_t>(info.family);
    result.field_count = info.field_count;
    result.version_ue5 = info.version_ue5;
    result.min_ue5 = info.min_ue5;
    result.max_ue5 = info.max_ue5;
    result.payload_size = info.payload_size;
    result.script_offset = info.script_offset;
    result.script_size = info.script_size;
    result.native_tail_offset = info.native_tail_offset;
    result.native_tail_size = info.native_tail_size;
    result.opaque_prefix_offset = info.opaque_prefix_offset;
    result.opaque_prefix_size = info.opaque_prefix_size;
    result.opaque_tail_offset = info.opaque_tail_offset;
    result.opaque_tail_size = info.opaque_tail_size;
    for (std::size_t index = 0U; index < 4U; ++index) {
        result.lazy_guid_words[index] = info.lazy_guid_words[index];
    }
    result.has_script_block = info.has_script_block ? 1U : 0U;
    result.has_lazy_marker = info.has_lazy_marker ? 1U : 0U;
    result.has_lazy_guid = info.has_lazy_guid ? 1U : 0U;
    result.is_class_default_object = info.is_class_default_object ? 1U : 0U;
    result.allow_opaque_tail = info.allow_opaque_tail ? 1U : 0U;
    result.allow_opaque_prefix = info.allow_opaque_prefix ? 1U : 0U;
    return result;
}

/** Projects one private field record to the public C ABI layout. */
uasset_class_decoded_field_info project_field(const libuasset::ClassFieldRecord& record) noexcept {
    uasset_class_decoded_field_info info{};
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.kind = static_cast<std::uint32_t>(record.kind);
    info.field_index = record.field_index;
    info.parent_field = record.parent_field;
    info.depth = record.depth;
    info.repeat_index = record.repeat_index;
    info.package_ref = record.package_ref;
    info.offset = record.offset;
    info.size = record.size;
    info.unsigned_value = record.unsigned_value;
    info.signed_value = record.signed_value;
    info.floating_value = record.floating_value;
    info.name_ref = {record.name_ref.index, record.name_ref.number};
    info.bool_value = record.bool_value ? 1U : 0U;
    info.has_name_ref = record.has_name_ref ? 1U : 0U;
    info.has_package_ref = record.has_package_ref ? 1U : 0U;
    info.has_string = record.has_string ? 1U : 0U;
    return info;
}

} // namespace

uasset_class_schema_registry* uasset_class_schema_registry_create(uasset_error* error) {
    try {
        if (error != nullptr) {
            uasset_error_clear(error);
        }
        return new uasset_class_schema_registry();
    } catch (const std::bad_alloc&) {
        tagged_error(error, UASSET_ERROR_INTERNAL, "Allocation failed", GSection);
        return nullptr;
    } catch (...) {
        tagged_error(error, UASSET_ERROR_INTERNAL, "Unexpected registry creation failure",
                     GSection);
        return nullptr;
    }
}

uasset_status uasset_class_schema_registry_register_layout(uasset_class_schema_registry* registry,
                                                           const char* layout_name,
                                                           const uasset_class_layout_field* fields,
                                                           uint32_t field_count,
                                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_registry(registry, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (!valid_text(layout_name) || (field_count != 0U && fields == nullptr) ||
                field_count > libuasset::GClassMaxLayoutFields) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid layout name, fields or field count", GSection);
            }
            const std::string name(layout_name);
            if (name.size() > libuasset::GClassMaxLayoutNameBytes ||
                registry->registry.find_layout(name) != nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Layout name is too long or already registered", GSection);
            }
            libuasset::ClassLayoutSpec spec;
            spec.name = name;
            spec.fields.reserve(field_count);
            for (std::uint32_t index = 0U; index < field_count; ++index) {
                const uasset_class_layout_field& field = fields[index];
                const std::uint32_t kind_value = field.kind;
                if (kind_value < static_cast<std::uint32_t>(UASSET_CLASS_FIELD_UINT8) ||
                    kind_value > static_cast<std::uint32_t>(UASSET_CLASS_FIELD_NESTED_LAYOUT)) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Invalid class layout field kind", GSection);
                }
                if (field.repeat_count == 0U ||
                    field.repeat_count > libuasset::GClassMaxRepeatCount) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Invalid class layout repeat count", GSection);
                }
                libuasset::ClassFieldSpec field_spec;
                field_spec.kind = static_cast<libuasset::ClassFieldKind>(kind_value);
                field_spec.repeat_count = field.repeat_count;
                if (field_spec.kind == libuasset::ClassFieldKind::tagged_stream_boundary) {
                    if (field.repeat_count != 1U) {
                        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                            "Tagged stream boundary cannot repeat", GSection);
                    }
                } else {
                    if (!valid_text(field.name)) {
                        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                            "Class layout field name is required", GSection);
                    }
                    field_spec.name = field.name;
                }
                if (field_spec.kind == libuasset::ClassFieldKind::nested_layout) {
                    if (!valid_text(field.nested_layout_name)) {
                        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                            "Nested layout name is required", GSection);
                    }
                    field_spec.nested_layout_name = field.nested_layout_name;
                }
                spec.fields.push_back(std::move(field_spec));
            }
            registry->registry.layouts.push_back(std::move(spec));
            return UASSET_OK;
        },
        GSection, "Unexpected class layout registration failure");
}

uasset_status
uasset_class_schema_registry_register_class(uasset_class_schema_registry* registry,
                                            const uasset_class_layout_registration* registration,
                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_registry(registry, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (registration == nullptr || registration->struct_size != sizeof(*registration) ||
                !valid_text(registration->class_path) || !valid_text(registration->layout_name)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid class layout registration", GSection);
            }
            if ((registration->min_ue5 > 0 && registration->max_ue5 > 0 &&
                 registration->min_ue5 > registration->max_ue5)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Class layout version range is inverted", GSection);
            }
            const std::string class_path(registration->class_path);
            const std::string layout_name(registration->layout_name);
            if (registry->registry.find_layout(layout_name) == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Class registration references an unknown layout", GSection);
            }
            const std::int32_t lower = registration->min_ue5 > 0
                                           ? registration->min_ue5
                                           : std::numeric_limits<std::int32_t>::min();
            const std::int32_t upper = registration->max_ue5 > 0
                                           ? registration->max_ue5
                                           : std::numeric_limits<std::int32_t>::max();
            for (const libuasset::ClassRegistrationSpec& existing : registry->registry.classes) {
                if (existing.class_path != class_path) {
                    continue;
                }
                const std::int32_t existing_lower = existing.min_ue5 > 0
                                                        ? existing.min_ue5
                                                        : std::numeric_limits<std::int32_t>::min();
                const std::int32_t existing_upper = existing.max_ue5 > 0
                                                        ? existing.max_ue5
                                                        : std::numeric_limits<std::int32_t>::max();
                if (lower <= existing_upper && existing_lower <= upper) {
                    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                        "Class layout version ranges overlap", GSection);
                }
            }
            libuasset::ClassRegistrationSpec spec;
            spec.class_path = class_path;
            spec.layout_name = layout_name;
            spec.min_ue5 = registration->min_ue5;
            spec.max_ue5 = registration->max_ue5;
            spec.allow_opaque_prefix = registration->allow_opaque_prefix != 0U;
            spec.allow_opaque_tail = registration->allow_opaque_tail != 0U;
            registry->registry.classes.push_back(std::move(spec));
            return UASSET_OK;
        },
        GSection, "Unexpected class registration failure");
}

void uasset_class_schema_registry_release(uasset_class_schema_registry* registry) {
    delete registry;
}

uasset_status uasset_package_decode_class_layout(const uasset_package* package,
                                                 const uasset_class_schema_registry* registry,
                                                 uint32_t export_index,
                                                 uasset_class_object_decode** out_decode,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || registry == nullptr || out_decode == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, registry and output are required", GSection);
            }
            libuasset::ValueResult<libuasset::ClassDecodeSnapshot> decoded =
                libuasset::decode_class_layout(package->package, registry->registry, export_index);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_class_object_decode> result =
                std::make_unique<uasset_class_object_decode>();
            result->snapshot = std::move(*decoded);
            *out_decode = result.release();
            return UASSET_OK;
        },
        GSection, "Unexpected class layout decode failure");
}

uasset_status uasset_class_object_decode_get_info(const uasset_class_object_decode* decode,
                                                  uasset_class_object_decode_info* out_info,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_decode(decode, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out_info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Info output is required",
                                    GSection);
            }
            *out_info = project_info(decode->snapshot.info);
            return UASSET_OK;
        },
        GSection, "Unexpected decoded class info read failure");
}

uasset_status uasset_class_object_decode_get_class_path(const uasset_class_object_decode* decode,
                                                        uasset_string* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_decode(decode, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "String output is required", GSection);
            }
            return make_uasset_string(decode->snapshot.class_path, out, error);
        },
        GSection, "Unexpected class path conversion failure");
}

uasset_status uasset_class_object_decode_get_layout_name(const uasset_class_object_decode* decode,
                                                         uasset_string* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_decode(decode, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "String output is required", GSection);
            }
            return make_uasset_string(decode->snapshot.layout_name, out, error);
        },
        GSection, "Unexpected layout name conversion failure");
}

uint32_t uasset_class_object_decode_field_count(const uasset_class_object_decode* decode) {
    return decode == nullptr ? 0U : static_cast<uint32_t>(decode->snapshot.fields.size());
}

uasset_status uasset_class_object_decode_get_field(const uasset_class_object_decode* decode,
                                                   uint32_t field_ordinal,
                                                   uasset_class_decoded_field_info* out,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_decode(decode, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr || field_ordinal >= decode->snapshot.fields.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid decoded field ordinal or output", GSection);
            }
            *out = project_field(decode->snapshot.fields[field_ordinal]);
            return UASSET_OK;
        },
        GSection, "Unexpected decoded class field read failure");
}

uasset_status uasset_class_object_decode_get_field_name(const uasset_class_object_decode* decode,
                                                        uint32_t field_ordinal, uasset_string* out,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_decode(decode, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr || field_ordinal >= decode->snapshot.fields.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid field ordinal or string output", GSection);
            }
            return make_uasset_string(decode->snapshot.fields[field_ordinal].name, out, error);
        },
        GSection, "Unexpected field name conversion failure");
}

uasset_status uasset_class_object_decode_get_field_string(const uasset_class_object_decode* decode,
                                                          uint32_t field_ordinal,
                                                          uasset_string* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const uasset_status required = require_decode(decode, error);
            if (required != UASSET_OK) {
                return required;
            }
            if (out == nullptr || field_ordinal >= decode->snapshot.fields.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Invalid field ordinal or string output", GSection);
            }
            const libuasset::ClassFieldRecord& record = decode->snapshot.fields[field_ordinal];
            if (!record.has_string) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Field is not a decoded FString", GSection);
            }
            return make_uasset_string(record.string_value, out, error);
        },
        GSection, "Unexpected field string conversion failure");
}

void uasset_class_object_decode_release(uasset_class_object_decode* decode) {
    delete decode;
}
