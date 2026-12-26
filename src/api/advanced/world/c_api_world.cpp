#include <libuasset/advanced/world/world.h>

#include <span>
#include <string>
#include <string_view>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package_tables.h"

namespace {

using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world";
constexpr std::string_view GWorldClassPath = "/Script/Engine.World";
constexpr std::int64_t GPrefixBytes = 4;

} // namespace

uasset_status uasset_package_decode_world_prefix(uasset_package* package, uint32_t export_index,
                                                 uasset_world_prefix_info* out_info,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            const libuasset::Package& source = package->package;
            const auto& exports = source.exports.entries();
            if (export_index >= exports.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            const libuasset::ExportEntry& entry = exports[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            if (*class_path != GWorldClassPath) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export class is not /Script/Engine.World", GSection);
            }
            if (!source.summary.versions.ue5_at_least(
                    libuasset::ue5_version::kScriptSerializationOffset) ||
                !entry.has_script_offsets) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "UWorld prefix requires authoritative UE5 script offsets",
                                    GSection);
            }
            const std::int64_t start = entry.script_serialization_start_offset;
            const std::int64_t end = entry.script_serialization_end_offset;
            if (start != GPrefixBytes || end <= start) {
                return tagged_error(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "UWorld prefix is not the four-byte loading/saving PersistentLevel form",
                    GSection);
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "Export payload is unavailable", GSection);
            }
            if (end < 0 || static_cast<std::uint64_t>(end) > payload.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "Export script offsets exceed the payload", GSection);
            }
            libuasset::BinaryReader reader(payload, source.byte_swapped);
            std::int32_t persistent_level = 0;
            const libuasset::Status read = reader.read_i32(persistent_level);
            if (!read) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "UWorld PersistentLevel reference is truncated", GSection);
            }
            const libuasset::PackageIndexClassification classified =
                libuasset::classify_package_index(
                    persistent_level, static_cast<std::int32_t>(exports.size()),
                    static_cast<std::int32_t>(source.imports.entries().size()));
            if (!classified.valid) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "UWorld PersistentLevel package index is out of range",
                                    GSection);
            }
            uasset_world_prefix_info result{};
            result.struct_size = sizeof(result);
            result.persistent_level = persistent_level;
            result.has_persistent_level = 1U;
            result.script_start_offset = static_cast<std::uint64_t>(start);
            result.script_end_offset = static_cast<std::uint64_t>(end);
            *out_info = result;
            return UASSET_OK;
        },
        GSection, "Unexpected world prefix decode failure");
}
