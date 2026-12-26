#ifndef LIBUASSET_ADVANCED_PROPERTY_TAGGED_NATIVE_H
#define LIBUASSET_ADVANCED_PROPERTY_TAGGED_NATIVE_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/core_struct.h>
#include <libuasset/advanced/property/native_geometry.h>
#include <libuasset/advanced/property/native_shapes.h>
#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Read one already framed native StructProperty by ordinal (excluding None).
 * A range returned by uasset_package_read_export_properties is valid input.
 * This overload accepts exact stock CoreUObject Vector, Vector3f, Quat,
 * Quat4f, Vector2D/Vector2d, Vector2f, Vector4/Vector4d, Vector4f,
 * LinearColor, Rotator/FRotator aliases and Rotator3f/FRotator3f tags in
 * modern complete-type streams (UE5 >= 1012) or legacy StructProperty tag
 * streams (< 1012 with a zero legacy StructGuid). The stored type tree or
 * legacy StructName, native mode/flag, archive byte order and exact byte
 * length (including pre-LWC float widths) are checked. No basename guessing,
 * custom GUID matching or variant conversion. A bad range/index returns
 * INVALID_ARGUMENT, wrong size returns MALFORMED_PROPERTY, and unsupported
 * type/flags return UNSUPPORTED_OPERATION. out remains unchanged on any
 * failure. error may be NULL. */
UASSET_API uasset_status uasset_package_get_native_float_struct_property(uasset_package* package,
                                                             const uasset_tagged_stream_range* range,
                                                             uint32_t ordinal,
                                                             uasset_float_struct_value* out,
                                                             uasset_error* error);

/** Replace exactly one existing native float-struct value (Vector, Quat,
 * Vector2D/Vector2f, Vector4/Vector4f, LinearColor, Rotator/FRotator families).
 * Kind and width must match the on-disk type and tag generation rules of the
 * matching read. No tags, metadata, lengths, adjacent values or bytes outside
 * the stream are modified. On failure no mutation occurs. Persist with the
 * normal package writer. error may be NULL. */
UASSET_API uasset_status uasset_package_set_native_float_struct_property(uasset_package* package,
                                                             const uasset_tagged_stream_range* range,
                                                             uint32_t ordinal,
                                                             const uasset_float_struct_value* value,
                                                             uasset_error* error);

/** Same exact-range read contract for stock Matrix, Matrix44f, Box and
 * Box3f tags. Box validity is the raw final byte. error may be NULL. */
UASSET_API uasset_status uasset_package_get_native_geometry_property(uasset_package* package,
                                                         const uasset_tagged_stream_range* range,
                                                         uint32_t ordinal,
                                                         uasset_native_geometry_value* out,
                                                         uasset_error* error);

/** Same fixed-length edit contract for stock matrix/box properties.
 * No implicit precision conversion, transposition or validity normalization.
 * On failure no mutation occurs. error may be NULL. */
UASSET_API uasset_status uasset_package_set_native_geometry_property(uasset_package* package,
                                                         const uasset_tagged_stream_range* range,
                                                         uint32_t ordinal,
                                                         const uasset_native_geometry_value* value,
                                                         uasset_error* error);

/** Same exact-range read contract for stock Plane/Plane4f, TwoVectors,
 * Sphere/Sphere3f and Ray/Ray3f tags in modern complete-type streams or legacy
 * StructProperty tag streams with zero legacy StructGuid. LWC width gates follow
 * the package versions; float-suffixed variants stay binary32. error may be
 * NULL. */
UASSET_API uasset_status uasset_package_get_native_shape_property(uasset_package* package,
                                                      const uasset_tagged_stream_range* range,
                                                      uint32_t ordinal, uasset_native_shape_value* out,
                                                      uasset_error* error);

/** Replace exactly one existing native shape value at the same size. Kind and
 * component width must match the stored tag generation and version width;
 * adjacent bytes, tags and export offsets are unchanged. On failure no
 * mutation occurs. error may be NULL. */
UASSET_API uasset_status uasset_package_set_native_shape_property(uasset_package* package,
                                                      const uasset_tagged_stream_range* range,
                                                      uint32_t ordinal,
                                                      const uasset_native_shape_value* value,
                                                      uasset_error* error);

/** Same exact-range read contract for stock Guid, Color, DateTime, Timespan,
 * FrameNumber, IntPoint, IntVector and IntVector4 tags in modern complete-type
 * streams or legacy StructProperty tag streams with zero legacy StructGuid.
 * FColor is the raw packed word; day/tick conversion is not applied. Similar
 * integer widths do not make different structs aliases. On failure out is
 * unchanged. error may be NULL. */
UASSET_API uasset_status uasset_package_get_native_core_struct_property(uasset_package* package,
                                                            const uasset_tagged_stream_range* range,
                                                            uint32_t ordinal,
                                                            uasset_core_struct_value* out,
                                                            uasset_error* error);

/** Replace exactly one supported stock core value without changing tags,
 * adjacent bytes or export offsets. value->kind must match the stored
 * identity, including for different types of the same byte size.
 * On failure no mutation occurs. error may be NULL. */
UASSET_API uasset_status uasset_package_set_native_core_struct_property(uasset_package* package,
                                                            const uasset_tagged_stream_range* range,
                                                            uint32_t ordinal,
                                                            const uasset_core_struct_value* value,
                                                            uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
