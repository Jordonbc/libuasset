#include <libuasset/libuasset_object_properties.h>

#include <algorithm>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "binary_io.h"
#include "c_api_object_frame_internal.h"
#include "c_api_tagged_internal.h"
#include "package_object_class.h"

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

// UObject object flags; only this persisted flag distinguishes the two
// supported wrapper sequences. This does not mask or change stored flags.
constexpr std::uint32_t kClassDefaultObject = 0x00000010U;
constexpr char kSection[] = "object-properties";
constexpr std::uint8_t GRootClassStream = 1U;
constexpr std::size_t GLazyGuidWordCount = 4U;
constexpr std::size_t GLargestLazyAnnotation =
    sizeof(std::uint32_t) + GLazyGuidWordCount * sizeof(std::uint32_t);
constexpr std::string_view kCoreUObject = "/Script/CoreUObject";
constexpr std::string_view kEngine = "/Script/Engine";
constexpr std::string_view kNativeClassPath = "/Script/CoreUObject.Class";
constexpr std::string_view kBlueprintClassPath = "/Script/Engine.BlueprintGeneratedClass";

enum class ClassFrame { reflected_object, exact_uclass, unknown };

// Path resolution answers where to find an object; it does not establish
// that an import denotes a native class. Require the serialized identity
// as well. Keep the normal OuterIndex/PackageName resolution rules, since
// using an explicit containing package is valid import metadata.
bool is_native_metaclass_import(const Package& package, const ImportEntry& type,
                                std::string_view name) {
    return package_name_is_ascii(package, type.class_package, kCoreUObject) &&
           package_name_is_ascii(package, type.class_name, "Class") &&
           package_name_is_ascii(package, type.object_name, name);
}

ValueResult<ClassFrame> resolve_class_frame(const Package& package, std::int32_t class_index) {
    // A null class index is the format's representation of an exact UClass,
    // not an ordinary object whose stream can be attempted.
    if (class_index == 0) {
        return ClassFrame::exact_uclass;
    }
    const auto& imports = package.imports.entries();
    const auto& exports = package.exports.entries();
    const auto reference = classify_package_index(
        class_index, static_cast<std::int32_t>(exports.size()),
        static_cast<std::int32_t>(imports.size()));
    if (!reference.valid) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Export ClassIndex is out of range", kSection));
    }
    const auto path = resolve_object_path(package, class_index, {});
    if (!path) {
        return std::unexpected(path.error());
    }
    if (reference.kind == PackageIndexKind::imported_reference) {
        const ImportEntry& imported_class = imports[static_cast<std::size_t>(reference.resolved_index)];
        if (package_ascii_name_equal(*path, kNativeClassPath)) {
            return is_native_metaclass_import(package, imported_class, "Class")
                       ? ClassFrame::exact_uclass
                       : ClassFrame::unknown;
        }
        const auto metaclass_package = resolve_name_ref(package, imported_class.class_package);
        const auto metaclass_name = resolve_name_ref(package, imported_class.class_name);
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
        if ((package_ascii_name_equal(*metaclass_package, kCoreUObject) && package_ascii_name_equal(*metaclass_name, "Class")) ||
            (package_ascii_name_equal(*metaclass_package, kEngine) &&
             package_ascii_name_equal(*metaclass_name, "BlueprintGeneratedClass"))) {
            return ClassFrame::reflected_object;
        }
    } else if (reference.kind == PackageIndexKind::local_export) {
        const ExportEntry& local_class = exports[static_cast<std::size_t>(reference.resolved_index)];
        if (path->empty() || package.names.is_none(local_class.object_name)) {
            return ClassFrame::unknown;
        }
        if (local_class.class_index == 0) {
            return ClassFrame::reflected_object;
        }
        if (local_class.class_index < 0) {
            const auto metaclass = resolve_object_path(package, local_class.class_index, {});
            if (!metaclass) {
                return std::unexpected(metaclass.error());
            }
            const ImportEntry* imported_class = package_import_at(package, local_class.class_index);
            if (imported_class &&
                ((package_ascii_name_equal(*metaclass, kNativeClassPath) &&
                  is_native_metaclass_import(package, *imported_class, "Class")) ||
                 (package_ascii_name_equal(*metaclass, kBlueprintClassPath) &&
                  is_native_metaclass_import(package, *imported_class, "BlueprintGeneratedClass")))) {
                return ClassFrame::reflected_object;
            }
        }
    }
    return ClassFrame::unknown;
}

lu_status bad_frame(lu_error* error, const char* reason) noexcept {
    return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY, reason, kSection);
}

lu_status read_lazy_annotation(std::span<const std::uint8_t> payload, bool swapped,
                               std::uint64_t& end_offset, std::uint8_t& has_guid,
                               std::uint32_t (&guid_words)[4], lu_error* error) {
    BinaryReader annotation(payload.subspan(static_cast<std::size_t>(end_offset)), swapped);
    bool present = false;
    if (!annotation.read_bool32(present)) {
        return bad_frame(error, "Missing or invalid 32-bit UObject lazy GUID marker");
    }
    if (present) {
        Guid guid;
        if (!annotation.read_guid(guid)) {
            return bad_frame(error, "Truncated UObject lazy GUID annotation");
        }
        if (guid == Guid{}) {
            return bad_frame(error, "UObject lazy GUID annotation is zero");
        }
        guid_words[0] = guid.a;
        guid_words[1] = guid.b;
        guid_words[2] = guid.c;
        guid_words[3] = guid.d;
    }
    has_guid = present;
    end_offset += annotation.position();
    return LU_OK;
}

/** Prove an exact pre-offset native UObject and parse its script once. */
lu_status parse_legacy_native_frame(const Package& source, const ExportEntry& entry,
                                    std::uint32_t export_index,
                                    std::optional<std::uint64_t> maximum_stream_bytes,
                                    FramedTaggedExport& out, lu_error* error) {
    if (!source.summary.versions.ue5_at_least(ue5_version::kInitial) || entry.has_script_offsets ||
        (entry.object_flags & kClassDefaultObject) != 0 ||
        !is_exact_core_uobject_class(source, entry.class_index, "Object")) {
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "No authoritative bounds or provable legacy native UObject frame",
                            kSection);
    }
    std::span<const std::uint8_t> payload;
    if (!source.get_export_payload(export_index, payload)) {
        return bad_frame(error, "Export payload is unavailable");
    }

    // This exact legacy class has no native tail. A payload even one byte
    // larger than the script budget plus its largest possible lazy annotation
    // cannot be a valid in-budget script; reject it before starting a parser.
    if (maximum_stream_bytes && payload.size() > *maximum_stream_bytes &&
        payload.size() - *maximum_stream_bytes > GLargestLazyAnnotation) {
        return tagged_value_stream_limit_error(error);
    }

    // An exact ordinary UObject has no derived Serialize overrides. In this
    // pre-offset UE5 slice its base stream starts at byte zero, with no prefix
    // and no root control (introduced at 1011). Stop at the first *parsed*
    // None tag, then consume the entire remaining base annotation. No scan.
    const VersionView versions(source.summary.versions, source.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(payload, true, versions, source.names, ParseLimits{},
                                     diagnostics, source.byte_swapped, false);
    if (!parsed) {
        return set_error(error, parsed.error());
    }
    lu_object_property_frame result{};
    result.struct_size = sizeof(result);
    result.stream = {0, parsed->consumed_size, export_index, GRootClassStream};
    result.native_tail_offset = parsed->consumed_size;
    if (const lu_status status =
            read_lazy_annotation(payload, source.byte_swapped, result.native_tail_offset,
                                 result.has_lazy_guid, result.lazy_guid_words, error);
        status != LU_OK) {
        return status;
    }
    result.has_lazy_guid_marker = true;
    if (result.native_tail_offset != payload.size()) {
        return bad_frame(error, "Unexpected bytes after the exact legacy UObject annotation");
    }
    if (maximum_stream_bytes && result.stream.length > *maximum_stream_bytes) {
        return tagged_value_stream_limit_error(error);
    }
    out = FramedTaggedExport{result, {payload, std::move(*parsed)}};
    return LU_OK;
}

/** Preserve the original uncapped legacy tag-list API and its ownership. */
lu_status read_legacy_native_frame(const Package& source, const ExportEntry& entry,
                                   std::uint32_t export_index,
                                   lu_object_property_frame* out_frame,
                                   lu_tagged_property_list** out_list, lu_error* error) {
    FramedTaggedExport result;
    const lu_status framed = parse_legacy_native_frame(source, entry, export_index, std::nullopt,
                                                       result, error);
    if (framed != LU_OK) {
        return framed;
    }
    lu_tagged_property_list* list = nullptr;
    const lu_status copied = snapshot_tagged_properties(result.parsed.stream, result.frame.stream.offset,
                                                        &list, error);
    if (copied != LU_OK) {
        return copied;
    }
    *out_frame = result.frame;
    *out_list = list;
    return LU_OK;
}

/** Validate stored modern framing without allocating a tag list or parser. */
lu_status read_stored_uobject_frame(
    const Package& source, std::uint32_t export_index,
    std::optional<std::uint64_t> maximum_stream_bytes, lu_object_property_frame& out,
    lu_error* error) {
    const std::vector<ExportEntry>& exports = source.exports.entries();
    if (export_index >= exports.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Export index is out of range",
                            kSection);
    }
    const ExportEntry& entry = exports[export_index];
    if (!source.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "This value API requires a stored UE5 script range", kSection);
    }
    if (!entry.has_script_offsets) {
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Package has no authoritative export script offsets", kSection);
    }
    const std::int64_t start = entry.script_serialization_start_offset;
    const std::int64_t end = entry.script_serialization_end_offset;
    if (start == 0 && end == 0) {
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Export has no authoritative tagged script range", kSection);
    }
    std::span<const std::uint8_t> payload;
    if (!source.get_export_payload(export_index, payload) || start < 0 || end <= start ||
        static_cast<std::uint64_t>(end) > payload.size()) {
        return bad_frame(error, "Export script bounds do not define a nonempty payload range");
    }
    const std::uint64_t stream_bytes = static_cast<std::uint64_t>(end - start);
    if (maximum_stream_bytes && stream_bytes > *maximum_stream_bytes) {
        return tagged_value_stream_limit_error(error);
    }
    const ValueResult<ClassFrame> class_frame = resolve_class_frame(source, entry.class_index);
    if (!class_frame) {
        return set_error(error, class_frame.error());
    }
    if (*class_frame != ClassFrame::reflected_object) {
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            *class_frame == ClassFrame::exact_uclass
                                ? "Exact UClass exports do not have a UObject tagged script body"
                                : "The export class cannot be proven to use reflected UObject framing",
                            kSection);
    }
    lu_object_property_frame frame{};
    frame.struct_size = sizeof(frame);
    frame.stream.offset = static_cast<std::uint64_t>(start);
    frame.stream.length = stream_bytes;
    frame.stream.export_index = export_index;
    // UObject scripts are owned by a UClass even when the export is not a
    // UClass object. The existing parser applies the 1011 root-byte gate.
    frame.stream.class_stream = GRootClassStream;
    frame.native_tail_offset = static_cast<std::uint64_t>(end);
    const bool is_cdo = (entry.object_flags & kClassDefaultObject) != 0;
    frame.is_class_default_object = is_cdo;
    if (!is_cdo) {
        if (const lu_status status =
                read_lazy_annotation(payload, source.byte_swapped, frame.native_tail_offset,
                                     frame.has_lazy_guid, frame.lazy_guid_words, error);
            status != LU_OK) {
            return status;
        }
        frame.has_lazy_guid_marker = true;
    }
    out = frame;
    return LU_OK;
}

} // namespace

lu_status libuasset::c_api_detail::tagged_value_stream_limit_error(lu_error* error) noexcept {
    return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                        "Tagged stream exceeds the bounded decode stream size", "property-value");
}

lu_status libuasset::c_api_detail::read_bounded_uobject_frame(
    const Package& source, std::uint32_t export_index, std::uint64_t maximum_stream_bytes,
    FramedTaggedExport& out, lu_error* error) {
    return guard_tagged_operation(error, [&]() -> lu_status {
        if (!source.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
            const std::vector<ExportEntry>& exports = source.exports.entries();
            if (export_index >= exports.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Export index is out of range",
                                    kSection);
            }
            return parse_legacy_native_frame(source, exports[export_index], export_index,
                                             maximum_stream_bytes, out, error);
        }

        lu_object_property_frame frame{};
        const lu_status framed =
            read_stored_uobject_frame(source, export_index, maximum_stream_bytes, frame, error);
        if (framed != LU_OK) {
            return framed;
        }
        ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(source, frame.stream);
        if (!parsed) {
            return set_error(error, parsed.error());
        }
        out = FramedTaggedExport{frame, std::move(*parsed)};
        return LU_OK;
    }, kSection, "Unexpected object framing error");
}

lu_status lu_package_read_export_properties(lu_package* package, std::uint32_t export_index,
                                            lu_object_property_frame* out_frame,
                                            lu_tagged_property_list** out_list, lu_error* error) {
    return guard_tagged_operation(error, [&]() -> lu_status {
        if (!package || !out_frame || !out_list) {
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                "Package, frame output and list output are required", kSection);
        }
        const Package& source = package->package;
        if (!source.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
            const std::vector<ExportEntry>& exports = source.exports.entries();
            if (export_index >= exports.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Export index is out of range",
                                    kSection);
            }
            return read_legacy_native_frame(source, exports[export_index], export_index, out_frame,
                                            out_list, error);
        }
        lu_object_property_frame frame{};
        const lu_status status =
            read_stored_uobject_frame(source, export_index, std::nullopt, frame, error);
        if (status != LU_OK) {
            return status;
        }
        lu_tagged_property_list* list = nullptr;
        // Parse exactly once through the same exact-None validator used by
        // existing enumeration. Do not search or try another stream shape.
        if (const lu_status rc = lu_package_read_tagged_properties(package, &frame.stream, &list, error);
            rc != LU_OK) {
            return rc;
        }
        *out_frame = frame;
        *out_list = list;
        return LU_OK;
    }, kSection, "Unexpected object framing error");
}

lu_status lu_package_get_uclass_native_prefix(lu_package* package, std::uint32_t export_index,
                                              lu_uclass_native_prefix* out_prefix,
                                              lu_error* error) {
    return guard_tagged_operation(error, [&]() -> lu_status {
        if (!package || !out_prefix) {
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                "Package and class prefix output are required", kSection);
        }
        const Package& source = package->package;
        const auto& exports = source.exports.entries();
        if (export_index >= exports.size()) {
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Export index is out of range",
                                kSection);
        }
        const auto& entry = exports[export_index];
        if (!source.summary.versions.ue5_at_least(ue5_version::kInitial) ||
            (entry.object_flags & kClassDefaultObject) != 0 ||
            (entry.class_index != 0 &&
             !is_exact_core_uobject_class(source, entry.class_index, "Class"))) {
            return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                "Export is not a proven native UE5 UClass object", kSection);
        }
        const auto has_offsets =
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
        lu_uclass_native_prefix prefix{};
        prefix.struct_size = sizeof(prefix);
        const auto status = read_lazy_annotation(payload, source.byte_swapped,
                                                 prefix.native_tail_offset, prefix.has_lazy_guid,
                                                 prefix.lazy_guid_words, error);
        if (status != LU_OK) {
            return status;
        }
        *out_prefix = prefix;
        return LU_OK;
    }, kSection, "Unexpected UClass prefix error");
}
