#ifndef LIBUASSET_ADVANCED_PROPERTY_COMPACT_STRING_H
#define LIBUASSET_ADVANCED_PROPERTY_COMPACT_STRING_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Compact string property encodings. The ABI stores these as uint32_t. */
enum { LU_COMPACT_STRING_UTF8 = 1, LU_COMPACT_STRING_ANSI = 2 };

/** Copy the counted bytes from a plain modern or legacy Utf8StrProperty or
 * AnsiStrProperty in a verified tagged stream. UTF-8 is validated; ANSI is kept
 * as raw bytes. No C-string terminator is appended. Release *out_bytes with
 * lu_buffer_release; it is NULL for a zero-length value. All outputs are
 * unchanged on failure. */
LU_API lu_status lu_package_get_compact_string_property(lu_package* package,
                                                        const lu_tagged_stream_range* range,
                                                        uint32_t ordinal, uint32_t* out_encoding,
                                                        uint8_t** out_bytes, size_t* out_size,
                                                        lu_error* error);

/** Set the raw value of a tagged compact string without changing its byte size
 * or encoding. The encoding must match the stored tag. Supplying zero bytes is
 * permitted (bytes may be NULL); any failed operation leaves the export
 * unchanged. */
LU_API lu_status lu_package_set_compact_string_property(lu_package* package,
                                                        const lu_tagged_stream_range* range,
                                                        uint32_t ordinal, uint32_t encoding,
                                                        const uint8_t* bytes, size_t size,
                                                        lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
