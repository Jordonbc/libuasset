// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/object_properties.h>

#include <span>
#include <string>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package_object_class.h"
#include "property/object_property_frame.h"

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr char GSection[] = "object-properties";

uasset_status bad_frame(uasset_error* error, const char* reason) noexcept {
    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY, reason, GSection);
}
} // namespace

uasset_status uasset_package_read_export_properties(uasset_package* package,
                                                    std::uint32_t export_index,
                                                    uasset_object_property_frame* out_frame,
                                                    uasset_tagged_property_list** out_list,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !out_frame || !out_list) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, frame output and list output are required", GSection);
            }
            const ValueResult<ObjectPropertyFrameRead> read =
                read_export_property_frame(package->package, export_index);
            if (!read) {
                return set_error(error, read.error());
            }
            uasset_object_property_frame frame{};
            frame.struct_size = sizeof(frame);
            frame.stream.offset = read->stream_offset;
            frame.stream.length = read->stream_length;
            frame.stream.export_index = export_index;
            frame.stream.class_stream = read->class_stream ? 1U : 0U;
            frame.native_tail_offset = read->native_tail_offset;
            frame.lazy_guid_words[0] = read->lazy_guid.a;
            frame.lazy_guid_words[1] = read->lazy_guid.b;
            frame.lazy_guid_words[2] = read->lazy_guid.c;
            frame.lazy_guid_words[3] = read->lazy_guid.d;
            frame.is_class_default_object = read->is_class_default_object ? 1U : 0U;
            frame.has_lazy_guid_marker = read->has_lazy_guid_marker ? 1U : 0U;
            frame.has_lazy_guid = read->has_lazy_guid ? 1U : 0U;
            uasset_tagged_property_list* list = nullptr;
            const uasset_status status =
                snapshot_tagged_properties(read->parsed, read->stream_offset, &list, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_frame = frame;
            *out_list = list;
            return UASSET_OK;
        },
        GSection, "Unexpected object framing error");
}

uasset_status uasset_package_get_uclass_native_prefix(uasset_package* package,
                                                      std::uint32_t export_index,
                                                      uasset_uclass_native_prefix* out_prefix,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!package || !out_prefix) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and class prefix output are required", GSection);
            }
            const Package& source = package->package;
            const ExportTable& exports = source.exports;
            if (export_index >= exports.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            const ExportEntry& entry = exports[export_index];
            if (!source.summary.versions.ue5_at_least(ue5_version::kInitial) ||
                (entry.object_flags & 0x00000010U) != 0 ||
                (entry.class_index != 0 &&
                 !is_exact_core_uobject_class(source, entry.class_index, "Class"))) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export is not a proven native UE5 UClass object", GSection);
            }
            const bool has_offsets =
                source.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset);
            if (entry.has_script_offsets != has_offsets ||
                entry.script_serialization_start_offset != 0 ||
                entry.script_serialization_end_offset != 0) {
                return bad_frame(error, "Exact UClass export unexpectedly records script bounds");
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return bad_frame(error, "Export payload is unavailable");
            }
            // Exact UClass has no script-property call. Its base annotation is
            // at byte zero, before UField/UStruct/UClass serialization (Object
            // Serialization §4). This does not decode or validate that tail.
            uasset_uclass_native_prefix prefix{};
            prefix.struct_size = sizeof(prefix);
            Guid guid{};
            bool has_guid = false;
            const ValueResult<std::uint64_t> tail =
                read_lazy_guid_annotation(payload, source.byte_swapped, 0, guid, has_guid);
            if (!tail) {
                return set_error(error, tail.error());
            }
            prefix.lazy_guid_words[0] = guid.a;
            prefix.lazy_guid_words[1] = guid.b;
            prefix.lazy_guid_words[2] = guid.c;
            prefix.lazy_guid_words[3] = guid.d;
            prefix.has_lazy_guid = has_guid ? 1U : 0U;
            prefix.native_tail_offset = *tail;
            *out_prefix = prefix;
            return UASSET_OK;
        },
        GSection, "Unexpected UClass prefix error");
}
