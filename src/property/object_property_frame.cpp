// SPDX-License-Identifier: MPL-2.0

#include "property/object_property_frame.h"

#include <string>
#include <string_view>

#include "format/binary_io.h"
#include "package/package_lookup.h"
#include "package/package_object_class.h"
#include "property/tagged_stream_parse.h"

namespace libuasset {

namespace {

// UObject object flags; only this persisted flag distinguishes the two
// supported wrapper sequences. This does not mask or change stored flags.
constexpr std::uint32_t GClassDefaultObject = 0x00000010U;
constexpr const char* GSection = "object-properties";
constexpr std::string_view GEngine = "/Script/Engine";
constexpr std::string_view GNativeClassPath = "/Script/CoreUObject.Class";

enum class ClassFrame { reflected_object, exact_uclass, unknown };

ValueResult<ClassFrame> resolve_class_frame(const Package& package, std::int32_t class_index) {
    // A null class index is the format's representation of an exact UClass,
    // not an ordinary object whose stream can be attempted.
    if (class_index == 0) {
        return ClassFrame::exact_uclass;
    }
    const ImportTable& imports = package.imports;
    const ExportTable& exports = package.exports;
    const PackageIndexClassification reference =
        classify_package_index_for(package, class_index);
    if (!reference.valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Export ClassIndex is out of range", GSection));
    }
    const ValueResult<std::string> path = resolve_object_path(package, class_index, {});
    if (!path) {
        return std::unexpected(path.error());
    }
    if (reference.kind == PackageIndexKind::imported_reference) {
        const ImportEntry& imported_class =
            imports[static_cast<std::size_t>(reference.resolved_index)];
        if (package_ascii_name_equal(*path, GNativeClassPath)) {
            return is_exact_core_uobject_class(package, class_index, "Class")
                       ? ClassFrame::exact_uclass
                       : ClassFrame::unknown;
        }
        const ValueResult<std::string> metaclass_package =
            resolve_name_ref(package, imported_class.class_package);
        const ValueResult<std::string> metaclass_name =
            resolve_name_ref(package, imported_class.class_name);
        if (!metaclass_package) {
            return std::unexpected(metaclass_package.error());
        }
        if (!metaclass_name) {
            return std::unexpected(metaclass_name.error());
        }
        if (path->empty() || path->front() != '/' || path->find('.') == std::string::npos ||
            package.names.is_none(imported_class.object_name)) {
            return ClassFrame::unknown;
        }
        if (package_ascii_name_equal(*metaclass_package, GEngine) &&
            package_ascii_name_equal(*metaclass_name, "BlueprintGeneratedClass")) {
            return ClassFrame::reflected_object;
        }
        const std::size_t separator = path->find_last_of('.');
        const std::string_view package_path = std::string_view(*path).substr(0U, separator);
        const std::string_view class_name = std::string_view(*path).substr(separator + 1U);
        if (is_exact_native_class(package, class_index, package_path, class_name)) {
            return ClassFrame::reflected_object;
        }
    } else if (reference.kind == PackageIndexKind::local_export) {
        const ExportEntry& local_class =
            exports[static_cast<std::size_t>(reference.resolved_index)];
        if (path->empty() || package.names.is_none(local_class.object_name)) {
            return ClassFrame::unknown;
        }
        if (local_class.class_index == 0) {
            return ClassFrame::reflected_object;
        }
        if (local_class.class_index < 0 &&
            (is_exact_core_uobject_class(package, local_class.class_index, "Class") ||
             is_exact_native_class(package, local_class.class_index, GEngine,
                                   "BlueprintGeneratedClass"))) {
            return ClassFrame::reflected_object;
        }
    }
    return ClassFrame::unknown;
}

} // namespace

ValueResult<std::uint64_t> read_lazy_guid_annotation(std::span<const std::uint8_t> payload,
                                                     bool swapped, std::uint64_t end_offset,
                                                     Guid& guid, bool& has_guid) {
    BinaryReader annotation(payload.subspan(static_cast<std::size_t>(end_offset)), swapped);
    bool present = false;
    if (!annotation.read_bool32(present)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Missing or invalid 32-bit UObject lazy GUID marker",
                                          GSection));
    }
    has_guid = present;
    if (present) {
        if (!annotation.read_guid(guid)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Truncated UObject lazy GUID annotation", GSection));
        }
        if (guid == Guid{}) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "UObject lazy GUID annotation is zero", GSection));
        }
    }
    return end_offset + annotation.position();
}

namespace {

ValueResult<ObjectPropertyFrameRead>
read_legacy_native_frame(const Package& source, const ExportEntry& entry, uint32_t export_index) {
    if (!source.summary.versions.ue5_at_least(ue5_version::kInitial) || entry.has_script_offsets ||
        (entry.object_flags & GClassDefaultObject) != 0 ||
        !is_exact_core_uobject_class(source, entry.class_index, "Object")) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "No authoritative bounds or provable legacy native UObject frame", GSection));
    }
    std::span<const std::uint8_t> payload;
    if (!source.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export payload is unavailable", GSection));
    }

    // An exact ordinary UObject has no derived Serialize overrides. In this
    // pre-offset UE5 slice its base stream starts at byte zero, with no prefix
    // and no root control (introduced at 1011). Stop at the first *parsed*
    // None tag, then consume the entire remaining base annotation. No scan.
    const VersionView versions(source.summary.versions, source.summary.custom_versions);
    Diagnostics diagnostics;
    const ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(payload, true, versions, source.names, source.limits,
                                     diagnostics, source.byte_swapped, false);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    ObjectPropertyFrameRead result;
    result.export_index = export_index;
    result.stream_offset = 0;
    result.stream_length = parsed->consumed_size;
    result.class_stream = true;
    result.native_tail_offset = parsed->consumed_size;
    const ValueResult<std::uint64_t> tail =
        read_lazy_guid_annotation(payload, source.byte_swapped, result.native_tail_offset,
                                  result.lazy_guid, result.has_lazy_guid);
    if (!tail) {
        return std::unexpected(tail.error());
    }
    result.native_tail_offset = *tail;
    result.has_lazy_guid_marker = true;
    if (result.native_tail_offset != payload.size()) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_property,
                       "Unexpected bytes after the exact legacy UObject annotation", GSection));
    }
    result.parsed = std::move(*parsed);
    return result;
}

} // namespace

ValueResult<ObjectPropertyFrameRead> read_export_property_frame(const Package& source,
                                                                uint32_t export_index) {
    const ExportTable& exports = source.exports;
    if (export_index >= exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = exports[export_index];
    if (!source.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
        return read_legacy_native_frame(source, entry, export_index);
    }
    if (!entry.has_script_offsets) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Package has no authoritative export script offsets",
                                          GSection));
    }
    const std::int64_t start = entry.script_serialization_start_offset;
    const std::int64_t end = entry.script_serialization_end_offset;
    if (start == 0 && end == 0) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Export has no authoritative tagged script range",
                                          GSection));
    }
    std::span<const std::uint8_t> payload;
    if (!source.get_export_payload(export_index, payload) || start < 0 || end <= start ||
        static_cast<std::uint64_t>(end) > payload.size()) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_property,
                       "Export script bounds do not define a nonempty payload range", GSection));
    }
    const ValueResult<ClassFrame> class_frame = resolve_class_frame(source, entry.class_index);
    if (!class_frame) {
        return std::unexpected(class_frame.error());
    }
    if (*class_frame != ClassFrame::reflected_object) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_operation,
                       *class_frame == ClassFrame::exact_uclass
                           ? "Exact UClass exports do not have a UObject tagged script body"
                           : "The export class cannot be proven to use reflected UObject framing",
                       GSection));
    }
    ObjectPropertyFrameRead result;
    result.export_index = export_index;
    result.stream_offset = static_cast<std::uint64_t>(start);
    result.stream_length = static_cast<std::uint64_t>(end - start);
    result.class_stream = true;
    result.native_tail_offset = static_cast<std::uint64_t>(end);
    const bool is_cdo = (entry.object_flags & GClassDefaultObject) != 0;
    result.is_class_default_object = is_cdo;
    if (!is_cdo) {
        const ValueResult<std::uint64_t> tail =
            read_lazy_guid_annotation(payload, source.byte_swapped, result.native_tail_offset,
                                      result.lazy_guid, result.has_lazy_guid);
        if (!tail) {
            return std::unexpected(tail.error());
        }
        result.native_tail_offset = *tail;
        result.has_lazy_guid_marker = true;
    }
    const VersionView versions(source.summary.versions, source.summary.custom_versions);
    const std::span<const std::uint8_t> bytes =
        payload.subspan(static_cast<std::size_t>(result.stream_offset),
                        static_cast<std::size_t>(result.stream_length));
    const ValueResult<TaggedPropertyStream> parsed =
        parse_exact_tagged_stream(bytes, true, versions, source.names, source.limits,
                                  source.byte_swapped, GSection);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    result.parsed = std::move(*parsed);
    return result;
}

} // namespace libuasset
