// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_objects.h>

#include <cstdlib>
#include <cstring>
#include <new>
#include <optional>
#include <span>
#include <string>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_format_resolve.h"
#include "api/advanced/blueprint/c_api_blueprint_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_decode.h"
#include "blueprint/blueprint_objects_decode.h"
#include "blueprint/blueprint_objects_editor_tags.h"
#include "blueprint/blueprint_value_node.h"
#include "property/object_property_frame.h"

namespace {

using libuasset::BlueprintFormat;
using libuasset::ValueResult;
using libuasset::blueprint_objects::DecodedObject;
using libuasset::blueprint_reflected::ReflectedField;
using libuasset::blueprint_reflected::ReflectedObject;
using libuasset::blueprint_reflected::ReflectedTag;
using libuasset::blueprint_reflected::ReflectedTagState;
using libuasset::c_api_blueprint_detail::copy_string;
using libuasset::c_api_blueprint_detail::decoded_array_count;
using libuasset::c_api_blueprint_detail::decoded_document;
using libuasset::c_api_blueprint_detail::fail;
using libuasset::c_api_blueprint_detail::store_guid_bytes;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "blueprint";

/** Resolves a public field id, returning nullopt when unknown or out of range. */
std::optional<ReflectedField> resolve_public_field(uint32_t field_id) {
    return libuasset::c_api_blueprint_detail::field_from_public(field_id);
}

/** Copies one optional scalar reference field. */
std::int32_t optional_ref(const DecodedObject& object, ReflectedField field, bool& present) {
    return libuasset::c_api_blueprint_detail::optional_ref(
        libuasset::blueprint_reflected::find_tag(object.reflected, field), present);
}

/** Copies one optional scalar integer value. */
template <typename T>
T optional_int(const DecodedObject& object, ReflectedField field, bool& present,
               bool unsigned_read) {
    const ReflectedTag* record = libuasset::blueprint_reflected::find_tag(object.reflected, field);
    if (unsigned_read) {
        return static_cast<T>(libuasset::c_api_blueprint_detail::optional_u64(record, present));
    }
    return static_cast<T>(libuasset::c_api_blueprint_detail::optional_i64(record, present));
}

/** Copies one optional boolean value. */
bool optional_bool(const DecodedObject& object, ReflectedField field, bool& present) {
    return libuasset::c_api_blueprint_detail::optional_bool(
        libuasset::blueprint_reflected::find_tag(object.reflected, field), present);
}

/** Copies one optional GUID field. */
libuasset::Guid optional_guid(const DecodedObject& object, ReflectedField field, bool& present) {
    return libuasset::c_api_blueprint_detail::optional_guid(
        libuasset::blueprint_reflected::find_tag(object.reflected, field), present);
}

/** Validates and converts the public gate context. */
uasset_status parse_context(const uasset_blueprint_object_context* context,
                            libuasset::blueprint_objects::ObjectGateContext& out,
                            uasset_error* error) {
    out = {};
    if (context == nullptr) {
        return UASSET_OK;
    }
    const std::uint32_t minimum_size =
        static_cast<std::uint32_t>(sizeof(uasset_blueprint_object_context));
    if (context->struct_size != 0U && context->struct_size < minimum_size) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "uasset_blueprint_object_context struct_size is too small");
    }
    if (context->legacy_regenerating_on_load > 1U || context->sparse_class_data_serializable > 1U ||
        context->sparse_class_data_skipped > 1U ||
        context->sparse_class_data_struct_unavailable > 1U ||
        context->user_defined_struct_status_up_to_date > 1U ||
        context->user_defined_struct_cdo_or_duplicate > 1U ||
        context->sparse_class_data_cooked > 1U ||
        context->sparse_class_data_overrides_archetype > 1U || context->reserved[0] != 0U ||
        context->reserved[1] != 0U || context->reserved[2] != 0U) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "uasset_blueprint_object_context flags must be 0 or 1 with zero reserved");
    }
    out.legacy_regenerating_on_load = context->legacy_regenerating_on_load != 0U;
    out.sparse_class_data_serializable = context->sparse_class_data_serializable != 0U;
    out.sparse_class_data_cooked = context->sparse_class_data_cooked != 0U;
    out.sparse_class_data_skipped = context->sparse_class_data_skipped != 0U;
    out.sparse_class_data_overrides_archetype =
        context->sparse_class_data_overrides_archetype != 0U;
    out.sparse_class_data_struct_unavailable = context->sparse_class_data_struct_unavailable != 0U;
    out.user_defined_struct_status_up_to_date =
        context->user_defined_struct_status_up_to_date != 0U;
    out.user_defined_struct_cdo_or_duplicate = context->user_defined_struct_cdo_or_duplicate != 0U;
    return UASSET_OK;
}

/** Fills public tag metadata for a stored record. */
uasset_status fill_tag_info(const DecodedObject& object, const ReflectedTag& record,
                            uasset_blueprint_tag_info& target, uasset_error* error) {
    target = {};
    target.struct_size = static_cast<std::uint32_t>(sizeof(target));
    target.matched_field = libuasset::c_api_blueprint_detail::field_to_public(record.field);
    target.decode_state = libuasset::c_api_blueprint_detail::tag_state_to_public(record.state);
    target.name.index = record.tag.name.index;
    target.name.number = record.tag.name.number;
    target.root_type.index = record.tag.legacy_type.index;
    target.root_type.number = record.tag.legacy_type.number;
    target.array_index = record.tag.array_index;
    target.has_array_index = record.tag.has_array_index ? 1U : 0U;
    target.has_property_guid = record.tag.has_property_guid ? 1U : 0U;
    store_guid_bytes(record.tag.property_guid, target.property_guid);
    target.has_guid_mapped_name = record.has_guid_mapped_name ? 1U : 0U;
    target.guid_redirected = record.guid_redirected ? 1U : 0U;
    target.has_value_bytes = record.has_value_bytes ? 1U : 0U;
    target.skipped_serialize = record.skipped_serialize ? 1U : 0U;
    target.modern = record.modern ? 1U : 0U;
    target.flags = record.tag.flags;
    target.tag_offset = object.reflected.frame.stream_offset + record.tag.tag_offset;
    target.tag_size = record.tag.tag_size;
    target.value_offset = object.reflected.frame.stream_offset + record.tag.value_offset;
    target.value_size = record.tag.value_size;
    const std::string* strings[4] = {&record.stored_name, &record.effective_name,
                                     &record.root_type_name, &record.type_tree_text};
    uasset_string* outputs[4] = {&target.property_name, &target.effective_name,
                                 &target.root_type_name, &target.type_tree_text};
    for (std::size_t index = 0; index < 4U; ++index) {
        const uasset_status status = copy_string(*strings[index], outputs[index], error);
        if (status != UASSET_OK) {
            uasset_blueprint_tag_info_release(&target);
            return status;
        }
    }
    if (record.has_guid_mapped_name) {
        const uasset_status status =
            copy_string(record.guid_mapped_name, &target.guid_mapped_name, error);
        if (status != UASSET_OK) {
            uasset_blueprint_tag_info_release(&target);
            return status;
        }
    }
    return UASSET_OK;
}

} // namespace

uasset_status uasset_blueprint_decode_object(uasset_package* package, uint32_t export_index,
                                             const uasset_blueprint_format* format,
                                             const uasset_blueprint_object_context* context,
                                             uasset_blueprint_object** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format and output are required");
            }
            ValueResult<BlueprintFormat> parsed_format =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed_format) {
                return set_error(error, parsed_format.error());
            }
            libuasset::blueprint_objects::ObjectGateContext gate_context;
            const uasset_status context_status = parse_context(context, gate_context, error);
            if (context_status != UASSET_OK) {
                return context_status;
            }
            const ValueResult<libuasset::blueprint_reflected::ReflectedFrame> frame =
                libuasset::c_api_blueprint_detail::read_reflected_frame(package->package,
                                                                        export_index);
            if (!frame) {
                return set_error(error, frame.error());
            }
            ValueResult<DecodedObject> decoded =
                libuasset::blueprint_objects::decode_blueprint_object(
                    package->package, export_index, *frame, *parsed_format, gate_context);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            try {
                uasset_blueprint_object* result = new uasset_blueprint_object();
                result->data = std::move(*decoded);
                *out = result;
                return UASSET_OK;
            } catch (const std::bad_alloc&) {
                return fail(error, UASSET_ERROR_INTERNAL,
                            "Failed to allocate Blueprint object snapshot");
            }
        },
        GSection, "Unexpected Blueprint object decode failure");
}

uasset_status uasset_blueprint_decode_object_auto(uasset_package* package, uint32_t export_index,
                                                  const uasset_blueprint_format* format_or_null,
                                                  const uasset_blueprint_object_context* context,
                                                  uasset_blueprint_object** out,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            uasset_blueprint_format resolved{};
            const uasset_status format_status =
                libuasset::c_api_blueprint_detail::resolve_public_blueprint_format(
                    *package, format_or_null, resolved, error);
            if (format_status != UASSET_OK) {
                return format_status;
            }
            return uasset_blueprint_decode_object(package, export_index, &resolved, context, out,
                                                  error);
        },
        GSection, "Unexpected Blueprint object auto decode failure");
}

uasset_status uasset_blueprint_object_get_info(const uasset_blueprint_object* object,
                                               uasset_blueprint_object_info* out,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            const DecodedObject& decoded = object->data;
            const ReflectedObject& reflected = decoded.reflected;
            const libuasset::blueprint_reflected::ReflectedFrame& frame = reflected.frame;
            uasset_blueprint_object_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.kind = reflected.kind;
            info.export_index = reflected.export_index;
            info.tag_count = static_cast<std::uint32_t>(reflected.tags.size());
            for (const ReflectedTag& tag : reflected.tags) {
                if (tag.field == ReflectedField::unknown) {
                    ++info.unknown_field_count;
                }
                if (tag.state == ReflectedTagState::opaque_unsupported) {
                    ++info.opaque_value_count;
                }
            }
            info.variable_count = static_cast<std::uint32_t>(decoded.new_variables.entries.size());
            info.generated_variable_count =
                static_cast<std::uint32_t>(decoded.generated_variables.entries.size());
            info.property_guid_count = static_cast<std::uint32_t>(reflected.property_guids.size());
            info.cooked_property_guid_count =
                static_cast<std::uint32_t>(reflected.cooked_property_guids.size());
            info.stream_offset = frame.stream_offset;
            info.stream_length = frame.stream_length;
            info.native_tail_offset = frame.native_tail_offset;
            const std::uint64_t trailing_consumed =
                decoded.native_tail_consumed <= reflected.trailing_bytes.size()
                    ? decoded.native_tail_consumed
                    : reflected.trailing_bytes.size();
            const std::uint64_t remaining_trailing =
                reflected.trailing_bytes.size() - trailing_consumed;
            info.legacy_tail_consumed = decoded.native_tail_consumed;
            info.trailing_offset = frame.native_tail_offset + trailing_consumed;
            info.trailing_size = remaining_trailing;
            for (std::size_t index = 0; index < 4U; ++index) {
                info.lazy_guid_words[index] = frame.lazy_guid_words[index];
            }
            info.has_lazy_guid_marker = frame.has_lazy_guid_marker;
            info.has_lazy_guid = frame.has_lazy_guid;
            info.is_class_default_object = frame.is_class_default_object;
            info.has_trailing_bytes = remaining_trailing != 0U ? 1U : 0U;
            info.has_sparse_class_data_trailing =
                ((reflected.kind ==
                      libuasset::blueprint_reflected::object_kind::blueprint_generated_class ||
                  reflected.kind ==
                      libuasset::blueprint_reflected::object_kind::anim_bp_generated_class ||
                  reflected.kind ==
                      libuasset::blueprint_reflected::object_kind::widget_bp_generated_class) &&
                 frame.is_class_default_object != 0U &&
                 (decoded.has_sparse_class_struct_ref || decoded.has_sparse_class_data ||
                  decoded.sparse_class_data_skipped || remaining_trailing != 0U))
                    ? 1U
                    : 0U;
            info.has_legacy_discarded_bool = decoded.has_legacy_discarded_bool ? 1U : 0U;
            info.legacy_discarded_bool = decoded.legacy_discarded_bool ? 1U : 0U;
            info.has_legacy_skeleton_generated_class = decoded.has_legacy_skeleton ? 1U : 0U;
            info.legacy_skeleton_generated_class_ref = decoded.legacy_skeleton_ref;
            info.has_legacy_generated_class = decoded.has_legacy_generated ? 1U : 0U;
            info.legacy_generated_class_ref = decoded.legacy_generated_ref;
            info.has_sparse_class_struct_ref = decoded.has_sparse_class_struct_ref ? 1U : 0U;
            info.sparse_class_struct_ref = decoded.sparse_class_struct_ref;
            info.has_sparse_class_data = decoded.has_sparse_class_data ? 1U : 0U;
            info.sparse_class_data_skipped = decoded.sparse_class_data_skipped ? 1U : 0U;
            info.sparse_class_data_struct_unavailable =
                decoded.sparse_class_data_struct_unavailable ? 1U : 0U;
            info.sparse_class_data_offset = decoded.sparse_class_data_offset;
            info.sparse_class_data_size = decoded.sparse_class_data_size;
            if (decoded.has_sparse_class_data) {
                info.sparse_class_data_state = UASSET_BLUEPRINT_SPARSE_DATA_PRESENT_OPAQUE;
            } else if (decoded.sparse_class_data_struct_unavailable) {
                info.sparse_class_data_state = UASSET_BLUEPRINT_SPARSE_DATA_STRUCT_UNAVAILABLE;
            } else if (decoded.sparse_class_data_skipped) {
                info.sparse_class_data_state = UASSET_BLUEPRINT_SPARSE_DATA_SKIPPED;
            } else {
                info.sparse_class_data_state = UASSET_BLUEPRINT_SPARSE_DATA_ABSENT;
            }
            info.has_user_struct_data = decoded.has_user_struct_data ? 1U : 0U;
            info.user_struct_data_gate_satisfied =
                decoded.user_struct_data_gate_satisfied ? 1U : 0U;
            info.user_struct_data_skipped = decoded.user_struct_data_skipped ? 1U : 0U;
            info.user_struct_data_decoded = decoded.user_struct_data_decoded ? 1U : 0U;
            info.user_struct_data_offset = decoded.user_struct_data_offset;
            info.user_struct_data_size = decoded.user_struct_data_size;
            info.has_property_guids_map =
                libuasset::blueprint_reflected::find_tag(decoded.reflected,
                                                         ReflectedField::property_guids) != nullptr
                    ? 1U
                    : 0U;
            info.has_cooked_property_guids_map =
                libuasset::blueprint_reflected::find_tag(
                    decoded.reflected, ReflectedField::cooked_property_guids) != nullptr
                    ? 1U
                    : 0U;

            bool present = false;
            const libuasset::Guid blueprint_guid =
                optional_guid(decoded, ReflectedField::blueprint_guid, present);
            info.has_blueprint_guid = present ? 1U : 0U;
            if (present) {
                store_guid_bytes(blueprint_guid, info.blueprint_guid);
                const bool is_zero = blueprint_guid.a == 0U && blueprint_guid.b == 0U &&
                                     blueprint_guid.c == 0U && blueprint_guid.d == 0U;
                info.blueprint_guid_is_zero = is_zero ? 1U : 0U;
                info.blueprint_guid_is_valid = is_zero ? 0U : 1U;
                info.blueprint_guid_fill_unavailable = is_zero ? 1U : 0U;
            }
            info.parent_class_ref = optional_ref(decoded, ReflectedField::parent_class, present);
            info.has_parent_class = present ? 1U : 0U;
            info.generated_class_ref =
                optional_ref(decoded, ReflectedField::generated_class, present);
            info.has_generated_class = present ? 1U : 0U;
            info.skeleton_generated_class_ref =
                optional_ref(decoded, ReflectedField::skeleton_generated_class, present);
            info.has_skeleton_generated_class = present ? 1U : 0U;
            info.simple_construction_script_ref =
                optional_ref(decoded, ReflectedField::simple_construction_script, present);
            info.has_simple_construction_script = present ? 1U : 0U;
            info.inheritable_component_handler_ref =
                optional_ref(decoded, ReflectedField::inheritable_component_handler, present);
            info.has_inheritable_component_handler = present ? 1U : 0U;
            info.target_skeleton_ref =
                optional_ref(decoded, ReflectedField::target_skeleton, present);
            info.has_target_skeleton = present ? 1U : 0U;
            info.widget_tree_ref = optional_ref(decoded, ReflectedField::widget_tree, present);
            info.has_widget_tree = present ? 1U : 0U;
            info.widget_generated_class_ref =
                optional_ref(decoded, ReflectedField::widget_generated_class, present);
            info.has_widget_generated_class = present ? 1U : 0U;
            info.editor_data_ref = optional_ref(decoded, ReflectedField::editor_data, present);
            info.has_editor_data = present ? 1U : 0U;

            info.blueprint_system_version = optional_int<std::int32_t>(
                decoded, ReflectedField::blueprint_system_version, present, false);
            info.has_blueprint_system_version = present ? 1U : 0U;
            info.num_replicated_properties = optional_int<std::int32_t>(
                decoded, ReflectedField::num_replicated_properties, present, false);
            info.has_num_replicated_properties = present ? 1U : 0U;
            info.blueprint_type =
                optional_int<std::uint8_t>(decoded, ReflectedField::blueprint_type, present, true);
            info.has_blueprint_type = present ? 1U : 0U;
            info.compile_mode =
                optional_int<std::uint8_t>(decoded, ReflectedField::compile_mode, present, true);
            info.has_compile_mode = present ? 1U : 0U;
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint object info failure");
}

uasset_status uasset_blueprint_object_get_class_path(const uasset_blueprint_object* object,
                                                     uasset_string* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            uasset_string result{};
            const uasset_status status =
                copy_string(object->data.reflected.class_path, &result, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint class path failure");
}

uint32_t uasset_blueprint_object_tag_count(const uasset_blueprint_object* object) {
    if (object == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(object->data.reflected.tags.size());
}

uasset_status uasset_blueprint_object_get_tag(const uasset_blueprint_object* object, uint32_t index,
                                              uasset_blueprint_tag_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out == nullptr ||
                static_cast<std::size_t>(index) >= object->data.reflected.tags.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object, tag index or output is invalid");
            }
            uasset_blueprint_tag_info result{};
            const uasset_status status =
                fill_tag_info(object->data, object->data.reflected.tags[index], result, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint tag info failure");
}

void uasset_blueprint_tag_info_release(uasset_blueprint_tag_info* value) {
    if (value == nullptr) {
        return;
    }
    uasset_string_release(&value->property_name);
    uasset_string_release(&value->effective_name);
    uasset_string_release(&value->root_type_name);
    uasset_string_release(&value->type_tree_text);
    uasset_string_release(&value->guid_mapped_name);
    std::memset(value, 0, sizeof(*value));
}

uasset_status uasset_blueprint_object_get_tag_raw(const uasset_blueprint_object* object,
                                                  uint32_t index, const uint8_t** out_data,
                                                  size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_data == nullptr || out_size == nullptr ||
                static_cast<std::size_t>(index) >= object->data.reflected.tags.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object, tag index or output is invalid");
            }
            const ReflectedTag& tag = object->data.reflected.tags[index];
            const std::uint64_t end = tag.tag.value_offset + tag.tag.value_size;
            const std::vector<std::uint8_t>& stream = object->data.reflected.stream_bytes;
            if (tag.tag.tag_offset > stream.size() || end > stream.size() ||
                tag.tag.tag_offset > end) {
                return fail(error, UASSET_ERROR_INTERNAL, "Stored tag raw extent is invalid");
            }
            *out_data = stream.data() + static_cast<std::size_t>(tag.tag.tag_offset);
            *out_size = static_cast<size_t>(end - tag.tag.tag_offset);
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint object tag raw failure");
}

uasset_status uasset_blueprint_object_get_trailing_bytes(const uasset_blueprint_object* object,
                                                         const uint8_t** out_data, size_t* out_size,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            const std::vector<std::uint8_t>& trailing = object->data.reflected.trailing_bytes;
            const std::uint64_t consumed = object->data.native_tail_consumed;
            if (consumed > trailing.size()) {
                return fail(error, UASSET_ERROR_INTERNAL,
                            "Consumed native tail exceeds trailing bytes");
            }
            const std::size_t start = static_cast<std::size_t>(consumed);
            *out_data =
                trailing.empty() || start == trailing.size() ? nullptr : trailing.data() + start;
            *out_size = trailing.size() - start;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint object trailing bytes failure");
}

uasset_status
uasset_blueprint_object_get_sparse_class_data_bytes(const uasset_blueprint_object* object,
                                                    const uint8_t** out_data, size_t* out_size,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            *out_data = nullptr;
            *out_size = 0U;
            if (!object->data.has_sparse_class_data) {
                return UASSET_OK;
            }
            const std::uint64_t base = object->data.reflected.frame.native_tail_offset;
            const std::uint64_t offset = object->data.sparse_class_data_offset;
            const std::uint64_t size = object->data.sparse_class_data_size;
            const std::vector<std::uint8_t>& trailing = object->data.reflected.trailing_bytes;
            if (offset < base || offset - base > trailing.size() ||
                size > trailing.size() - (offset - base)) {
                return fail(error, UASSET_ERROR_INTERNAL, "Stored sparse data range is invalid");
            }
            *out_data = trailing.data() + static_cast<std::size_t>(offset - base);
            *out_size = static_cast<size_t>(size);
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint sparse class data failure");
}

uasset_status
uasset_blueprint_object_get_user_struct_data_value(const uasset_blueprint_object* object,
                                                   const uint8_t** out_data, size_t* out_size,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            *out_data = nullptr;
            *out_size = 0U;
            if (!object->data.has_user_struct_data) {
                return UASSET_OK;
            }
            const std::uint64_t base = object->data.reflected.frame.stream_offset;
            const std::uint64_t offset = object->data.user_struct_data_offset;
            const std::uint64_t size = object->data.user_struct_data_size;
            const std::vector<std::uint8_t>& stream = object->data.reflected.stream_bytes;
            if (offset < base || offset - base > stream.size() ||
                size > stream.size() - (offset - base)) {
                return fail(error, UASSET_ERROR_INTERNAL,
                            "Stored UserDefinedStruct Data range is invalid");
            }
            *out_data = stream.data() + static_cast<std::size_t>(offset - base);
            *out_size = static_cast<size_t>(size);
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint user struct data failure");
}

uasset_status uasset_blueprint_object_get_ref(const uasset_blueprint_object* object,
                                              uint32_t field_id, int32_t* out_ref,
                                              uint8_t* out_present, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_ref == nullptr || out_present == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object and outputs are required");
            }
            bool present = false;
            const std::optional<ReflectedField> field = resolve_public_field(field_id);
            const std::int32_t reference =
                field.has_value() ? optional_ref(object->data, *field, present) : 0;
            *out_ref = reference;
            *out_present = present ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint reference field failure");
}

uasset_status uasset_blueprint_object_ref_array_count(const uasset_blueprint_object* object,
                                                      uint32_t field_id, uint32_t* out_count,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_count == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            *out_count = 0U;
            const ReflectedTag* record =
                libuasset::c_api_blueprint_detail::find_field_tag(object->data, field_id);
            *out_count = decoded_array_count(record);
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint reference array count failure");
}

uasset_status uasset_blueprint_object_ref_array_get(const uasset_blueprint_object* object,
                                                    uint32_t field_id, uint32_t index,
                                                    int32_t* out_ref, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_ref == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            const ReflectedTag* record =
                libuasset::c_api_blueprint_detail::find_field_tag(object->data, field_id);
            const libuasset::DecodedPropertyValue* document = decoded_document(record);
            if (document == nullptr) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Reference array field is not present or decoded");
            }
            const std::vector<std::uint32_t> children =
                libuasset::blueprint_value::child_nodes(*document, 0U);
            if (static_cast<std::size_t>(index) >= children.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Reference array index is out of range");
            }
            ValueResult<std::int32_t> reference =
                libuasset::blueprint_value::node_to_package_index(*document, children[index]);
            if (!reference) {
                return set_error(error, reference.error());
            }
            *out_ref = *reference;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint reference array entry failure");
}

uasset_status uasset_blueprint_object_get_string(const uasset_blueprint_object* object,
                                                 uint32_t field_id, uasset_string* out,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Object and output are required");
            }
            const ReflectedTag* record =
                libuasset::c_api_blueprint_detail::find_field_tag(object->data, field_id);
            const libuasset::DecodedPropertyValue* document = decoded_document(record);
            if (document == nullptr) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "String field is not present or decoded");
            }
            ValueResult<std::string> text =
                libuasset::blueprint_value::node_to_string(*document, 0U);
            if (!text) {
                return set_error(error, text.error());
            }
            uasset_string result{};
            const uasset_status status = copy_string(*text, &result, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint string field failure");
}

uasset_status uasset_blueprint_object_get_i64(const uasset_blueprint_object* object,
                                              uint32_t field_id, int64_t* out_value,
                                              uint8_t* out_present, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_value == nullptr || out_present == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object and outputs are required");
            }
            bool present = false;
            const std::optional<ReflectedField> field = resolve_public_field(field_id);
            *out_value = field.has_value()
                             ? optional_int<std::int64_t>(object->data, *field, present, false)
                             : 0;
            *out_present = present ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint integer field failure");
}

uasset_status uasset_blueprint_object_get_u64(const uasset_blueprint_object* object,
                                              uint32_t field_id, uint64_t* out_value,
                                              uint8_t* out_present, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_value == nullptr || out_present == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object and outputs are required");
            }
            bool present = false;
            const std::optional<ReflectedField> field = resolve_public_field(field_id);
            *out_value = field.has_value()
                             ? optional_int<std::uint64_t>(object->data, *field, present, true)
                             : 0;
            *out_present = present ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint unsigned field failure");
}

uasset_status uasset_blueprint_object_get_u8(const uasset_blueprint_object* object,
                                             uint32_t field_id, uint8_t* out_value,
                                             uint8_t* out_present, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_value == nullptr || out_present == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object and outputs are required");
            }
            bool present = false;
            const std::optional<ReflectedField> field = resolve_public_field(field_id);
            *out_value = field.has_value()
                             ? optional_int<std::uint8_t>(object->data, *field, present, true)
                             : 0;
            *out_present = present ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint byte field failure");
}

uasset_status uasset_blueprint_object_get_bool(const uasset_blueprint_object* object,
                                               uint32_t field_id, uint8_t* out_value,
                                               uint8_t* out_present, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_value == nullptr || out_present == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object and outputs are required");
            }
            bool present = false;
            const std::optional<ReflectedField> field = resolve_public_field(field_id);
            const bool value =
                field.has_value() ? optional_bool(object->data, *field, present) : false;
            *out_value = value ? 1U : 0U;
            *out_present = present ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint boolean field failure");
}

uasset_status uasset_blueprint_object_get_guid(const uasset_blueprint_object* object,
                                               uint32_t field_id, uint8_t out_guid[16],
                                               uint8_t* out_present, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out_guid == nullptr || out_present == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object and outputs are required");
            }
            bool present = false;
            const std::optional<ReflectedField> field = resolve_public_field(field_id);
            const libuasset::Guid guid = field.has_value()
                                             ? optional_guid(object->data, *field, present)
                                             : libuasset::Guid{};
            *out_present = present ? 1U : 0U;
            if (present) {
                store_guid_bytes(guid, out_guid);
            }
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint GUID field failure");
}

uint32_t uasset_blueprint_object_variable_count(const uasset_blueprint_object* object,
                                                uint32_t collection_field) {
    if (object == nullptr) {
        return 0U;
    }
    if (collection_field == UASSET_BLUEPRINT_FIELD_NEW_VARIABLES) {
        return static_cast<uint32_t>(object->data.new_variables.entries.size());
    }
    if (collection_field == UASSET_BLUEPRINT_FIELD_GENERATED_VARIABLES) {
        return static_cast<uint32_t>(object->data.generated_variables.entries.size());
    }
    return 0U;
}

uasset_status uasset_blueprint_object_get_variable(const uasset_blueprint_object* object,
                                                   uint32_t collection_field, uint32_t index,
                                                   uasset_blueprint_variable** out,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (object == nullptr || out == nullptr ||
                (collection_field != UASSET_BLUEPRINT_FIELD_NEW_VARIABLES &&
                 collection_field != UASSET_BLUEPRINT_FIELD_GENERATED_VARIABLES)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Object, variable collection or output is invalid");
            }
            const std::vector<libuasset::blueprint_variable::DecodedVariable>& entries =
                collection_field == UASSET_BLUEPRINT_FIELD_NEW_VARIABLES
                    ? object->data.new_variables.entries
                    : object->data.generated_variables.entries;
            if (static_cast<std::size_t>(index) >= entries.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Variable index is out of range");
            }
            try {
                *out = libuasset::c_api_blueprint_detail::clone_variable(entries[index]);
            } catch (const std::bad_alloc&) {
                return fail(error, UASSET_ERROR_INTERNAL, "Failed to allocate variable snapshot");
            }
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint variable retrieval failure");
}

/** Owned decoded FEditorTags map. */
struct uasset_blueprint_editor_tags {
    /** Decoded sorted entries. */
    std::vector<libuasset::blueprint_objects::EditorTagEntry> entries;
};

namespace {

/** Validates the editor-tags context and applies the filtered/FM >= 57 gate. */
uasset_status validate_editor_tags_context(const uasset_blueprint_editor_tags_context* context,
                                           bool& swapped, uasset_error* error) {
    if (context == nullptr) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Editor tags context is required");
    }
    if (context->struct_size != 0U &&
        context->struct_size <
            static_cast<std::uint32_t>(sizeof(uasset_blueprint_editor_tags_context))) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "uasset_blueprint_editor_tags_context struct_size is too small");
    }
    if (context->swapped > 1U || context->editor_only_filtered > 1U || context->reserved[0] != 0U ||
        context->reserved[1] != 0U) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Editor tags context flags must be 0 or 1 with zero reserved padding");
    }
    constexpr std::int32_t kBpgcCookedEditorTagsVersion = 57;
    if (context->fortnite_main_branch_version < kBpgcCookedEditorTagsVersion ||
        context->editor_only_filtered == 0U) {
        return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "FEditorTags is emitted only for editor-only-filtered/cooked archives at "
                    "FFortniteMainBranchObjectVersion >= 57; cooked inputs are not admitted");
    }
    swapped = context->swapped != 0U;
    return UASSET_OK;
}

void release_editor_tags_entry(uasset_blueprint_editor_tags_entry& value) {
    uasset_string_release(&value.name_text);
    uasset_string_release(&value.value);
    std::memset(&value, 0, sizeof(value));
}

} // namespace

uasset_status
uasset_blueprint_decode_editor_tags(const uasset_package* package, const uint8_t* data, size_t size,
                                    const uasset_blueprint_editor_tags_context* context,
                                    uasset_blueprint_editor_tags** out, size_t* out_consumed,
                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr || out_consumed == nullptr ||
                (data == nullptr && size != 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, input, context and outputs are required");
            }
            bool swapped = false;
            const uasset_status context_status =
                validate_editor_tags_context(context, swapped, error);
            if (context_status != UASSET_OK) {
                return context_status;
            }
            const std::span<const std::uint8_t> bytes(data, size);
            std::size_t consumed = 0U;
            ValueResult<std::vector<libuasset::blueprint_objects::EditorTagEntry>> decoded =
                libuasset::blueprint_objects::decode_editor_tags(package->package, bytes, swapped,
                                                                 consumed);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            try {
                uasset_blueprint_editor_tags* result = new uasset_blueprint_editor_tags();
                result->entries = std::move(*decoded);
                *out = result;
                *out_consumed = consumed;
                return UASSET_OK;
            } catch (const std::bad_alloc&) {
                return fail(error, UASSET_ERROR_INTERNAL,
                            "Failed to allocate FEditorTags snapshot");
            }
        },
        GSection, "Unexpected FEditorTags decode failure");
}

uasset_status uasset_blueprint_encode_editor_tags(
    const uasset_package* package, const uasset_blueprint_editor_tags_entry* entries,
    size_t entry_count, const uasset_blueprint_editor_tags_context* context, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_data == nullptr || out_size == nullptr ||
                (entries == nullptr && entry_count != 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, entries and outputs are required");
            }
            bool swapped = false;
            const uasset_status context_status =
                validate_editor_tags_context(context, swapped, error);
            if (context_status != UASSET_OK) {
                return context_status;
            }
            std::vector<libuasset::blueprint_objects::EditorTagEntry> converted;
            converted.reserve(entry_count);
            for (size_t index = 0; index < entry_count; ++index) {
                const uasset_blueprint_editor_tags_entry& source = entries[index];
                if (source.struct_size != 0U &&
                    source.struct_size <
                        static_cast<std::uint32_t>(sizeof(uasset_blueprint_editor_tags_entry))) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Editor tags entry struct_size is too small");
                }
                libuasset::blueprint_objects::EditorTagEntry entry;
                entry.name.index = source.name.index;
                entry.name.number = source.name.number;
                if (source.name_text.length != 0U) {
                    if (source.name_text.data == nullptr) {
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Editor tags key text is NULL");
                    }
                    entry.name_text.assign(source.name_text.data, source.name_text.length);
                }
                if (source.value.length != 0U) {
                    if (source.value.data == nullptr) {
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Editor tags value text is NULL");
                    }
                    entry.value.assign(source.value.data, source.value.length);
                }
                converted.push_back(std::move(entry));
            }
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::blueprint_objects::encode_editor_tags(package->package, converted,
                                                                 swapped);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            std::uint8_t* buffer =
                static_cast<std::uint8_t*>(std::malloc(encoded->empty() ? 1U : encoded->size()));
            if (buffer == nullptr) {
                return fail(error, UASSET_ERROR_INTERNAL, "Failed to allocate FEditorTags bytes");
            }
            if (!encoded->empty()) {
                std::memcpy(buffer, encoded->data(), encoded->size());
            }
            *out_data = buffer;
            *out_size = encoded->size();
            return UASSET_OK;
        },
        GSection, "Unexpected FEditorTags encode failure");
}

uint32_t uasset_blueprint_editor_tags_count(const uasset_blueprint_editor_tags* tags) {
    return tags == nullptr ? 0U : static_cast<uint32_t>(tags->entries.size());
}

uasset_status uasset_blueprint_editor_tags_get_entry(const uasset_blueprint_editor_tags* tags,
                                                     uint32_t index,
                                                     uasset_blueprint_editor_tags_entry* out,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (tags == nullptr || out == nullptr ||
                static_cast<std::size_t>(index) >= tags->entries.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Editor tags, index or output is invalid");
            }
            const libuasset::blueprint_objects::EditorTagEntry& entry = tags->entries[index];
            uasset_blueprint_editor_tags_entry result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.name.index = entry.name.index;
            result.name.number = entry.name.number;
            const uasset_status name_status =
                copy_string(entry.name_text, &result.name_text, error);
            if (name_status != UASSET_OK) {
                return name_status;
            }
            const uasset_status value_status = copy_string(entry.value, &result.value, error);
            if (value_status != UASSET_OK) {
                release_editor_tags_entry(result);
                return value_status;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected FEditorTags entry failure");
}

void uasset_blueprint_editor_tags_entry_release(uasset_blueprint_editor_tags_entry* value) {
    if (value == nullptr) {
        return;
    }
    release_editor_tags_entry(*value);
}

void uasset_blueprint_editor_tags_release(uasset_blueprint_editor_tags* tags) {
    delete tags;
}

void uasset_blueprint_object_release(uasset_blueprint_object* object) {
    delete object;
}
