// SPDX-License-Identifier: MPL-2.0

#include "objects/object_payload.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "objects/native_object.h"
#include "objects/native_object_wire.h"
#include "objects/object_payload_wire.h"
#include "package/package_export_metadata.h"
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

/** Returns an unset Error with category none. */
Error cleared_error() {
    Error error{};
    error.category = ErrorCategory::none;
    return error;
}

/** Maps an internal framing error category to a structured decode failure. */
ObjectPayloadDecodeFailure failure_from_error(const Error& error) noexcept {
    switch (error.category) {
    case ErrorCategory::invalid_argument:
        return ObjectPayloadDecodeFailure::invalid_argument;
    case ErrorCategory::unsupported_version:
        return ObjectPayloadDecodeFailure::unsupported_version;
    case ErrorCategory::unsupported_operation:
        return ObjectPayloadDecodeFailure::unsupported_layout;
    case ErrorCategory::internal_error:
        return ObjectPayloadDecodeFailure::internal;
    default:
        return ObjectPayloadDecodeFailure::malformed;
    }
}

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

/** Reads and validates the lazy-object GUID marker at a payload offset. */
Status read_lazy_marker(std::span<const std::uint8_t> payload, std::uint64_t offset,
                        bool byte_swapped, std::uint64_t& out_end, bool& out_has_guid,
                        std::uint32_t (&out_words)[4]) {
    constexpr LazyMarkerMessages kMessages{GSection,
                                           "Lazy GUID marker starts beyond payload",
                                           "Missing or malformed lazy GUID marker",
                                           "Truncated lazy GUID annotation",
                                           "Lazy GUID annotation is zero",
                                           true};
    const ValueResult<LazyObjectMarker> marker =
        read_lazy_object_marker(payload, offset, byte_swapped, kMessages);
    if (!marker) {
        return std::unexpected(marker.error());
    }
    out_end = marker->end_offset;
    out_has_guid = marker->has_guid;
    for (std::size_t index = 0U; index < 4U; ++index) {
        out_words[index] = marker->words[index];
    }
    return {};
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

/** Shared load validation of one exact None-terminated script stream. */
struct ScriptStreamValidator {
    /** Logical section recorded on malformed errors. */
    const char* section = GSection;
    /** Package supplying names, versions and limits for the tag parser. */
    const Package* package = nullptr;

    /**
     * Parses stored script bytes and requires an exact None terminator.
     *
     * @param bytes Script bytes copied from the payload archive.
     * @param out_consumed Receives the consumed size instead of enforcing exact length;
     *        null requires the stream to end at its None terminator.
     * @return Empty Status or the parser/termination Error.
     */
    Status validate(std::span<const std::uint8_t> bytes,
                    std::uint64_t* out_consumed = nullptr) const {
        if (out_consumed == nullptr && bytes.empty()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Script stream is empty", section, 0U));
        }
        const VersionView versions(package->summary.versions, package->summary.custom_versions);
        Diagnostics diagnostics;
        ValueResult<TaggedPropertyStream> parsed =
            parse_tagged_property_stream(bytes, true, versions, package->names, package->limits,
                                         diagnostics, package->byte_swapped, false);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        if (out_consumed != nullptr) {
            *out_consumed = parsed->consumed_size;
            return {};
        }
        if (parsed->consumed_size != bytes.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Script stream does not end at the None terminator",
                                              section, bytes.size()));
        }
        return {};
    }
};

/** Load hooks for a script stream framed by authoritative offsets. */
struct BoundedScriptHooks {
    /** Shared exact-None stream validation. */
    ScriptStreamValidator validator;
    /** Archive byte count of the script stream. */
    std::uint64_t size = 0U;
    /** Receives the validated stream size. */
    std::uint64_t* consumed_size = nullptr;

    /**
     * Consumes and validates exactly the stored script range.
     *
     * @param archive Load archive positioned at the script start.
     * @return Empty Status or the range/parser Error.
     */
    Status load_script_stream(LoadArchive& archive) const {
        std::span<const std::uint8_t> bytes;
        const Status read = archive.bytes(bytes, size);
        if (!read) {
            return read;
        }
        const Status valid = validator.validate(bytes);
        if (!valid) {
            return valid;
        }
        if (consumed_size != nullptr) {
            *consumed_size = size;
        }
        return {};
    }
};

/** Load hooks for the legacy exact UObject stream starting at byte zero. */
struct UnboundedScriptHooks {
    /** Shared exact-None stream validation. */
    ScriptStreamValidator validator;
    /** Receives the consumed script size. */
    std::uint64_t* consumed_size = nullptr;

    /**
     * Parses the payload prefix as a complete script-property stream.
     *
     * The legacy exact UObject frame has no stored range, so the stream begins
     * at byte zero and ends at its None terminator; following bytes are the
     * lazy marker and must remain unconsumed.
     *
     * @param archive Load archive positioned at payload byte zero.
     * @return Empty Status or the parser Error.
     */
    Status load_script_stream(LoadArchive& archive) const {
        const std::span<const std::uint8_t> buffer(
            archive.reader().data(), static_cast<std::size_t>(archive.reader().size()));
        std::uint64_t consumed = 0U;
        const Status valid = validator.validate(buffer, &consumed);
        if (!valid) {
            return valid;
        }
        if (consumed > buffer.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Script stream exceeds payload", validator.section,
                                              0U));
        }
        const Status skip = archive.skip(consumed);
        if (!skip) {
            return skip;
        }
        if (consumed_size != nullptr) {
            *consumed_size = consumed;
        }
        return {};
    }
};

/**
 * Loads and validates one object script stream through the shared archive.
 *
 * The stored range is consumed from the archive at the current position; the
 * unbounded legacy form validates the payload prefix and leaves the marker
 * bytes unconsumed.
 *
 * @param archive Load archive positioned at the script stream.
 * @param hooks Bounded or unbounded script validation hooks.
 * @return Empty Status or the range/parser Error.
 */
template <SerializationArchive Archive, typename Hooks>
Status load_script_stream(Archive& archive, const Hooks& hooks) {
    static_assert(Archive::is_loading, "object script streams are validated on load only");
    return hooks.load_script_stream(archive);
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
ValueResult<ObjectPayloadSnapshot>
decode_with_offsets(const Package& package, const ExportEntry& entry,
                    std::span<const std::uint8_t> payload, ObjectPayloadFamily family,
                    std::string class_path, bool is_cdo, ObjectPayloadDecodeFailure& out_failure) {
    if (!entry.has_script_offsets) {
        out_failure = ObjectPayloadDecodeFailure::malformed;
        return std::unexpected(malformed("Package stores script offsets but export has none", 0U));
    }
    const std::int64_t start = entry.script_serialization_start_offset;
    const std::int64_t end = entry.script_serialization_end_offset;
    const bool empty_range = object_payload_wire::script_offset_range_empty(start, end);
    if (!empty_range) {
        if (!object_payload_wire::script_offset_range_valid(start, end, payload.size())) {
            out_failure = ObjectPayloadDecodeFailure::malformed;
            return std::unexpected(malformed("Export script offsets are out of range", 0U));
        }
    }
    ObjectPayloadSnapshot result;
    result.info = make_base_info(entry, payload, family, is_cdo);
    result.info.has_script_offset_fields = true;
    result.class_path = std::move(class_path);

    if (family == ObjectPayloadFamily::exact_uclass && !is_cdo) {
        if (!empty_range) {
            out_failure = ObjectPayloadDecodeFailure::malformed;
            return std::unexpected(
                malformed("Exact UClass export must not record a script range", 0U));
        }
        result.info.script_has_class_control_gate = false;
        const Status marker = apply_marker(package, payload, 0U, result.info);
        if (!marker) {
            out_failure = ObjectPayloadDecodeFailure::malformed;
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
        std::uint64_t consumed = 0U;
        const BoundedScriptHooks hooks{ScriptStreamValidator{GSection, &package},
                                       static_cast<std::uint64_t>(end - start), &consumed};
        BinaryReader reader(payload.subspan(static_cast<std::size_t>(start)), package.byte_swapped);
        LoadArchive archive(reader);
        const Status script = load_script_stream(archive, hooks);
        if (!script) {
            out_failure = failure_from_error(script.error());
            return std::unexpected(script.error());
        }
        result.info.prefix_size = static_cast<std::uint64_t>(start);
        result.info.has_script_block = true;
        result.info.script_offset = static_cast<std::uint64_t>(start);
        result.info.script_size = consumed;
        result.info.native_tail_offset = static_cast<std::uint64_t>(end);
        result.info.native_tail_size = payload.size() - static_cast<std::uint64_t>(end);
        return result;
    }

    if (empty_range) {
        out_failure = ObjectPayloadDecodeFailure::missing_context;
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Object has no authoritative script range to locate its lazy marker", GSection));
    }
    std::uint64_t consumed = 0U;
    const BoundedScriptHooks hooks{ScriptStreamValidator{GSection, &package},
                                   static_cast<std::uint64_t>(end - start), &consumed};
    BinaryReader reader(payload.subspan(static_cast<std::size_t>(start)), package.byte_swapped);
    LoadArchive archive(reader);
    const Status script = load_script_stream(archive, hooks);
    if (!script) {
        out_failure = failure_from_error(script.error());
        return std::unexpected(script.error());
    }
    result.info.prefix_size = static_cast<std::uint64_t>(start);
    result.info.has_script_block = true;
    result.info.script_offset = static_cast<std::uint64_t>(start);
    result.info.script_size = consumed;
    const Status marker =
        apply_marker(package, payload, static_cast<std::uint64_t>(end), result.info);
    if (!marker) {
        out_failure = ObjectPayloadDecodeFailure::malformed;
        return std::unexpected(marker.error());
    }
    return result;
}

/** Decodes legacy UE5 1000..1009 exact UClass marker framing. */
ValueResult<ObjectPayloadSnapshot>
decode_legacy_exact_uclass(const Package& package, const ExportEntry& entry,
                           std::span<const std::uint8_t> payload, std::string class_path,
                           bool is_cdo, ObjectPayloadDecodeFailure& out_failure) {
    if (is_cdo || entry.has_script_offsets || entry.script_serialization_start_offset != 0 ||
        entry.script_serialization_end_offset != 0) {
        out_failure = ObjectPayloadDecodeFailure::unsupported_layout;
        return std::unexpected(
            unsupported("Legacy exact UClass frame has unexpected script offset fields"));
    }
    ObjectPayloadSnapshot result;
    result.info = make_base_info(entry, payload, ObjectPayloadFamily::exact_uclass, false);
    result.info.script_has_class_control_gate = false;
    result.class_path = std::move(class_path);
    const Status marker = apply_marker(package, payload, 0U, result.info);
    if (!marker) {
        out_failure = ObjectPayloadDecodeFailure::malformed;
        return std::unexpected(marker.error());
    }
    return result;
}

/** Decodes the legacy UE5 1000..1009 exact ordinary UObject base frame. */
ValueResult<ObjectPayloadSnapshot> decode_legacy_object(const Package& package,
                                                        const ExportEntry& entry,
                                                        std::span<const std::uint8_t> payload,
                                                        const std::string& class_path, bool is_cdo,
                                                        ObjectPayloadDecodeFailure& out_failure) {
    if (is_cdo || entry.has_script_offsets || class_path != GObjectPath ||
        !is_exact_core_uobject_class(package, entry.class_index, "Object")) {
        out_failure = ObjectPayloadDecodeFailure::unsupported_layout;
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       "No authoritative bounds or proven legacy exact UObject frame", GSection));
    }
    SerializationContext context(
        VersionView(package.summary.versions, package.summary.custom_versions), package.limits);
    BinaryReader reader(payload, package.byte_swapped);
    LoadArchive archive(reader, context);
    std::uint64_t consumed = 0U;
    const UnboundedScriptHooks hooks{ScriptStreamValidator{GSection, &package}, &consumed};
    const Status script = load_script_stream(archive, hooks);
    if (!script) {
        out_failure = failure_from_error(script.error());
        return std::unexpected(script.error());
    }
    ObjectPayloadSnapshot result;
    result.info = make_base_info(entry, payload, ObjectPayloadFamily::object, false);
    result.class_path = class_path;
    result.info.has_script_block = true;
    result.info.script_offset = 0U;
    result.info.script_size = consumed;
    const Status marker = apply_marker(package, payload, consumed, result.info);
    if (!marker) {
        out_failure = ObjectPayloadDecodeFailure::malformed;
        return std::unexpected(marker.error());
    }
    if (result.info.native_tail_size != 0U) {
        out_failure = ObjectPayloadDecodeFailure::malformed;
        return std::unexpected(
            malformed("Unexpected bytes after the exact legacy UObject annotation",
                      result.info.native_tail_offset));
    }
    result.info.native_tail_offset = payload.size();
    return result;
}

} // namespace

ValueResult<ObjectPayloadSnapshot> decode_payload_frame(const Package& package,
                                                        std::uint32_t export_index,
                                                        ObjectPayloadDecodeFailure& out_failure) {
    out_failure = ObjectPayloadDecodeFailure::none;
    const ExportTable& exports = package.exports;
    if (export_index >= exports.size()) {
        out_failure = ObjectPayloadDecodeFailure::invalid_argument;
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = exports[export_index];
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        out_failure = ObjectPayloadDecodeFailure::malformed;
        return std::unexpected(malformed("Export payload is unavailable", 0U));
    }
    if (!package.summary.versions.ue5_at_least(ue5_version::kInitial)) {
        out_failure = ObjectPayloadDecodeFailure::unsupported_version;
        return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                          "Object payload framing requires a supported UE5 package",
                                          GSection));
    }
    std::string class_path;
    ValueResult<ObjectPayloadFamily> family = classify_family(package, entry, class_path);
    if (!family) {
        out_failure = failure_from_error(family.error());
        return std::unexpected(family.error());
    }
    const bool is_cdo = (entry.object_flags & GClassDefaultObjectFlag) != 0U;
    ValueResult<ObjectPayloadSnapshot> decoded;
    if (package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
        decoded = decode_with_offsets(package, entry, payload, *family, std::move(class_path),
                                      is_cdo, out_failure);
    } else if (*family == ObjectPayloadFamily::exact_uclass && !is_cdo) {
        decoded = decode_legacy_exact_uclass(package, entry, payload, std::move(class_path), is_cdo,
                                             out_failure);
    } else {
        decoded = decode_legacy_object(package, entry, payload, class_path, is_cdo, out_failure);
    }
    return decoded;
}

ValueResult<ObjectPayloadSnapshot> decode_object_payload(const Package& package,
                                                         std::uint32_t export_index) {
    ObjectPayloadDecodeFailure failure = ObjectPayloadDecodeFailure::none;
    ValueResult<ObjectPayloadSnapshot> decoded =
        decode_payload_frame(package, export_index, failure);
    if (!decoded) {
        return decoded;
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(malformed("Export payload is unavailable", 0U));
    }
    decoded->payload_bytes.assign(payload.begin(), payload.end());
    return decoded;
}

namespace {

/** Maps a structured decode failure to a framing classification state. */
ExportPayloadState classify_failure(ObjectPayloadDecodeFailure failure) noexcept {
    switch (failure) {
    case ObjectPayloadDecodeFailure::unsupported_version:
    case ObjectPayloadDecodeFailure::unsupported_layout:
        return ExportPayloadState::unsupported_framing;
    case ObjectPayloadDecodeFailure::missing_context:
        return ExportPayloadState::missing_context;
    default:
        return ExportPayloadState::malformed;
    }
}

} // namespace

Status classify_export_payload(const Package& package, std::uint32_t export_index,
                               ExportPayloadState& out_state, ObjectPayloadInfo& out_info,
                               Error& out_detail) {
    const ExportTable& exports = package.exports;
    if (export_index >= exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        out_state = ExportPayloadState::malformed;
        out_detail = malformed("Export payload is unavailable", 0U);
        return {};
    }
    if (payload.empty()) {
        out_state = ExportPayloadState::empty;
        out_detail = cleared_error();
        return {};
    }
    ObjectPayloadDecodeFailure failure = ObjectPayloadDecodeFailure::none;
    ValueResult<ObjectPayloadSnapshot> decoded =
        decode_payload_frame(package, export_index, failure);
    if (!decoded) {
        if (failure == ObjectPayloadDecodeFailure::internal ||
            failure == ObjectPayloadDecodeFailure::invalid_argument) {
            return std::unexpected(decoded.error());
        }
        out_state = classify_failure(failure);
        out_detail = decoded.error();
        return {};
    }
    out_state = decoded->info.native_tail_size != 0U ? ExportPayloadState::decoded_opaque_tail
                                                     : ExportPayloadState::decoded;
    out_detail = cleared_error();
    out_info = decoded->info;
    return {};
}

Status classify_export_native_support(const Package& package, std::uint32_t export_index,
                                      ExportNativeSupport& out_support) {
    const ExportTable& exports = package.exports;
    if (export_index >= exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = exports[export_index];
    if ((entry.object_flags & GClassDefaultObjectFlag) != 0U) {
        out_support = ExportNativeSupport::wrong_frame;
        return {};
    }
    NativeDecodeFailure failure = NativeDecodeFailure::none;
    ValueResult<NativeObjectSnapshot> decoded =
        decode_native_object_classified(package, export_index, failure);
    if (decoded) {
        out_support = ExportNativeSupport::supported;
        return {};
    }
    switch (failure) {
    case NativeDecodeFailure::invalid_argument:
    case NativeDecodeFailure::internal:
        return std::unexpected(decoded.error());
    case NativeDecodeFailure::unsupported_version:
    case NativeDecodeFailure::cdo:
    case NativeDecodeFailure::missing_script_offsets:
    case NativeDecodeFailure::legacy_layout:
        out_support = ExportNativeSupport::wrong_frame;
        return {};
    case NativeDecodeFailure::unsupported_class:
        out_support = ExportNativeSupport::unsupported_class;
        return {};
    case NativeDecodeFailure::malformed:
    case NativeDecodeFailure::none:
        out_support = ExportNativeSupport::malformed;
        return {};
    }
    out_support = ExportNativeSupport::malformed;
    return {};
}

Status validate_object_payload_frame(bool has_script, bool include_marker, bool has_lazy_guid,
                                     const std::array<std::uint32_t, 4>& lazy_guid_words,
                                     bool has_prefix) {
    const bool guid_words_zero = object_payload_wire::lazy_guid_words_all_zero(lazy_guid_words);
    if (has_lazy_guid) {
        if (!include_marker) {
            return std::unexpected(encode_invalid("A lazy GUID requires the lazy marker"));
        }
        if (guid_words_zero) {
            return std::unexpected(encode_invalid("A present lazy GUID must be nonzero"));
        }
    } else if (!guid_words_zero) {
        return std::unexpected(
            encode_invalid("Lazy GUID words must be zero when has_lazy_guid is zero"));
    }
    if (object_payload_wire::exact_uclass_marker_frame(has_script, include_marker) && has_prefix) {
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
    std::span<const std::uint8_t> script;
    if (input.has_script) {
        script = input.script;
    }
    if (input.has_script && script.empty()) {
        return std::unexpected(encode_invalid("Encoded property stream is empty"));
    }
    const std::size_t marker_size =
        input.include_marker ? object_payload_wire::lazy_marker_size(input.has_lazy_guid) : 0U;
    std::size_t total = 0U;
    if (!object_payload_wire::compose_payload_size(input.prefix.size(), script.size(), marker_size,
                                                   input.tail.size(), total)) {
        return std::unexpected(encode_invalid("Composed object payload size overflows"));
    }
    BinaryWriter writer(package.byte_swapped);
    writer.reserve(total);
    SaveArchive archive(writer);
    const Status prefix_write = archive.bytes(input.prefix);
    if (!prefix_write) {
        return std::unexpected(prefix_write.error());
    }
    const Status script_write = archive.bytes(script);
    if (!script_write) {
        return std::unexpected(script_write.error());
    }
    if (input.include_marker) {
        native_wire::LazyMarkerWire marker{};
        marker.present = input.has_lazy_guid;
        marker.guid = Guid{input.lazy_guid_words[0], input.lazy_guid_words[1],
                           input.lazy_guid_words[2], input.lazy_guid_words[3]};
        const Status marker_write =
            object_payload_wire::serialize_lazy_marker(archive, marker, GSection);
        if (!marker_write) {
            return std::unexpected(marker_write.error());
        }
    }
    const Status tail_write = archive.bytes(input.tail);
    if (!tail_write) {
        return std::unexpected(tail_write.error());
    }
    return writer.take_bytes();
}

} // namespace libuasset
