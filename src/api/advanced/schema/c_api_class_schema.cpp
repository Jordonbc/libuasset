#include <libuasset/advanced/schema/class_schema.h>

#include <cstdint>
#include <limits>
#include <memory>
#include <string>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "schema/class_schema.h"

/** Owned class schema registry handle. */
struct lu_class_schema_registry {
    libuasset::ClassSchemaRegistry registry;
};

/** Owned decoded class layout result handle. */
struct lu_class_object_decode {
    libuasset::ClassDecodeSnapshot snapshot;
};

namespace {

constexpr const char* GSection = "class-schema";

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

bool valid_text(const char* text) noexcept {
    return text != nullptr && text[0] != '\0';
}

lu_status require_registry(const lu_class_schema_registry* registry, lu_error* error) noexcept {
    if (registry == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Class schema registry is required",
                            GSection);
    }
    return LU_OK;
}

lu_status require_decode(const lu_class_object_decode* decode, lu_error* error) noexcept {
    if (decode == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Decoded class result is required",
                            GSection);
    }
    return LU_OK;
}

} // namespace

lu_class_schema_registry* lu_class_schema_registry_create(lu_error* error) {
    try {
        if (error != nullptr) {
            lu_error_clear(error);
        }
        return new lu_class_schema_registry();
    } catch (const std::bad_alloc&) {
        tagged_error(error, LU_ERROR_INTERNAL, "Allocation failed", GSection);
        return nullptr;
    } catch (...) {
        tagged_error(error, LU_ERROR_INTERNAL, "Unexpected registry creation failure", GSection);
        return nullptr;
    }
}

lu_status lu_class_schema_registry_register_layout(lu_class_schema_registry* registry,
                                                   const char* layout_name,
                                                   const lu_class_layout_field* fields,
                                                   uint32_t field_count, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_registry(registry, error);
            if (required != LU_OK) {
                return required;
            }
            if (!valid_text(layout_name) || (field_count != 0U && fields == nullptr) ||
                field_count > libuasset::GClassMaxLayoutFields) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid layout name, fields or field count", GSection);
            }
            const std::string name(layout_name);
            if (name.size() > libuasset::GClassMaxLayoutNameBytes ||
                registry->registry.find_layout(name) != nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Layout name is too long or already registered", GSection);
            }
            libuasset::ClassLayoutSpec spec;
            spec.name = name;
            spec.fields.reserve(field_count);
            for (std::uint32_t index = 0U; index < field_count; ++index) {
                const lu_class_layout_field& field = fields[index];
                const std::uint32_t kind_value = field.kind;
                if (kind_value < static_cast<std::uint32_t>(LU_CLASS_FIELD_UINT8) ||
                    kind_value > static_cast<std::uint32_t>(LU_CLASS_FIELD_NESTED_LAYOUT)) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                        "Invalid class layout field kind", GSection);
                }
                if (field.repeat_count == 0U ||
                    field.repeat_count > libuasset::GClassMaxRepeatCount) {
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                        "Invalid class layout repeat count", GSection);
                }
                libuasset::ClassFieldSpec field_spec;
                field_spec.kind = static_cast<lu_class_field_kind>(kind_value);
                field_spec.repeat_count = field.repeat_count;
                if (field_spec.kind == LU_CLASS_FIELD_TAGGED_STREAM_BOUNDARY) {
                    if (field.repeat_count != 1U) {
                        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                            "Tagged stream boundary cannot repeat", GSection);
                    }
                } else {
                    if (!valid_text(field.name)) {
                        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                            "Class layout field name is required", GSection);
                    }
                    field_spec.name = field.name;
                }
                if (field_spec.kind == LU_CLASS_FIELD_NESTED_LAYOUT) {
                    if (!valid_text(field.nested_layout_name)) {
                        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                            "Nested layout name is required", GSection);
                    }
                    field_spec.nested_layout_name = field.nested_layout_name;
                }
                spec.fields.push_back(std::move(field_spec));
            }
            registry->registry.layouts.push_back(std::move(spec));
            return LU_OK;
        },
        GSection, "Unexpected class layout registration failure");
}

lu_status lu_class_schema_registry_register_class(lu_class_schema_registry* registry,
                                                  const lu_class_layout_registration* registration,
                                                  lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_registry(registry, error);
            if (required != LU_OK) {
                return required;
            }
            if (registration == nullptr || registration->struct_size != sizeof(*registration) ||
                !valid_text(registration->class_path) || !valid_text(registration->layout_name)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid class layout registration", GSection);
            }
            if ((registration->min_ue5 > 0 && registration->max_ue5 > 0 &&
                 registration->min_ue5 > registration->max_ue5)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Class layout version range is inverted", GSection);
            }
            const std::string class_path(registration->class_path);
            const std::string layout_name(registration->layout_name);
            if (registry->registry.find_layout(layout_name) == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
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
                    return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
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
            return LU_OK;
        },
        GSection, "Unexpected class registration failure");
}

void lu_class_schema_registry_release(lu_class_schema_registry* registry) {
    delete registry;
}

lu_status lu_package_decode_class_layout(const lu_package* package,
                                         const lu_class_schema_registry* registry,
                                         uint32_t export_index, lu_class_object_decode** out_decode,
                                         lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || registry == nullptr || out_decode == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, registry and output are required", GSection);
            }
            libuasset::ValueResult<libuasset::ClassDecodeSnapshot> decoded =
                libuasset::decode_class_layout(package->package, registry->registry, export_index);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<lu_class_object_decode> result =
                std::make_unique<lu_class_object_decode>();
            result->snapshot = std::move(*decoded);
            *out_decode = result.release();
            return LU_OK;
        },
        GSection, "Unexpected class layout decode failure");
}

lu_status lu_class_object_decode_get_info(const lu_class_object_decode* decode,
                                          lu_class_object_decode_info* out_info, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_decode(decode, error);
            if (required != LU_OK) {
                return required;
            }
            if (out_info == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Info output is required",
                                    GSection);
            }
            *out_info = decode->snapshot.info;
            out_info->struct_size = sizeof(*out_info);
            return LU_OK;
        },
        GSection, "Unexpected decoded class info read failure");
}

lu_status lu_class_object_decode_get_class_path(const lu_class_object_decode* decode,
                                                lu_string* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_decode(decode, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "String output is required",
                                    GSection);
            }
            return make_lu_string(decode->snapshot.class_path, out, error);
        },
        GSection, "Unexpected class path conversion failure");
}

lu_status lu_class_object_decode_get_layout_name(const lu_class_object_decode* decode,
                                                 lu_string* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_decode(decode, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "String output is required",
                                    GSection);
            }
            return make_lu_string(decode->snapshot.layout_name, out, error);
        },
        GSection, "Unexpected layout name conversion failure");
}

uint32_t lu_class_object_decode_field_count(const lu_class_object_decode* decode) {
    return decode == nullptr ? 0U : static_cast<uint32_t>(decode->snapshot.fields.size());
}

lu_status lu_class_object_decode_get_field(const lu_class_object_decode* decode,
                                           uint32_t field_ordinal, lu_class_decoded_field_info* out,
                                           lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_decode(decode, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr || field_ordinal >= decode->snapshot.fields.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid decoded field ordinal or output", GSection);
            }
            *out = decode->snapshot.fields[field_ordinal];
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GSection, "Unexpected decoded class field read failure");
}

lu_status lu_class_object_decode_get_field_name(const lu_class_object_decode* decode,
                                                uint32_t field_ordinal, lu_string* out,
                                                lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_decode(decode, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr || field_ordinal >= decode->snapshot.field_names.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid field ordinal or string output", GSection);
            }
            return make_lu_string(decode->snapshot.field_names[field_ordinal], out, error);
        },
        GSection, "Unexpected field name conversion failure");
}

lu_status lu_class_object_decode_get_field_string(const lu_class_object_decode* decode,
                                                  uint32_t field_ordinal, lu_string* out,
                                                  lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const lu_status required = require_decode(decode, error);
            if (required != LU_OK) {
                return required;
            }
            if (out == nullptr || field_ordinal >= decode->snapshot.fields.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid field ordinal or string output", GSection);
            }
            if (decode->snapshot.fields[field_ordinal].has_string == 0U) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Field is not a decoded FString", GSection);
            }
            return make_lu_string(decode->snapshot.field_strings[field_ordinal], out, error);
        },
        GSection, "Unexpected field string conversion failure");
}

void lu_class_object_decode_release(lu_class_object_decode* decode) {
    delete decode;
}
