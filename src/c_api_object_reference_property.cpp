#include "libuasset/libuasset_object_reference_property.h"

#include <algorithm>
#include <array>
#include <memory>

#include "c_api_tagged_internal.h"
#include "libuasset/libuasset_object_properties.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {
constexpr const char* GSection = "object-reference-property";
constexpr size_t GReferenceSize = sizeof(int32_t);
// Pin the documented stock package variant; accepting a future library target
// version should not silently broaden this codec.
constexpr int32_t GSupportedLegacy = -9;
constexpr int32_t GSupportedUE4 = 522;
constexpr int32_t GSupportedUE5 = 1018;
constexpr int32_t GSupportedLicensee = 0;

/** One exact typed package-index field and its enclosing export bytes. */
struct Field {
    uint32_t kind;
    size_t offset;
    std::span<const uint8_t> payload;
};

/** Exact shared stock-version gate for both read and mutation entry points. */
Status require_reference_wire(const Package& package) {
    const PackageFileVersion& version = package.summary.versions;
    if (version.legacy_file_version != GSupportedLegacy || version.ue4 != GSupportedUE4 ||
        version.ue5 != GSupportedUE5 || version.licensee != GSupportedLicensee)
        return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                          "Object-reference property requires stock UE5.9",
                                          GSection));
    return {};
}

/** Match the wire tag identity before inspecting the value bytes. */
ValueResult<Field> locate(const Package& package, const lu_tagged_stream_range& range,
                          uint32_t ordinal) {
    const Status supported = require_reference_wire(package);
    if (!supported)
        return std::unexpected(supported.error());
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    if (parsed->stream.root_control_mask != 0)
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Unsupported object-reference root framing", GSection));
    for (const TaggedPropertyTag& other : parsed->stream.properties) {
        if (other.has_unknown_flags)
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "Unknown tag framing in object-reference stream",
                                              GSection));
    }
    if (ordinal >= parsed->stream.properties.size() ||
        parsed->stream.properties[ordinal].terminator)
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid object-reference property ordinal", GSection));

    const TaggedPropertyTag& tag = parsed->stream.properties[ordinal];
    if (!tag.modern || !tag.has_value_bytes || tag.skipped_serialize ||
        tag.has_binary_or_native_serialize || tag.bool_true || tag.has_extensions ||
        tag.array_index < 0 || tag.type_tree.size() != 1)
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Expected a plain modern object-reference tag",
                                          GSection));
    const TypeNameNode& root = tag.type_tree.front();
    if (root.name.number != 0 || !root.children.empty())
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Object-reference tag has unsupported type parameters",
                                          GSection));

    uint32_t kind = 0;
    if (root.name_text == "ObjectProperty")
        kind = LU_OBJECT_REF_PROPERTY_HARD;
    else if (root.name_text == "WeakObjectProperty")
        kind = LU_OBJECT_REF_PROPERTY_WEAK;
    else if (root.name_text == "LazyObjectProperty")
        kind = LU_OBJECT_REF_PROPERTY_LAZY;
    else
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported package-index reference",
                                          GSection));
    if (tag.value_size != GReferenceSize)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Object-reference value must be exactly four bytes",
                                          GSection, tag.value_offset));
    return Field{kind, static_cast<size_t>(range.offset + tag.value_offset), parsed->payload};
}

/** Read one raw field and classify only against the existing package tables. */
lu_status read_value(lu_package* package, const Field& field, lu_object_ref_property_value& value,
                     lu_error* error) {
    BinaryReader reader(field.payload.subspan(field.offset, GReferenceSize),
                        package->package.byte_swapped);
    const Status read = reader.read_i32(value.package_index);
    if (!read)
        return set_error(error, read.error());
    value.property_kind = field.kind;
    const lu_status status = lu_package_classify_reference(
        package, value.package_index, &value.reference_kind, &value.table_index, error);
    if (status != LU_OK)
        return status;
    if (value.reference_kind == LU_REFERENCE_INVALID)
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Stored object-reference index is outside the package tables",
                            GSection);
    return LU_OK;
}
/** Apply one validated field mutation with unchanged script coordinates. */
lu_status replace_value(lu_package& handle, const Field& field, const lu_tagged_stream_range& range,
                        int32_t package_index, lu_error* error) {
    Package& package = handle.package;
    BinaryWriter writer(package.byte_swapped);
    writer.write_i32(package_index);
    std::vector<uint8_t> replacement(field.payload.begin(), field.payload.end());
    std::copy_n(writer.bytes().begin(), GReferenceSize,
                replacement.begin() + static_cast<ptrdiff_t>(field.offset));
    const ExportEntry& entry = package.exports.entries()[range.export_index];
    const Status status = package.set_export_payload(range.export_index, replacement,
                                                     entry.script_serialization_start_offset,
                                                     entry.script_serialization_end_offset);
    return status ? LU_OK : set_error(error, status.error());
}

constexpr size_t GGuidWordCount = 4;
using AnnotationWords = std::array<uint32_t, GGuidWordCount>;

/** One annotation placed by a verified export serializer. The array stores
 * already decoded native-endian words, never textual or raw payload matches. */
struct Annotation {
    AnnotationWords words{};
    bool present = false;
};

constexpr size_t GExportProofLimit = 4096;
constexpr uint64_t GExportProofByteLimit = 8 * 1024 * 1024;
// Charge the 32-bit presence marker and all four optional GUID words for
// every export. This remains an upper bound when CDOs have no marker.
constexpr uint64_t GMaxAnnotationBytes = sizeof(uint32_t) + sizeof(AnnotationWords);

/** Verify holder identity, reject any questionable property framing, and
 * distinguish a proven absent CDO marker from unknown/opaque data. */
lu_status inspect_annotation(lu_package* package, uint32_t index,
                             const lu_tagged_stream_range& holder, Annotation& annotation,
                             lu_error* error) {
    lu_object_property_frame frame{};
    lu_tagged_property_list* list = nullptr;
    lu_error reflected_error{};
    const lu_status reflected =
        lu_package_read_export_properties(package, index, &frame, &list, &reflected_error);
    const std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)>
        owner(list, lu_tagged_property_list_release);
    if (reflected == LU_OK) {
        if (!owner || frame.stream.export_index != index)
            return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                "Reflected export did not provide complete annotation proof",
                                GSection);
        if (index == holder.export_index &&
            (frame.stream.offset != holder.offset || frame.stream.length != holder.length ||
             frame.stream.class_stream != holder.class_stream))
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                "Lazy retarget requires the authoritative holder stream", GSection);
        const uint32_t count = lu_tagged_property_list_count(owner.get());
        for (uint32_t ordinal = 0; ordinal < count; ++ordinal) {
            lu_tagged_property_info property{};
            const lu_status inspected =
                lu_tagged_property_list_get(owner.get(), ordinal, &property, error);
            if (inspected != LU_OK)
                return inspected;
            if (property.has_unknown_flags)
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Unknown tagged framing prevents lazy GUID proof", GSection);
        }
        if (frame.is_class_default_object) {
            if (frame.has_lazy_guid_marker || frame.has_lazy_guid)
                return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                    "Unexpected lazy annotation for a class default object",
                                    GSection);
            return LU_OK; // Proven absent, not an opaque export.
        }
        if (!frame.has_lazy_guid_marker)
            return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                "Ordinary export lacks a proven lazy marker", GSection);
        annotation.present = frame.has_lazy_guid != 0;
        if (annotation.present)
            std::copy_n(frame.lazy_guid_words, annotation.words.size(), annotation.words.begin());
        return LU_OK;
    }

    // This is a separate exact class-identity validator, not an alternative
    // interpretation of a malformed UObject frame or a scan through bytes.
    if (reflected != LU_ERROR_UNSUPPORTED_OPERATION) {
        if (error)
            *error = reflected_error;
        return reflected;
    }
    if (index == holder.export_index)
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Lazy holder lacks a proven reflected root stream", GSection);
    lu_uclass_native_prefix class_prefix{};
    const lu_status exact_class =
        lu_package_get_uclass_native_prefix(package, index, &class_prefix, error);
    if (exact_class == LU_ERROR_UNSUPPORTED_OPERATION)
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "An opaque export prevents a complete lazy GUID inventory", GSection);
    if (exact_class != LU_OK)
        return exact_class;
    annotation.present = class_prefix.has_lazy_guid != 0;
    if (annotation.present)
        std::copy_n(class_prefix.lazy_guid_words, annotation.words.size(),
                    annotation.words.begin());
    return LU_OK;
}

/** Bound all potential parsing before inspecting any holder or target bytes. */
lu_status preflight_lazy_scope(const Package& source, const lu_tagged_stream_range& holder,
                               int32_t target_package_index, lu_error* error) {
    if (holder.length > GExportProofByteLimit)
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Holder script bytes exceed bounded lazy GUID proof", GSection);
    const std::vector<ExportEntry>& entries = source.exports.entries();
    if (entries.size() > GExportProofLimit)
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Export count exceeds bounded lazy GUID proof", GSection);
    if (holder.export_index >= entries.size() ||
        static_cast<size_t>(target_package_index - 1) >= entries.size())
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Lazy holder or target is outside the local export table", GSection);

    // Discovery and typed selection each parse the holder. Charge that extra
    // pass plus an annotation allowance per export before calling either parser.
    uint64_t proof_bytes = holder.length;
    for (const ExportEntry& entry : entries) {
        const int64_t start = entry.script_serialization_start_offset;
        const int64_t end = entry.script_serialization_end_offset;
        if (start < 0 || end < start)
            return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                "Invalid recorded script span in lazy GUID inventory", GSection);
        const uint64_t width = static_cast<uint64_t>(end - start);
        const uint64_t remaining = GExportProofByteLimit - proof_bytes;
        if (width > remaining || GMaxAnnotationBytes > remaining - width)
            return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                "Export frame bytes exceed bounded lazy GUID proof", GSection);
        proof_bytes += width + GMaxAnnotationBytes;
    }

    return LU_OK;
}

/** Certify package-local GUID uniqueness before changing the reference.
 * Ordinary parsing is not tightened: preexisting duplicates remain readable. */
lu_status prove_lazy_targets(lu_package* package, const lu_tagged_stream_range& holder,
                             const Annotation& proven_holder, int32_t old_package_index,
                             int32_t target_package_index, lu_error* error) {
    if (old_package_index < 0)
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Cannot prove the original imported lazy target", GSection);
    const std::vector<ExportEntry>& entries = package->package.exports.entries();
    std::vector<AnnotationWords> words;
    words.reserve(entries.size());
    bool original_known = old_package_index == 0;
    bool target_known = false;
    for (uint32_t index = 0; index < entries.size(); ++index) {
        Annotation annotation{};
        if (index == holder.export_index) {
            annotation = proven_holder; // Already obtained from the exact authoritative observer.
        } else {
            const lu_status scoped = inspect_annotation(package, index, holder, annotation, error);
            if (scoped != LU_OK)
                return scoped;
        }
        if (!annotation.present)
            continue;
        if (annotation.words == AnnotationWords{})
            return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                "Zero lazy GUID cannot prove object identity", GSection);
        words.push_back(annotation.words);
        const int32_t package_index = static_cast<int32_t>(index) + 1;
        if (package_index == old_package_index)
            original_known = true;
        if (package_index == target_package_index)
            target_known = true;
    }
    if (!original_known || !target_known)
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Lazy source and target require preexisting valid annotations",
                            GSection);
    std::sort(words.begin(), words.end());
    if (std::adjacent_find(words.begin(), words.end()) != words.end())
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Duplicate GUIDs prevent a unique local lazy target", GSection);
    return LU_OK;
}

} // namespace

lu_status lu_package_get_object_ref_property(lu_package* package,
                                             const lu_tagged_stream_range* range, uint32_t ordinal,
                                             lu_object_ref_property_value* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing package, range or reference output", GSection);
            const ValueResult<Field> field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            lu_object_ref_property_value value{};
            const lu_status status = read_value(package, *field, value, error);
            if (status == LU_OK)
                *out = value;
            return status;
        },
        GSection);
}

lu_status lu_package_set_object_ref_property(lu_package* package,
                                             const lu_tagged_stream_range* range, uint32_t ordinal,
                                             uint32_t expected_property_kind, int32_t package_index,
                                             lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range ||
                (expected_property_kind != LU_OBJECT_REF_PROPERTY_HARD &&
                 expected_property_kind != LU_OBJECT_REF_PROPERTY_WEAK &&
                 expected_property_kind != LU_OBJECT_REF_PROPERTY_LAZY))
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Invalid package, range or requested reference kind", GSection);
            const ValueResult<Field> field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            if (expected_property_kind != field->kind)
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Requested reference kind does not match its tag", GSection);
            lu_object_ref_property_value original{};
            const lu_status checked = read_value(package, *field, original, error);
            if (checked != LU_OK)
                return checked;
            if (package_index == original.package_index)
                return LU_OK;
            if (field->kind == LU_OBJECT_REF_PROPERTY_LAZY && package_index != 0)
                return tagged_error(
                    error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "A lazy reference can only be cleared; retargeting needs GUID proof", GSection);
            lu_reference_kind replacement_kind = LU_REFERENCE_INVALID;
            int32_t replacement_index = -1;
            const lu_status known = lu_package_classify_reference(
                package, package_index, &replacement_kind, &replacement_index, error);
            if (known != LU_OK)
                return known;
            if (replacement_kind == LU_REFERENCE_INVALID)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Replacement index is outside the same package tables",
                                    GSection);
            return replace_value(*package, *field, *range, package_index, error);
        },
        GSection);
}

lu_status lu_package_retarget_lazy_object_ref_property(lu_package* package,
                                                       const lu_tagged_stream_range* range,
                                                       uint32_t ordinal,
                                                       int32_t target_package_index,
                                                       lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || target_package_index <= 0)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "A positive local lazy target and holder range are required",
                                    GSection);
            const Status version = require_reference_wire(package->package);
            if (!version)
                return set_error(error, version.error());
            const lu_status scope =
                preflight_lazy_scope(package->package, *range, target_package_index, error);
            if (scope != LU_OK)
                return scope;
            Annotation holder_annotation{};
            const lu_status holder =
                inspect_annotation(package, range->export_index, *range, holder_annotation, error);
            if (holder != LU_OK)
                return holder;
            const ValueResult<Field> field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            if (field->kind != LU_OBJECT_REF_PROPERTY_LAZY)
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Expected exact modern LazyObjectProperty", GSection);
            lu_object_ref_property_value current{};
            const lu_status read = read_value(package, *field, current, error);
            if (read != LU_OK)
                return read;
            const lu_status proven =
                prove_lazy_targets(package, *range, holder_annotation, current.package_index,
                                   target_package_index, error);
            if (proven != LU_OK)
                return proven;
            if (current.package_index == target_package_index)
                return LU_OK;
            return replace_value(*package, *field, *range, target_package_index, error);
        },
        GSection, "Unexpected lazy local target proof failure");
}
