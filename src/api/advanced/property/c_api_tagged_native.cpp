#include <libuasset/advanced/property/tagged_native.h>

#include <algorithm>
#include <array>
#include <span>
#include <string_view>

#include "api/common/c_api_tagged_internal.h"
#include "property/tagged_stock_struct.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "tagged-native-struct";
constexpr size_t GMaxWireSize = sizeof(lu_native_geometry_value::value.matrix_row_major);

/** Whitelisted exact stored FName roots; no inference by declared byte count.
 */
struct NativeType {
    std::string_view name;
    uint32_t kind;
};

constexpr NativeType GFloatTypes[] = {{"Vector", LU_FLOAT_STRUCT_VECTOR},
                                      {"Vector3f", LU_FLOAT_STRUCT_VECTOR3F},
                                      {"Vector2D", LU_FLOAT_STRUCT_VECTOR2D},
                                      {"FVector2D", LU_FLOAT_STRUCT_VECTOR2D},
                                      {"Vector2d", LU_FLOAT_STRUCT_VECTOR2D},
                                      {"FVector2d", LU_FLOAT_STRUCT_VECTOR2D},
                                      {"Vector2f", LU_FLOAT_STRUCT_VECTOR2F},
                                      {"FVector2f", LU_FLOAT_STRUCT_VECTOR2F},
                                      {"Vector4", LU_FLOAT_STRUCT_VECTOR4},
                                      {"FVector4", LU_FLOAT_STRUCT_VECTOR4},
                                      {"Vector4d", LU_FLOAT_STRUCT_VECTOR4},
                                      {"FVector4d", LU_FLOAT_STRUCT_VECTOR4},
                                      {"Vector4f", LU_FLOAT_STRUCT_VECTOR4F},
                                      {"FVector4f", LU_FLOAT_STRUCT_VECTOR4F},
                                      {"Quat", LU_FLOAT_STRUCT_QUAT},
                                      {"Quat4f", LU_FLOAT_STRUCT_QUAT4F},
                                      {"LinearColor", LU_FLOAT_STRUCT_LINEAR_COLOR},
                                      {"FLinearColor", LU_FLOAT_STRUCT_LINEAR_COLOR},
                                      {"Rotator", LU_FLOAT_STRUCT_ROTATOR},
                                      {"Rotator3d", LU_FLOAT_STRUCT_ROTATOR},
                                      {"FRotator", LU_FLOAT_STRUCT_ROTATOR},
                                      {"FRotator3d", LU_FLOAT_STRUCT_ROTATOR},
                                      {"Rotator3f", LU_FLOAT_STRUCT_ROTATOR3F},
                                      {"FRotator3f", LU_FLOAT_STRUCT_ROTATOR3F}};
constexpr NativeType GGeometryTypes[] = {{"Matrix", LU_NATIVE_MATRIX},
                                         {"Matrix44f", LU_NATIVE_MATRIX44F},
                                         {"Box", LU_NATIVE_BOX},
                                         {"Box3f", LU_NATIVE_BOX3F}};
constexpr NativeType GShapeTypes[] = {{"Plane", LU_NATIVE_SHAPE_PLANE},
                                      {"Plane4d", LU_NATIVE_SHAPE_PLANE},
                                      {"Plane4f", LU_NATIVE_SHAPE_PLANE4F},
                                      {"FPlane", LU_NATIVE_SHAPE_PLANE},
                                      {"FPlane4d", LU_NATIVE_SHAPE_PLANE},
                                      {"FPlane4f", LU_NATIVE_SHAPE_PLANE4F},
                                      {"TwoVectors", LU_NATIVE_SHAPE_TWO_VECTORS},
                                      {"FTwoVectors", LU_NATIVE_SHAPE_TWO_VECTORS},
                                      {"Sphere", LU_NATIVE_SHAPE_SPHERE},
                                      {"Sphere3d", LU_NATIVE_SHAPE_SPHERE},
                                      {"Sphere3f", LU_NATIVE_SHAPE_SPHERE3F},
                                      {"FSphere", LU_NATIVE_SHAPE_SPHERE},
                                      {"FSphere3d", LU_NATIVE_SHAPE_SPHERE},
                                      {"FSphere3f", LU_NATIVE_SHAPE_SPHERE3F},
                                      {"Ray", LU_NATIVE_SHAPE_RAY},
                                      {"Ray3d", LU_NATIVE_SHAPE_RAY},
                                      {"Ray3f", LU_NATIVE_SHAPE_RAY3F},
                                      {"FRay", LU_NATIVE_SHAPE_RAY},
                                      {"FRay3d", LU_NATIVE_SHAPE_RAY},
                                      {"FRay3f", LU_NATIVE_SHAPE_RAY3F}};
constexpr NativeType GCoreTypes[] = {{"Guid", LU_CORE_GUID},
                                     {"Color", LU_CORE_COLOR},
                                     {"DateTime", LU_CORE_DATETIME},
                                     {"Timespan", LU_CORE_TIMESPAN},
                                     {"FrameNumber", LU_CORE_FRAME_NUMBER},
                                     {"IntPoint", LU_CORE_INT_POINT},
                                     {"FIntPoint", LU_CORE_INT_POINT},
                                     {"IntVector", LU_CORE_INT_VECTOR},
                                     {"FIntVector", LU_CORE_INT_VECTOR},
                                     {"IntVector4", LU_CORE_INT_VECTOR4},
                                     {"FIntVector4", LU_CORE_INT_VECTOR4}};

/** Fixed native kinds have no precision or file-version parameter. */
struct CoreFormat {
    uint32_t kind;
    uint8_t swapped;
};

/** Verified metadata of exactly one native value within its export. */
struct Field {
    std::span<const uint8_t> payload;
    uint32_t kind;
    size_t offset;
    size_t size;
};

/** Reject ambiguous identity or unsupported flags while preserving raw bytes.
 */
ValueResult<Field> locate_field(const Package& package, const lu_tagged_stream_range& outer,
                                uint32_t ordinal, std::span<const NativeType> types,
                                bool allow_legacy) {
    if (!allow_legacy &&
        !package.summary.versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName))
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Native tagged access requires complete-type tags",
                                          GSection));
    if (!package.summary.versions.ue4_at_least(ue4_version::kNativeImmutableStructs))
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Native core struct serialization requires UE4 version 466 or newer", GSection));
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package, outer);
    if (!parsed) {
        Error error = parsed.error();
        if (error.category == ErrorCategory::malformed_structure)
            error.category = ErrorCategory::malformed_property;
        return std::unexpected(std::move(error));
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property ordinal outside the tagged stream", GSection));
    const TaggedPropertyTag& tag = tags[ordinal];
    if (tag.array_index < 0)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Native struct property array index is negative",
                                          GSection));
    const bool native_value = tag.modern ? tag.has_binary_or_native_serialize : allow_legacy;
    if (!understood_struct_framing(parsed->stream) || !tag.has_value_bytes || !native_value ||
        unsupported_stock_struct_semantics(tag))
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Property is not an understood native struct value",
                                          GSection));
    const std::string_view name = stock_struct_identity(tag);
    for (const NativeType& type : types) {
        const bool matches =
            tag.modern ? name == type.name : stock_struct_named(package.names, tag, type.name);
        if (matches)
            return Field{parsed->payload, type.kind,
                         static_cast<size_t>(outer.offset + tag.value_offset),
                         static_cast<size_t>(tag.value_size)};
    }
    return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                      "Unsupported native stock struct identity", GSection));
}

/** Copy exact input archive context into the appropriate direct codec format.
 */
template <typename Format> Format format_for(const Package& package, uint32_t kind) noexcept {
    return {kind, package.summary.versions.ue4, package.summary.versions.ue5,
            static_cast<uint32_t>(package.byte_swapped)};
}

template <> CoreFormat format_for<CoreFormat>(const Package& package, uint32_t kind) noexcept {
    return {kind, static_cast<uint8_t>(package.byte_swapped)};
}

lu_status core_decode(const CoreFormat* format, const uint8_t* data, size_t size,
                      lu_core_struct_value* out, lu_error* error) {
    return lu_core_struct_decode(format->kind, format->swapped, data, size, out, error);
}

lu_status core_wire_size(const CoreFormat* format, size_t* out, lu_error* error) {
    const size_t size = lu_core_struct_wire_size(format->kind);
    if (size == 0)
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION, "Unknown native core layout",
                            GSection);
    *out = size;
    return LU_OK;
}

lu_status core_encode(const CoreFormat* format, const lu_core_struct_value* value, uint8_t* bytes,
                      size_t size, lu_error* error) {
    if (format->kind != value->kind)
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Core value kind does not match tag",
                            GSection);
    return lu_core_struct_encode(value, format->swapped, bytes, size, error);
}

/** The raw native decoder enforces the selected codec's exact width. */
template <typename Format, typename Value>
lu_status
read_property(lu_package* package, const lu_tagged_stream_range* range, uint32_t ordinal,
              Value* out, lu_error* error, std::span<const NativeType> types, bool allow_legacy,
              lu_status (*decode)(const Format*, const uint8_t*, size_t, Value*, lu_error*)) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing package, stream or output", GSection);
            const ValueResult<Field> field =
                locate_field(package->package, *range, ordinal, types, allow_legacy);
            if (!field)
                return set_error(error, field.error());
            const Format format = format_for<Format>(package->package, field->kind);
            return decode(&format, field->payload.data() + field->offset, field->size, out, error);
        },
        GSection);
}

/** Check exact source width and stage the replacement before any package
 * mutation. */
template <typename Format, typename Value>
lu_status
write_property(lu_package* package, const lu_tagged_stream_range* range, uint32_t ordinal,
               const Value* value, lu_error* error, std::span<const NativeType> types,
               bool allow_legacy, lu_status (*wire_size)(const Format*, size_t*, lu_error*),
               lu_status (*encode)(const Format*, const Value*, uint8_t*, size_t, lu_error*)) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !value)
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Missing package, stream or value", GSection);
            const ValueResult<Field> field =
                locate_field(package->package, *range, ordinal, types, allow_legacy);
            if (!field)
                return set_error(error, field.error());
            const Format format = format_for<Format>(package->package, field->kind);
            size_t expected = 0;
            const lu_status known_size = wire_size(&format, &expected, error);
            if (known_size != LU_OK)
                return known_size;
            if (field->size != expected || expected > GMaxWireSize)
                return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                    "Native struct property has incorrect wire length", GSection);
            std::array<uint8_t, GMaxWireSize> bytes{};
            const lu_status encoded = encode(&format, value, bytes.data(), expected, error);
            if (encoded != LU_OK)
                return encoded;

            const std::span<const uint8_t> old = field->payload.subspan(field->offset, expected);
            if (std::equal(old.begin(), old.end(), bytes.begin()))
                return LU_OK;
            std::vector<uint8_t> replacement(field->payload.begin(), field->payload.end());
            std::copy_n(bytes.data(), expected, replacement.data() + field->offset);
            const ExportEntry& entry = package->package.exports.entries()[range->export_index];
            const Status applied = package->package.set_export_payload(
                range->export_index, replacement, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset);
            return applied ? LU_OK : set_error(error, applied.error());
        },
        GSection);
}

} // namespace

lu_status lu_package_get_native_float_struct_property(lu_package* package,
                                                      const lu_tagged_stream_range* range,
                                                      uint32_t ordinal, lu_float_struct_value* out,
                                                      lu_error* error) {
    return read_property(package, range, ordinal, out, error, GFloatTypes, true,
                         lu_float_struct_decode);
}

lu_status lu_package_set_native_float_struct_property(lu_package* package,
                                                      const lu_tagged_stream_range* range,
                                                      uint32_t ordinal,
                                                      const lu_float_struct_value* value,
                                                      lu_error* error) {
    return write_property(package, range, ordinal, value, error, GFloatTypes, true,
                          lu_float_struct_wire_size, lu_float_struct_encode);
}

lu_status lu_package_get_native_geometry_property(lu_package* package,
                                                  const lu_tagged_stream_range* range,
                                                  uint32_t ordinal, lu_native_geometry_value* out,
                                                  lu_error* error) {
    return read_property(package, range, ordinal, out, error, GGeometryTypes, false,
                         lu_native_geometry_decode);
}

lu_status lu_package_set_native_geometry_property(lu_package* package,
                                                  const lu_tagged_stream_range* range,
                                                  uint32_t ordinal,
                                                  const lu_native_geometry_value* value,
                                                  lu_error* error) {
    return write_property(package, range, ordinal, value, error, GGeometryTypes, false,
                          lu_native_geometry_wire_size, lu_native_geometry_encode);
}

lu_status lu_package_get_native_shape_property(lu_package* package,
                                               const lu_tagged_stream_range* range,
                                               uint32_t ordinal, lu_native_shape_value* out,
                                               lu_error* error) {
    return read_property(package, range, ordinal, out, error, GShapeTypes, true,
                         lu_native_shape_decode);
}

lu_status lu_package_set_native_shape_property(lu_package* package,
                                               const lu_tagged_stream_range* range,
                                               uint32_t ordinal, const lu_native_shape_value* value,
                                               lu_error* error) {
    return write_property(package, range, ordinal, value, error, GShapeTypes, true,
                          lu_native_shape_wire_size, lu_native_shape_encode);
}

lu_status lu_package_get_native_core_struct_property(lu_package* package,
                                                     const lu_tagged_stream_range* range,
                                                     uint32_t ordinal, lu_core_struct_value* out,
                                                     lu_error* error) {
    return read_property(package, range, ordinal, out, error, GCoreTypes, true, core_decode);
}

lu_status lu_package_set_native_core_struct_property(lu_package* package,
                                                     const lu_tagged_stream_range* range,
                                                     uint32_t ordinal,
                                                     const lu_core_struct_value* value,
                                                     lu_error* error) {
    return write_property(package, range, ordinal, value, error, GCoreTypes, true, core_wire_size,
                          core_encode);
}
