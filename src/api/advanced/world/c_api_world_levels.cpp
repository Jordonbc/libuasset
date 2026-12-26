#include <libuasset/advanced/world/world_levels.h>

#include <cstring>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/cityhash64.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_tables.h"

struct uasset_world_native {
    std::int32_t persistent_level = 0;
    std::int32_t current_level = 0;
    std::uint32_t archive_mode = 0U;
    std::uint64_t native_end_offset = 0U;
    std::vector<std::int32_t> levels;
    std::string url;
};

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world-levels";
constexpr const char* GWorldClassPath = "/Script/Engine.World";
constexpr std::int64_t GPrefixBytes = 4;
constexpr std::int32_t GMaxLevelRefs = 1 << 20;
constexpr std::uint64_t GLevelRefBytes = 4U;
constexpr std::uint32_t GModeLoadingSaving = 0U;
constexpr std::uint32_t GModeNonLoading = 1U;
constexpr std::uint32_t GModeLegacyEditorViews = 2U;

/** Validates one raw package index against the package tables. */
libuasset::Status validate_reference(const libuasset::Package& package, std::int32_t index) {
    const libuasset::PackageIndexClassification classified = libuasset::classify_package_index(
        index, static_cast<std::int32_t>(package.exports.entries().size()),
        static_cast<std::int32_t>(package.imports.entries().size()));
    if (!classified.valid) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::malformed_structure,
                                                     "World/level package index is out of range",
                                                     GSection));
    }
    return {};
}

} // namespace

uasset_status uasset_package_decode_world_native(const uasset_package* package,
                                                 uint32_t export_index, uint32_t archive_mode,
                                                 uasset_world_native** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            if (archive_mode == GModeLegacyEditorViews) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Legacy UWorld EditorViews layout is not specified", GSection);
            }
            if (archive_mode != GModeLoadingSaving && archive_mode != GModeNonLoading) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Archive mode value is invalid", GSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            if (*class_path != GWorldClassPath) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export class is not /Script/Engine.World", GSection);
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", GSection);
            }
            const std::int64_t script_start =
                entry.has_script_offsets ? entry.script_serialization_start_offset : 0;
            const std::int64_t script_end =
                entry.has_script_offsets ? entry.script_serialization_end_offset : 0;
            if (archive_mode == GModeLoadingSaving) {
                if (!source.summary.versions.ue5_at_least(
                        libuasset::ue5_version::kScriptSerializationOffset) ||
                    !entry.has_script_offsets) {
                    return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                        "Loading/saving UWorld prefix requires UE5 script offsets",
                                        GSection);
                }
                if (script_start != GPrefixBytes || script_end <= script_start) {
                    return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                        "UWorld loading/saving prefix is not four bytes", GSection);
                }
            }
            libuasset::BinaryReader reader(payload, source.byte_swapped);
            uasset_world_native decoded;
            decoded.archive_mode = archive_mode;
            std::int32_t persistent_level = 0;
            libuasset::Status read = reader.read_i32(persistent_level);
            if (!read) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "UWorld PersistentLevel is truncated", GSection);
            }
            const libuasset::Status persistent_status =
                validate_reference(source, persistent_level);
            if (!persistent_status) {
                return set_error(error, persistent_status.error());
            }
            decoded.persistent_level = persistent_level;
            if (archive_mode == GModeNonLoading) {
                std::int32_t level_count = 0;
                read = reader.read_i32(level_count);
                const std::size_t max_level_refs =
                    libuasset::bounded_limit(libuasset::effective_max_entries(source.limits),
                                             static_cast<std::size_t>(GMaxLevelRefs));
                if (!read || level_count < 0 ||
                    static_cast<std::uint64_t>(level_count) > max_level_refs) {
                    return set_error(error, libuasset::bounded_limit_error(
                                                libuasset::ErrorCategory::malformed_structure,
                                                "UWorld Levels array count is invalid", GSection,
                                                "world.levels", max_level_refs));
                }
                const std::uint64_t level_bytes =
                    static_cast<std::uint64_t>(level_count) * GLevelRefBytes;
                if (level_bytes > reader.remaining()) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "UWorld Levels array entries are truncated", GSection);
                }
                decoded.levels.reserve(static_cast<std::size_t>(level_count));
                for (std::int32_t index = 0; index < level_count; ++index) {
                    std::int32_t level_ref = 0;
                    read = reader.read_i32(level_ref);
                    if (!read) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                            "UWorld Levels array is truncated", GSection);
                    }
                    const libuasset::Status level_status = validate_reference(source, level_ref);
                    if (!level_status) {
                        return set_error(error, level_status.error());
                    }
                    decoded.levels.push_back(level_ref);
                }
                std::int32_t current_level = 0;
                read = reader.read_i32(current_level);
                if (!read) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "UWorld CurrentLevel is truncated", GSection);
                }
                const libuasset::Status current_status = validate_reference(source, current_level);
                if (!current_status) {
                    return set_error(error, current_status.error());
                }
                decoded.current_level = current_level;
                libuasset::ParseLimits limits = source.limits;
                ValueResult<libuasset::FString> url = reader.read_fstring(limits);
                if (!url) {
                    return set_error(error, url.error());
                }
                decoded.url = url->to_utf8();
                if (entry.has_script_offsets && script_start > 0 &&
                    script_start != static_cast<std::int64_t>(reader.position())) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "UWorld script start disagrees with non-loading prefix end",
                                        GSection);
                }
            }
            if (entry.has_script_offsets &&
                static_cast<std::uint64_t>(script_end) > payload.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "UWorld script bounds exceed the export payload", GSection);
            }
            decoded.native_end_offset = reader.position();
            uasset_world_native* handle = new uasset_world_native(std::move(decoded));
            *out = handle;
            return UASSET_OK;
        },
        GSection, "Unexpected world native decode failure");
}

int32_t uasset_world_native_persistent_level(const uasset_world_native* native) {
    return native == nullptr ? 0 : native->persistent_level;
}

uint32_t uasset_world_native_level_count(const uasset_world_native* native) {
    return native == nullptr ? 0U : static_cast<uint32_t>(native->levels.size());
}

uasset_status uasset_world_native_get_level_ref(const uasset_world_native* native, uint32_t index,
                                                int32_t* out_ref, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (native == nullptr || out_ref == nullptr || index >= native->levels.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GSection);
            }
            *out_ref = native->levels[index];
            return UASSET_OK;
        },
        GSection, "Unexpected world level reference read failure");
}

int32_t uasset_world_native_current_level(const uasset_world_native* native) {
    return native == nullptr ? 0 : native->current_level;
}

uasset_status uasset_world_native_get_url(const uasset_world_native* native, uasset_string* out_url,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (native == nullptr || out_url == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GSection);
            }
            return make_uasset_string(native->url, out_url, error);
        },
        GSection, "Unexpected world URL read failure");
}

uint64_t uasset_world_native_native_end_offset(const uasset_world_native* native) {
    return native == nullptr ? 0U : native->native_end_offset;
}

void uasset_world_native_release(uasset_world_native* native) {
    delete native;
}

uasset_status uasset_level_native_actors_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                uint8_t legacy_trans_array,
                                                uasset_level_actors_info* out, size_t* out_consumed,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || out_consumed == nullptr || (data == nullptr && size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            if (legacy_trans_array != 0U) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Legacy ULevel TTransArray form is not decoded", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            libuasset::BinaryReader reader(bytes, swapped != 0U);
            std::int32_t count = 0;
            const libuasset::Status status = reader.read_i32(count);
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "ULevel Actors count is truncated", GSection);
            }
            const std::size_t max_level_refs =
                libuasset::bounded_limit(libuasset::effective_max_entries(libuasset::ParseLimits{}),
                                         static_cast<std::size_t>(GMaxLevelRefs));
            if (count < 0 || static_cast<std::uint64_t>(count) > max_level_refs) {
                return set_error(error, libuasset::bounded_limit_error(
                                            libuasset::ErrorCategory::malformed_structure,
                                            "ULevel Actors count is invalid", GSection,
                                            "level.actors", max_level_refs));
            }
            const std::uint64_t needed = static_cast<std::uint64_t>(count) * GLevelRefBytes;
            if (needed > reader.remaining()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "ULevel Actors array is truncated", GSection);
            }
            uasset_level_actors_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.actor_count = static_cast<uint32_t>(count);
            result.actors_offset = 4U;
            *out = result;
            *out_consumed = static_cast<size_t>(4U + needed);
            return UASSET_OK;
        },
        GSection, "Unexpected ULevel actors decode failure");
}

uasset_status uasset_level_native_actor_ref(const uint8_t* data, size_t size, uint8_t swapped,
                                            uint32_t index, int32_t* out_ref, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out_ref == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and output are required", GSection);
            }
            const std::span<const std::uint8_t> bytes(data, size);
            libuasset::BinaryReader reader(bytes, swapped != 0U);
            std::int32_t count = 0;
            const libuasset::Status count_status = reader.read_i32(count);
            if (!count_status || count < 0 || index >= static_cast<uint32_t>(count)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Actor index is out of range or count is invalid", GSection);
            }
            const std::uint64_t offset = 4U + static_cast<std::uint64_t>(index) * 4U;
            if (offset + 4U > size) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Actor reference is truncated", GSection);
            }
            libuasset::Status seek = reader.seek(offset);
            if (!seek) {
                return set_error(error, seek.error());
            }
            std::int32_t ref = 0;
            const libuasset::Status read = reader.read_i32(ref);
            if (!read) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Actor reference is truncated", GSection);
            }
            *out_ref = ref;
            return UASSET_OK;
        },
        GSection, "Unexpected actor reference read failure");
}

uasset_status uasset_actor_instance_guid_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                uint32_t* out_guid_words, size_t* out_consumed,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out_guid_words == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            for (std::size_t guid_index = 0U; guid_index < 2U; ++guid_index) {
                libuasset::Guid guid;
                const libuasset::Status read = reader.read_guid(guid);
                if (!read) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "FActorInstanceGuid is truncated", GSection);
                }
                out_guid_words[guid_index * 4U] = guid.a;
                out_guid_words[guid_index * 4U + 1U] = guid.b;
                out_guid_words[guid_index * 4U + 2U] = guid.c;
                out_guid_words[guid_index * 4U + 3U] = guid.d;
            }
            *out_consumed = 32U;
            return UASSET_OK;
        },
        GSection, "Unexpected actor instance GUID decode failure");
}

uasset_status uasset_level_instance_actor_guid_decode(uint8_t swapped, const uint8_t* data,
                                                      size_t size, uint32_t* out_guid_words,
                                                      size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out_guid_words == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            libuasset::Guid guid;
            const libuasset::Status read = reader.read_guid(guid);
            if (!read) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "LevelInstanceActorGuid is truncated", GSection);
            }
            out_guid_words[0] = guid.a;
            out_guid_words[1] = guid.b;
            out_guid_words[2] = guid.c;
            out_guid_words[3] = guid.d;
            *out_consumed = 16U;
            return UASSET_OK;
        },
        GSection, "Unexpected level instance GUID decode failure");
}

uasset_status uasset_level_instance_id_hash(const uint8_t* container_id, size_t container_size,
                                            const uint8_t* actor_fname_bytes,
                                            size_t actor_fname_size, uint64_t* out_hash,
                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (container_id == nullptr || out_hash == nullptr ||
                (actor_fname_bytes == nullptr && actor_fname_size != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Container bytes and output are required", GSection);
            }
            const std::span<const std::uint8_t> container(container_id, container_size);
            const std::span<const std::uint8_t> name =
                actor_fname_bytes == nullptr
                    ? std::span<const std::uint8_t>()
                    : std::span<const std::uint8_t>(actor_fname_bytes, actor_fname_size);
            const std::uint64_t seed = libuasset::cityhash64(name);
            *out_hash = libuasset::cityhash64_with_seed(container, seed);
            return UASSET_OK;
        },
        GSection, "Unexpected level instance hash failure");
}

uasset_status uasset_package_get_world_setting_custom_version(const uasset_package* package,
                                                              uint8_t* out_found,
                                                              int32_t* out_version,
                                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_found == nullptr || out_version == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const std::optional<std::int32_t> stored =
                package->package.summary.custom_versions.version(
                    libuasset::kWorldSettingVersionKey);
            *out_found = stored.has_value() ? 1U : 0U;
            *out_version = stored.value_or(0);
            return UASSET_OK;
        },
        GSection, "Unexpected world settings custom version lookup failure");
}
