#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/assets/material_asset_readers.h>
#include <libuasset/advanced/property/object_properties.h>

#include <cstring>
#include <new>
#include <span>
#include <string>
#include <utility>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "property/properties.h"

namespace {

using libuasset::Package;
using libuasset::TaggedPropertyStream;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "material-readers";
constexpr const char* GEditorOnlyDataSuffix = "EditorOnlyData";

/** Decodes one gated cached-data bool and following nested tagged struct stream. */
uasset_status decode_cached_stream(const uasset_package* package, const uint8_t* data, size_t size,
                               uint8_t has_saved_cached_data_gate,
                               uasset_material_cached_stream_info* out, size_t* out_consumed,
                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr || out_consumed == nullptr ||
                (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input and outputs are required", GSection);
            }
            uasset_material_cached_stream_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<uint32_t>(sizeof(result));
            if (has_saved_cached_data_gate == 0U) {
                *out = result;
                *out_consumed = 0U;
                return UASSET_OK;
            }
            const Package& source = package->package;
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           source.byte_swapped);
            bool saved = false;
            const libuasset::Status bool_status = reader.read_bool32(saved);
            if (!bool_status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Material cached-data bool is truncated or invalid", GSection);
            }
            result.has_saved_cached_data = 1U;
            result.saved_cached_data = saved ? 1U : 0U;
            size_t consumed = static_cast<size_t>(reader.position());
            if (saved) {
                const libuasset::VersionView versions(source.summary.versions,
                                                      source.summary.custom_versions);
                libuasset::Diagnostics diagnostics;
                ValueResult<TaggedPropertyStream> stream = libuasset::parse_tagged_property_stream(
                    std::span<const std::uint8_t>(data + consumed, size - consumed), false,
                    versions, source.names, source.limits, diagnostics, source.byte_swapped, false);
                if (!stream) {
                    return set_error(error, stream.error());
                }
                if (stream->consumed_size == 0U || stream->consumed_size > size - consumed) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                        "Material cached tagged struct stream has invalid extent",
                                        GSection);
                }
                result.has_cached_stream = 1U;
                result.cached_stream_offset = static_cast<uint64_t>(consumed);
                result.cached_stream_length = stream->consumed_size;
                consumed += static_cast<size_t>(stream->consumed_size);
            }
            *out = result;
            *out_consumed = consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected material cached stream decode failure");
}

/** Returns true when a class family owns a material EditorOnlyData subobject. */
bool supports_editor_only_data(uint32_t family) {
    return family == UASSET_ASSET_FAMILY_MATERIAL_INTERFACE || family == UASSET_ASSET_FAMILY_MATERIAL ||
           family == UASSET_ASSET_FAMILY_MATERIAL_FUNCTION;
}

} // namespace

uasset_status uasset_package_decode_material_interface_cached_stream(
    const uasset_package* package, const uint8_t* data, size_t size, uint8_t has_saved_cached_data_gate,
    uasset_material_cached_stream_info* out, size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return decode_cached_stream(package, data, size, has_saved_cached_data_gate, out,
                                        out_consumed, error);
        },
        GSection, "Unexpected material interface cached stream decode failure");
}

uasset_status uasset_package_decode_material_instance_cached_stream(const uasset_package* package,
                                                            const uint8_t* data, size_t size,
                                                            uint8_t has_saved_cached_data_gate,
                                                            uasset_material_cached_stream_info* out,
                                                            size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return decode_cached_stream(package, data, size, has_saved_cached_data_gate, out,
                                        out_consumed, error);
        },
        GSection, "Unexpected material instance cached stream decode failure");
}

uasset_status uasset_package_find_material_editor_only_data_export(const uasset_package* package,
                                                           uint32_t material_export_index,
                                                           uint8_t* out_present,
                                                           uint32_t* out_export_index,
                                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_present == nullptr || out_export_index == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const Package& source = package->package;
            if (material_export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Material export index is out of range", GSection);
            }
            const libuasset::ExportEntry& material =
                source.exports.entries()[material_export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, material.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            uasset_asset_class_info classification;
            std::memset(&classification, 0, sizeof(classification));
            const uasset_status classify_status =
                uasset_asset_classify_class_path(class_path->c_str(), &classification, error);
            if (classify_status != UASSET_OK) {
                return classify_status;
            }
            if (!supports_editor_only_data(classification.family)) {
                return tagged_error(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Export is not a MaterialInterface, Material or MaterialFunction", GSection);
            }
            const ValueResult<std::string> owner_name =
                libuasset::resolve_name_ref(source, material.object_name);
            if (!owner_name) {
                return set_error(error, owner_name.error());
            }
            const std::string expected_name = *owner_name + GEditorOnlyDataSuffix;
            const std::int32_t owner_ref = static_cast<std::int32_t>(material_export_index) + 1;
            uint8_t found = 0U;
            uint32_t found_index = 0U;
            try {
                const std::vector<libuasset::ExportEntry>& exports = source.exports.entries();
                for (std::size_t index = 0U; index < exports.size(); ++index) {
                    if (index == material_export_index) {
                        continue;
                    }
                    if (exports[index].outer_index != owner_ref) {
                        continue;
                    }
                    const ValueResult<std::string> candidate_name =
                        libuasset::resolve_name_ref(source, exports[index].object_name);
                    if (candidate_name &&
                        libuasset::package_ascii_name_equal(*candidate_name, expected_name)) {
                        found = 1U;
                        found_index = static_cast<uint32_t>(index);
                        break;
                    }
                }
            } catch (const std::bad_alloc&) {
                return tagged_error(error, UASSET_ERROR_INTERNAL,
                                    "Failed to allocate material subobject lookup", GSection);
            }
            *out_present = found;
            *out_export_index = found_index;
            return UASSET_OK;
        },
        GSection, "Unexpected material EditorOnlyData lookup failure");
}

uasset_status uasset_package_decode_material_interface_cached_stream_export(
    const uasset_package* package, uint32_t export_index, uint8_t has_saved_cached_data_gate,
    uasset_material_cached_stream_export_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            const Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Material export index is out of range", GSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            uasset_asset_class_info classification;
            std::memset(&classification, 0, sizeof(classification));
            const uasset_status classify_status =
                uasset_asset_classify_class_path(class_path->c_str(), &classification, error);
            if (classify_status != UASSET_OK) {
                return classify_status;
            }
            if (!supports_editor_only_data(classification.family)) {
                return tagged_error(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Export is not a MaterialInterface, Material or MaterialFunction", GSection);
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", GSection);
            }
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            uasset_tagged_property_list* list = nullptr;
            const uasset_status frame_status = uasset_package_read_export_properties(
                const_cast<uasset_package*>(package), export_index, &frame, &list, error);
            uasset_tagged_property_list_release(list);
            if (frame_status != UASSET_OK) {
                return frame_status;
            }
            if (frame.native_tail_offset > payload.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Material native tail offset exceeds export payload", GSection);
            }
            const std::span<const std::uint8_t> tail =
                payload.subspan(static_cast<std::size_t>(frame.native_tail_offset));
            uasset_material_cached_stream_info stream_info;
            std::memset(&stream_info, 0, sizeof(stream_info));
            size_t consumed = 0U;
            const uasset_status stream_status =
                decode_cached_stream(package, tail.data(), tail.size(), has_saved_cached_data_gate,
                                     &stream_info, &consumed, error);
            if (stream_status != UASSET_OK) {
                return stream_status;
            }
            uasset_material_cached_stream_export_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<uint32_t>(sizeof(result));
            result.export_index = export_index;
            result.has_saved_cached_data = stream_info.has_saved_cached_data;
            result.saved_cached_data = stream_info.saved_cached_data;
            result.has_cached_stream = stream_info.has_cached_stream;
            result.native_tail_offset = frame.native_tail_offset;
            result.native_tail_size = static_cast<uint64_t>(tail.size());
            result.cached_stream_offset =
                stream_info.has_cached_stream
                    ? frame.native_tail_offset + stream_info.cached_stream_offset
                    : 0U;
            result.cached_stream_length = stream_info.cached_stream_length;
            result.consumed_size = static_cast<uint64_t>(consumed);
            result.opaque_tail_offset = frame.native_tail_offset + consumed;
            result.opaque_tail_size = static_cast<uint64_t>(tail.size() - consumed);
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected material cached-stream export decode failure");
}

uasset_status uasset_package_decode_material_instance_cached_stream_export(
    const uasset_package* package, uint32_t export_index, uint8_t has_interface_saved_cached_data_gate,
    uint8_t has_saved_cached_data_gate, uasset_material_instance_cached_stream_export_info* out,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            const Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Material export index is out of range", GSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            uasset_asset_class_info classification;
            std::memset(&classification, 0, sizeof(classification));
            const uasset_status classify_status =
                uasset_asset_classify_class_path(class_path->c_str(), &classification, error);
            if (classify_status != UASSET_OK) {
                return classify_status;
            }
            if (classification.family != UASSET_ASSET_FAMILY_MATERIAL_INSTANCE) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export is not a MaterialInstance", GSection);
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", GSection);
            }
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            uasset_tagged_property_list* list = nullptr;
            const uasset_status frame_status = uasset_package_read_export_properties(
                const_cast<uasset_package*>(package), export_index, &frame, &list, error);
            uasset_tagged_property_list_release(list);
            if (frame_status != UASSET_OK) {
                return frame_status;
            }
            if (frame.native_tail_offset > payload.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Material native tail offset exceeds export payload", GSection);
            }
            const std::span<const std::uint8_t> tail =
                payload.subspan(static_cast<std::size_t>(frame.native_tail_offset));
            uasset_material_cached_stream_info interface_info;
            std::memset(&interface_info, 0, sizeof(interface_info));
            std::size_t interface_consumed = 0U;
            const uasset_status interface_status = decode_cached_stream(
                package, tail.data(), tail.size(), has_interface_saved_cached_data_gate,
                &interface_info, &interface_consumed, error);
            if (interface_status != UASSET_OK) {
                return interface_status;
            }
            const std::uint8_t* instance_data =
                interface_consumed < tail.size() ? tail.data() + interface_consumed : nullptr;
            uasset_material_cached_stream_info instance_info;
            std::memset(&instance_info, 0, sizeof(instance_info));
            std::size_t instance_consumed = 0U;
            const uasset_status instance_status = decode_cached_stream(
                package, instance_data, tail.size() - interface_consumed,
                has_saved_cached_data_gate, &instance_info, &instance_consumed, error);
            if (instance_status != UASSET_OK) {
                return instance_status;
            }
            uasset_material_instance_cached_stream_export_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.export_index = export_index;
            result.has_interface_saved_cached_data = interface_info.has_saved_cached_data;
            result.interface_saved_cached_data = interface_info.saved_cached_data;
            result.has_interface_cached_stream = interface_info.has_cached_stream;
            result.interface_cached_stream_offset =
                interface_info.has_cached_stream
                    ? frame.native_tail_offset + interface_info.cached_stream_offset
                    : 0U;
            result.interface_cached_stream_length = interface_info.cached_stream_length;
            result.has_saved_cached_data = instance_info.has_saved_cached_data;
            result.saved_cached_data = instance_info.saved_cached_data;
            result.has_cached_stream = instance_info.has_cached_stream;
            result.cached_stream_offset = instance_info.has_cached_stream
                                              ? frame.native_tail_offset + interface_consumed +
                                                    instance_info.cached_stream_offset
                                              : 0U;
            result.cached_stream_length = instance_info.cached_stream_length;
            result.native_tail_offset = frame.native_tail_offset;
            result.native_tail_size = static_cast<std::uint64_t>(tail.size());
            const std::size_t consumed = interface_consumed + instance_consumed;
            result.consumed_size = static_cast<std::uint64_t>(consumed);
            result.opaque_tail_offset = frame.native_tail_offset + consumed;
            result.opaque_tail_size = static_cast<std::uint64_t>(tail.size() - consumed);
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected material instance cached-stream export decode failure");
}

uasset_status uasset_package_get_material_interface_subobjects_info(
    const uasset_package* package, uint32_t material_export_index,
    uasset_material_interface_subobjects_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            const Package& source = package->package;
            if (material_export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Material export index is out of range", GSection);
            }
            const libuasset::ExportEntry& material =
                source.exports.entries()[material_export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, material.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            uasset_asset_class_info classification;
            std::memset(&classification, 0, sizeof(classification));
            const uasset_status classify_status =
                uasset_asset_classify_class_path(class_path->c_str(), &classification, error);
            if (classify_status != UASSET_OK) {
                return classify_status;
            }
            if (!supports_editor_only_data(classification.family)) {
                return tagged_error(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Export is not a MaterialInterface, Material or MaterialFunction", GSection);
            }
            const ValueResult<std::string> owner_name =
                libuasset::resolve_name_ref(source, material.object_name);
            if (!owner_name) {
                return set_error(error, owner_name.error());
            }
            const std::string expected_name = *owner_name + GEditorOnlyDataSuffix;
            const std::int32_t owner_ref = static_cast<std::int32_t>(material_export_index) + 1;
            uint32_t count = 0U;
            uint32_t editor_count = 0U;
            try {
                const std::vector<libuasset::ExportEntry>& exports = source.exports.entries();
                for (std::size_t index = 0U; index < exports.size(); ++index) {
                    if (index == material_export_index || exports[index].outer_index != owner_ref) {
                        continue;
                    }
                    ++count;
                    const ValueResult<std::string> child_name =
                        libuasset::resolve_name_ref(source, exports[index].object_name);
                    if (child_name &&
                        libuasset::package_ascii_name_equal(*child_name, expected_name)) {
                        ++editor_count;
                    }
                }
            } catch (const std::bad_alloc&) {
                return tagged_error(error, UASSET_ERROR_INTERNAL,
                                    "Failed to allocate material subobject summary", GSection);
            }
            uasset_material_interface_subobjects_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<uint32_t>(sizeof(result));
            result.material_export_index = material_export_index;
            result.subobject_count = count;
            result.editor_only_data_count = editor_count;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected material subobject summary failure");
}

uasset_status uasset_package_get_material_interface_subobject(const uasset_package* package,
                                                      uint32_t material_export_index,
                                                      uint32_t index,
                                                      uasset_material_interface_subobject_info* out,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            const Package& source = package->package;
            if (material_export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Material export index is out of range", GSection);
            }
            const libuasset::ExportEntry& material =
                source.exports.entries()[material_export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, material.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            uasset_asset_class_info classification;
            std::memset(&classification, 0, sizeof(classification));
            const uasset_status classify_status =
                uasset_asset_classify_class_path(class_path->c_str(), &classification, error);
            if (classify_status != UASSET_OK) {
                return classify_status;
            }
            if (!supports_editor_only_data(classification.family)) {
                return tagged_error(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "Export is not a MaterialInterface, Material or MaterialFunction", GSection);
            }
            const ValueResult<std::string> owner_name =
                libuasset::resolve_name_ref(source, material.object_name);
            if (!owner_name) {
                return set_error(error, owner_name.error());
            }
            const std::string expected_name = *owner_name + GEditorOnlyDataSuffix;
            const std::int32_t owner_ref = static_cast<std::int32_t>(material_export_index) + 1;
            const std::vector<libuasset::ExportEntry>& exports = source.exports.entries();
            std::size_t target = exports.size();
            uint32_t ordinal = 0U;
            for (std::size_t child = 0U; child < exports.size(); ++child) {
                if (child == material_export_index || exports[child].outer_index != owner_ref) {
                    continue;
                }
                if (ordinal == index) {
                    target = child;
                    break;
                }
                ++ordinal;
            }
            if (target == exports.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Material subobject index is out of range", GSection);
            }
            const libuasset::ExportEntry& child = exports[target];
            const ValueResult<std::string> child_name =
                libuasset::resolve_name_ref(source, child.object_name);
            if (!child_name) {
                return set_error(error, child_name.error());
            }
            const ValueResult<std::string> child_class_path =
                libuasset::resolve_object_path(source, child.class_index, {});
            if (!child_class_path) {
                return set_error(error, child_class_path.error());
            }
            uasset_material_interface_subobject_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<uint32_t>(sizeof(result));
            result.export_index = static_cast<uint32_t>(target);
            result.object_name.index = child.object_name.index;
            result.object_name.number = child.object_name.number;
            result.is_editor_only_data =
                libuasset::package_ascii_name_equal(*child_name, expected_name) ? 1U : 0U;
            const uasset_status name_status = make_uasset_string(*child_name, &result.name_text, error);
            if (name_status != UASSET_OK) {
                return name_status;
            }
            const uasset_status class_status =
                make_uasset_string(*child_class_path, &result.class_path, error);
            if (class_status != UASSET_OK) {
                uasset_string_release(&result.name_text);
                return class_status;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected material subobject boundary read failure");
}
