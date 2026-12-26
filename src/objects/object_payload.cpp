#include "objects/object_payload.h"

#include <cstddef>
#include <cstdint>
#include <limits>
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
constexpr const char* GEncodeSection = "object-payload-write";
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

/** Builds an invalid-argument encode error. */
Error encode_invalid(const char* message) {
    return make_error(ErrorCategory::invalid_argument, message, GEncodeSection);
}

/** Reports whether all four lazy GUID words are zero. */
bool all_zero_words(const std::array<std::uint32_t, 4>& words) noexcept {
    for (std::uint32_t word : words) {
        if (word != 0U) {
            return false;
        }
    }
    return true;
}

/** Checked size addition for composed payload regions. */
bool checked_add(std::size_t left, std::size_t right, std::size_t& out) noexcept {
    if (right > std::numeric_limits<std::size_t>::max() - left) {
        return false;
    }
    out = left + right;
    return true;
}

/** Resolves the export class path and classifies its documented family. */
ValueResult<ObjectPayloadFamily> classify_family(const Package& package, const ExportEntry& entry,
                                                 std::string& out_path) {
    out_path.clear();
    if (entry.class_index == 0) {
        return ObjectPayloadFamily::exact_uclass;
    }
    ValueResult<std::string> path = resolve_object_path(package, entry.class_index, {});
    if (!path) {
        return std::unexpected(path.error());
    }
    out_path = std::move(*path);
    if (package_ascii_name_equal(out_path, GClassPath)) {
        return is_exact_core_uobject_class(package, entry.class_index, "Class")
                   ? ObjectPayloadFamily::exact_uclass
                   : ObjectPayloadFamily::unknown;
    }
    if (package_ascii_name_equal(out_path, GFieldPath)) {
        return is_exact_core_uobject_class(package, entry.class_index, "Field")
                   ? ObjectPayloadFamily::field
                   : ObjectPayloadFamily::unknown;
    }
    if (package_ascii_name_equal(out_path, GStructPath)) {
        return is_exact_core_uobject_class(package, entry.class_index, "ScriptStruct")
                   ? ObjectPayloadFamily::struct_type
                   : ObjectPayloadFamily::unknown;
    }
    if (package_ascii_name_equal(out_path, GFunctionPath)) {
        return is_exact_core_uobject_class(package, entry.class_index, "Function")
                   ? ObjectPayloadFamily::function
                   : ObjectPayloadFamily::unknown;
    }
    if (package_ascii_name_equal(out_path, GObjectPath)) {
        return is_exact_core_uobject_class(package, entry.class_index, "Object")
                   ? ObjectPayloadFamily::object
                   : ObjectPayloadFamily::unknown;
    }
    if (package_ascii_name_equal(out_path, GBlueprintGeneratedClassPath)) {
        return is_exact_native_class(package, entry.class_index, GEnginePackagePath,
                                     GBlueprintGeneratedClassName)
                   ? ObjectPayloadFamily::class_type
                   : ObjectPayloadFamily::unknown;
    }
    if (package_ascii_name_equal(out_path, GEnumPath)) {
        return is_exact_core_uobject_class(package, entry.class_index, "Enum")
                   ? ObjectPayloadFamily::enum_type
                   : ObjectPayloadFamily::unknown;
    }
    if (package_ascii_name_equal(out_path, GUserDefinedEnumPath)) {
        return is_exact_native_class(package, entry.class_index, GEnginePackagePath,
                                     GUserDefinedEnumName)
                   ? ObjectPayloadFamily::enum_type
                   : ObjectPayloadFamily::unknown;
    }
    const std::size_t separator = out_path.find_last_of(".:");
    const std::string_view class_name = separator == std::string::npos
                                            ? std::string_view(out_path)
                                            : std::string_view(out_path).substr(separator + 1U);
    if (class_name == "Enum" || class_name == "UserDefinedEnum") {
        return ObjectPayloadFamily::enum_type;
    }
    return ObjectPayloadFamily::unknown;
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

/** Initializes common fields of the private framing record. */
ObjectPayloadInfo make_base_info(const ExportEntry& entry, std::span<const std::uint8_t> payload,
                                 ObjectPayloadFamily family, bool is_cdo) {
    ObjectPayloadInfo info{};
    info.family = family;
    info.object_flags = entry.object_flags;
    info.class_ref = entry.class_index;
    info.super_ref = entry.super_index;
    info.template_ref = entry.template_index;
    info.outer_ref = entry.outer_index;
    info.payload_size = payload.size();
    info.is_class_default_object = is_cdo;
    info.script_has_class_control_gate = true;
    info.prefix_offset = 0U;
    return info;
}

/** Fills the marker and trailing segments after a validated marker read. */
Status apply_marker(const Package& package, std::span<const std::uint8_t> payload,
                    std::uint64_t marker_offset, ObjectPayloadInfo& info) {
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
    info.has_lazy_marker = true;
    info.has_lazy_guid = has_guid;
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
                                                       ObjectPayloadFamily family,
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
    result.info.has_script_offset_fields = true;
    result.class_path = std::move(class_path);

    if (family == ObjectPayloadFamily::exact_uclass && !is_cdo) {
        if (!empty_range) {
            return std::unexpected(
                malformed("Exact UClass export must not record a script range", 0U));
        }
        result.info.script_has_class_control_gate = false;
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
        result.info.has_script_block = true;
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
    result.info.has_script_block = true;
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
    result.info = make_base_info(entry, payload, ObjectPayloadFamily::exact_uclass, false);
    result.info.script_has_class_control_gate = false;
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
    result.info = make_base_info(entry, payload, ObjectPayloadFamily::object, false);
    result.class_path = class_path;
    result.info.has_script_block = true;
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
    ValueResult<ObjectPayloadFamily> family = classify_family(package, entry, class_path);
    if (!family) {
        return std::unexpected(family.error());
    }
    const bool is_cdo = (entry.object_flags & GClassDefaultObjectFlag) != 0U;
    ValueResult<ObjectPayloadSnapshot> decoded;
    if (package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
        decoded =
            decode_with_offsets(package, entry, payload, *family, std::move(class_path), is_cdo);
    } else if (*family == ObjectPayloadFamily::exact_uclass && !is_cdo) {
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

Status validate_object_payload_frame(bool has_script, bool include_marker, bool has_lazy_guid,
                                     const std::array<std::uint32_t, 4>& lazy_guid_words,
                                     bool has_prefix) {
    if (has_lazy_guid) {
        if (!include_marker) {
            return std::unexpected(encode_invalid("A lazy GUID requires the lazy marker"));
        }
        if (all_zero_words(lazy_guid_words)) {
            return std::unexpected(encode_invalid("A present lazy GUID must be nonzero"));
        }
    } else if (!all_zero_words(lazy_guid_words)) {
        return std::unexpected(
            encode_invalid("Lazy GUID words must be zero when has_lazy_guid is zero"));
    }
    if (include_marker && !has_script && has_prefix) {
        return std::unexpected(
            encode_invalid("An exact UClass marker frame must start at payload byte zero"));
    }
    return {};
}

ValueResult<std::vector<std::uint8_t>>
compose_object_payload(const Package& package, const ObjectPayloadFrameInput& input) {
    const Status valid =
        validate_object_payload_frame(input.has_script, input.include_marker, input.has_lazy_guid,
                                      input.lazy_guid_words, !input.prefix.empty());
    if (!valid) {
        return std::unexpected(valid.error());
    }
    const std::span<const std::uint8_t> script =
        input.has_script ? input.script : std::span<const std::uint8_t>{};
    if (input.has_script && script.empty()) {
        return std::unexpected(encode_invalid("Encoded property stream is empty"));
    }
    const std::size_t marker_size = input.include_marker ? (input.has_lazy_guid ? 20U : 4U) : 0U;
    std::size_t total = 0U;
    if (!checked_add(input.prefix.size(), script.size(), total) ||
        !checked_add(total, marker_size, total) || !checked_add(total, input.tail.size(), total)) {
        return std::unexpected(encode_invalid("Composed object payload size overflows"));
    }
    std::vector<std::uint8_t> payload;
    payload.reserve(total);
    if (!input.prefix.empty()) {
        payload.insert(payload.end(), input.prefix.begin(), input.prefix.end());
    }
    if (!script.empty()) {
        payload.insert(payload.end(), script.begin(), script.end());
    }
    if (input.include_marker) {
        const bool swapped = package.byte_swapped;
        for (std::uint32_t byte = 0U; byte < 4U; ++byte) {
            const std::uint32_t shift = (swapped ? 3U - byte : byte) * 8U;
            payload.push_back(static_cast<std::uint8_t>((input.has_lazy_guid ? 1U : 0U) >> shift));
        }
        if (input.has_lazy_guid) {
            for (std::size_t word = 0U; word < 4U; ++word) {
                for (std::uint32_t byte = 0U; byte < 4U; ++byte) {
                    const std::uint32_t shift = (swapped ? 3U - byte : byte) * 8U;
                    payload.push_back(
                        static_cast<std::uint8_t>(input.lazy_guid_words[word] >> shift));
                }
            }
        }
    }
    if (!input.tail.empty()) {
        payload.insert(payload.end(), input.tail.begin(), input.tail.end());
    }
    return payload;
}

} // namespace libuasset
