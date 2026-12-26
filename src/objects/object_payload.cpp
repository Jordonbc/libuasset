#include "objects/object_payload.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "format/binary_io.h"
#include "package/package_object_class.h"
#include "property/properties.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "object-payload";
constexpr std::uint32_t GClassDefaultObjectFlag = 0x00000010U;
constexpr std::string_view GClassPath = "/Script/CoreUObject.Class";
constexpr std::string_view GFieldPath = "/Script/CoreUObject.Field";
constexpr std::string_view GStructPath = "/Script/CoreUObject.ScriptStruct";
constexpr std::string_view GFunctionPath = "/Script/CoreUObject.Function";
constexpr std::string_view GObjectPath = "/Script/CoreUObject.Object";
constexpr std::string_view GEnumPath = "/Script/CoreUObject.Enum";
constexpr std::string_view GBlueprintGeneratedClassPath = "/Script/Engine.BlueprintGeneratedClass";
constexpr std::string_view GUserDefinedEnumPath = "/Script/Engine.UserDefinedEnum";
constexpr std::string_view GEnginePackagePath = "/Script/Engine";
constexpr std::string_view GBlueprintGeneratedClassName = "BlueprintGeneratedClass";
constexpr std::string_view GUserDefinedEnumName = "UserDefinedEnum";

/** Builds a malformed-property framing error. */
Error malformed(const std::string& message, std::uint64_t offset) {
    return make_error(ErrorCategory::malformed_property, message, GSection, offset);
}

/** Builds an unsupported-operation framing error. */
Error unsupported(const char* message) {
    return make_error(ErrorCategory::unsupported_operation, message, GSection);
}

/** Resolves the export class path and classifies its documented family. */
ValueResult<uasset_object_payload_family>
classify_family(const Package& package, const ExportEntry& entry, std::string& out_path) {
    out_path.clear();
    if (entry.class_index == 0) {
        return UASSET_OBJECT_PAYLOAD_EXACT_UCLASS;
    }
    ValueResult<std::string> path = resolve_object_path(package, entry.class_index, {});
    if (!path) {
        return std::unexpected(path.error());
    }
    out_path = std::move(*path);
    if (package_ascii_name_equal(out_path, GClassPath)) {
        return is_exact_core_uobject_class(package, entry.class_index, "Class")
                   ? UASSET_OBJECT_PAYLOAD_EXACT_UCLASS
                   : UASSET_OBJECT_PAYLOAD_UNKNOWN;
    }
    if (package_ascii_name_equal(out_path, GFieldPath)) {
        return is_exact_core_uobject_class(package, entry.class_index, "Field")
                   ? UASSET_OBJECT_PAYLOAD_FIELD
                   : UASSET_OBJECT_PAYLOAD_UNKNOWN;
    }
    if (package_ascii_name_equal(out_path, GStructPath)) {
        return is_exact_core_uobject_class(package, entry.class_index, "ScriptStruct")
                   ? UASSET_OBJECT_PAYLOAD_STRUCT
                   : UASSET_OBJECT_PAYLOAD_UNKNOWN;
    }
    if (package_ascii_name_equal(out_path, GFunctionPath)) {
        return is_exact_core_uobject_class(package, entry.class_index, "Function")
                   ? UASSET_OBJECT_PAYLOAD_FUNCTION
                   : UASSET_OBJECT_PAYLOAD_UNKNOWN;
    }
    if (package_ascii_name_equal(out_path, GObjectPath)) {
        return is_exact_core_uobject_class(package, entry.class_index, "Object")
                   ? UASSET_OBJECT_PAYLOAD_OBJECT
                   : UASSET_OBJECT_PAYLOAD_UNKNOWN;
    }
    if (package_ascii_name_equal(out_path, GBlueprintGeneratedClassPath)) {
        return is_exact_native_class(package, entry.class_index, GEnginePackagePath,
                                     GBlueprintGeneratedClassName)
                   ? UASSET_OBJECT_PAYLOAD_CLASS
                   : UASSET_OBJECT_PAYLOAD_UNKNOWN;
    }
    if (package_ascii_name_equal(out_path, GEnumPath)) {
        return is_exact_core_uobject_class(package, entry.class_index, "Enum")
                   ? UASSET_OBJECT_PAYLOAD_ENUM
                   : UASSET_OBJECT_PAYLOAD_UNKNOWN;
    }
    if (package_ascii_name_equal(out_path, GUserDefinedEnumPath)) {
        return is_exact_native_class(package, entry.class_index, GEnginePackagePath,
                                     GUserDefinedEnumName)
                   ? UASSET_OBJECT_PAYLOAD_ENUM
                   : UASSET_OBJECT_PAYLOAD_UNKNOWN;
    }
    const std::size_t separator = out_path.find_last_of(".:");
    const std::string_view class_name = separator == std::string::npos
                                            ? std::string_view(out_path)
                                            : std::string_view(out_path).substr(separator + 1U);
    if (class_name == "Enum" || class_name == "UserDefinedEnum") {
        return UASSET_OBJECT_PAYLOAD_ENUM;
    }
    return UASSET_OBJECT_PAYLOAD_UNKNOWN;
}

/** Reads and validates the lazy-object GUID marker at a payload offset. */
Status read_lazy_marker(std::span<const std::uint8_t> payload, std::uint64_t offset,
                        bool byte_swapped, std::uint64_t& out_end, bool& out_has_guid,
                        std::uint32_t (&out_words)[4]) {
    if (offset > payload.size()) {
        return std::unexpected(malformed("Lazy GUID marker starts beyond payload", offset));
    }
    BinaryReader reader(payload.subspan(static_cast<std::size_t>(offset)), byte_swapped);
    bool has_guid = false;
    const Status marker = reader.read_bool32(has_guid);
    if (!marker) {
        return std::unexpected(malformed("Missing or malformed lazy GUID marker", offset));
    }
    if (has_guid) {
        Guid guid;
        if (!reader.read_guid(guid)) {
            return std::unexpected(malformed("Truncated lazy GUID annotation", offset + 4U));
        }
        if (guid == Guid{}) {
            return std::unexpected(malformed("Lazy GUID annotation is zero", offset + 4U));
        }
        out_words[0] = guid.a;
        out_words[1] = guid.b;
        out_words[2] = guid.c;
        out_words[3] = guid.d;
    }
    out_has_guid = has_guid;
    out_end = offset + reader.position();
    return {};
}

/** Parses and requires an exact None-terminated script-property stream. */
Status validate_script_stream(const Package& package, std::span<const std::uint8_t> script_bytes) {
    if (script_bytes.empty()) {
        return std::unexpected(malformed("Script stream is empty", 0U));
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(script_bytes, true, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, false);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->consumed_size != script_bytes.size()) {
        return std::unexpected(
            malformed("Script stream does not end at the None terminator", script_bytes.size()));
    }
    return {};
}

/** Initializes common fields of the public framing record. */
uasset_object_payload_info make_base_info(const ExportEntry& entry,
                                      std::span<const std::uint8_t> payload,
                                      uasset_object_payload_family family, bool is_cdo) {
    uasset_object_payload_info info{};
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.family = static_cast<std::uint32_t>(family);
    info.object_flags = entry.object_flags;
    info.class_ref = entry.class_index;
    info.super_ref = entry.super_index;
    info.template_ref = entry.template_index;
    info.outer_ref = entry.outer_index;
    info.payload_size = payload.size();
    info.is_class_default_object = is_cdo ? 1U : 0U;
    info.script_has_class_control_gate = 1U;
    info.prefix_offset = 0U;
    return info;
}

/** Fills the marker and trailing segments after a validated marker read. */
Status apply_marker(const Package& package, std::span<const std::uint8_t> payload,
                    std::uint64_t marker_offset, uasset_object_payload_info& info) {
    std::uint64_t marker_end = marker_offset;
    bool has_guid = false;
    std::uint32_t words[4] = {};
    const Status marker =
        read_lazy_marker(payload, marker_offset, package.byte_swapped, marker_end, has_guid, words);
    if (!marker) {
        return marker;
    }
    info.marker_offset = marker_offset;
    info.marker_size = marker_end - marker_offset;
    info.has_lazy_marker = 1U;
    info.has_lazy_guid = has_guid ? 1U : 0U;
    for (std::size_t index = 0U; index < 4U; ++index) {
        info.lazy_guid_words[index] = words[index];
    }
    info.native_tail_offset = marker_end;
    info.native_tail_size = payload.size() - marker_end;
    return {};
}

/** Decodes framing for packages with authoritative UE5 >= 1010 script offsets. */
ValueResult<ObjectPayloadSnapshot> decode_with_offsets(const Package& package,
                                                       const ExportEntry& entry,
                                                       std::span<const std::uint8_t> payload,
                                                       uasset_object_payload_family family,
                                                       std::string class_path, bool is_cdo) {
    if (!entry.has_script_offsets) {
        return std::unexpected(malformed("Package stores script offsets but export has none", 0U));
    }
    const std::int64_t start = entry.script_serialization_start_offset;
    const std::int64_t end = entry.script_serialization_end_offset;
    const bool empty_range = start == 0 && end == 0;
    if (!empty_range) {
        if (start < 0 || end <= start || static_cast<std::uint64_t>(end) > payload.size()) {
            return std::unexpected(malformed("Export script offsets are out of range", 0U));
        }
    }
    ObjectPayloadSnapshot result;
    result.info = make_base_info(entry, payload, family, is_cdo);
    result.info.has_script_offset_fields = 1U;
    result.class_path = std::move(class_path);

    if (family == UASSET_OBJECT_PAYLOAD_EXACT_UCLASS && !is_cdo) {
        if (!empty_range) {
            return std::unexpected(
                malformed("Exact UClass export must not record a script range", 0U));
        }
        result.info.script_has_class_control_gate = 0U;
        const Status marker = apply_marker(package, payload, 0U, result.info);
        if (!marker) {
            return std::unexpected(marker.error());
        }
        return result;
    }

    if (is_cdo) {
        if (empty_range) {
            result.info.native_tail_offset = 0U;
            result.info.native_tail_size = payload.size();
            return result;
        }
        const Status script =
            validate_script_stream(package, payload.subspan(static_cast<std::size_t>(start),
                                                            static_cast<std::size_t>(end - start)));
        if (!script) {
            return std::unexpected(script.error());
        }
        result.info.prefix_size = static_cast<std::uint64_t>(start);
        result.info.has_script_block = 1U;
        result.info.script_offset = static_cast<std::uint64_t>(start);
        result.info.script_size = static_cast<std::uint64_t>(end - start);
        result.info.native_tail_offset = static_cast<std::uint64_t>(end);
        result.info.native_tail_size = payload.size() - static_cast<std::uint64_t>(end);
        return result;
    }

    if (empty_range) {
        return std::unexpected(
            unsupported("Object has no authoritative script range to locate its lazy marker"));
    }
    const Status script =
        validate_script_stream(package, payload.subspan(static_cast<std::size_t>(start),
                                                        static_cast<std::size_t>(end - start)));
    if (!script) {
        return std::unexpected(script.error());
    }
    result.info.prefix_size = static_cast<std::uint64_t>(start);
    result.info.has_script_block = 1U;
    result.info.script_offset = static_cast<std::uint64_t>(start);
    result.info.script_size = static_cast<std::uint64_t>(end - start);
    const Status marker =
        apply_marker(package, payload, static_cast<std::uint64_t>(end), result.info);
    if (!marker) {
        return std::unexpected(marker.error());
    }
    return result;
}

/** Decodes legacy UE5 1000..1009 exact UClass marker framing. */
ValueResult<ObjectPayloadSnapshot> decode_legacy_exact_uclass(const Package& package,
                                                              const ExportEntry& entry,
                                                              std::span<const std::uint8_t> payload,
                                                              std::string class_path, bool is_cdo) {
    if (is_cdo || entry.has_script_offsets || entry.script_serialization_start_offset != 0 ||
        entry.script_serialization_end_offset != 0) {
        return std::unexpected(
            unsupported("Legacy exact UClass frame has unexpected script offset fields"));
    }
    ObjectPayloadSnapshot result;
    result.info = make_base_info(entry, payload, UASSET_OBJECT_PAYLOAD_EXACT_UCLASS, false);
    result.info.script_has_class_control_gate = 0U;
    result.class_path = std::move(class_path);
    const Status marker = apply_marker(package, payload, 0U, result.info);
    if (!marker) {
        return std::unexpected(marker.error());
    }
    return result;
}

/** Decodes the legacy UE5 1000..1009 exact ordinary UObject base frame. */
ValueResult<ObjectPayloadSnapshot> decode_legacy_object(const Package& package,
                                                        const ExportEntry& entry,
                                                        std::span<const std::uint8_t> payload,
                                                        const std::string& class_path,
                                                        bool is_cdo) {
    if (is_cdo || entry.has_script_offsets || class_path != GObjectPath ||
        !is_exact_core_uobject_class(package, entry.class_index, "Object")) {
        return std::unexpected(
            unsupported("No authoritative bounds or proven legacy exact UObject frame"));
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(payload, true, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, false);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    ObjectPayloadSnapshot result;
    result.info = make_base_info(entry, payload, UASSET_OBJECT_PAYLOAD_OBJECT, false);
    result.class_path = class_path;
    result.info.has_script_block = 1U;
    result.info.script_offset = 0U;
    result.info.script_size = parsed->consumed_size;
    const Status marker = apply_marker(package, payload, parsed->consumed_size, result.info);
    if (!marker) {
        return std::unexpected(marker.error());
    }
    if (result.info.native_tail_size != 0U) {
        return std::unexpected(
            malformed("Unexpected bytes after the exact legacy UObject annotation",
                      result.info.native_tail_offset));
    }
    result.info.native_tail_offset = payload.size();
    return result;
}

} // namespace

ValueResult<ObjectPayloadSnapshot> decode_object_payload(const Package& package,
                                                         std::uint32_t export_index) {
    const std::vector<ExportEntry>& exports = package.exports.entries();
    if (export_index >= exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = exports[export_index];
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(malformed("Export payload is unavailable", 0U));
    }
    if (!package.summary.versions.ue5_at_least(ue5_version::kInitial)) {
        return std::unexpected(
            unsupported("Object payload framing requires a supported UE5 package"));
    }
    std::string class_path;
    ValueResult<uasset_object_payload_family> family = classify_family(package, entry, class_path);
    if (!family) {
        return std::unexpected(family.error());
    }
    const bool is_cdo = (entry.object_flags & GClassDefaultObjectFlag) != 0U;
    ValueResult<ObjectPayloadSnapshot> decoded;
    if (package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
        decoded =
            decode_with_offsets(package, entry, payload, *family, std::move(class_path), is_cdo);
    } else if (*family == UASSET_OBJECT_PAYLOAD_EXACT_UCLASS && !is_cdo) {
        decoded =
            decode_legacy_exact_uclass(package, entry, payload, std::move(class_path), is_cdo);
    } else {
        decoded = decode_legacy_object(package, entry, payload, class_path, is_cdo);
    }
    if (!decoded) {
        return decoded;
    }
    decoded->payload_bytes.assign(payload.begin(), payload.end());
    return decoded;
}

} // namespace libuasset
