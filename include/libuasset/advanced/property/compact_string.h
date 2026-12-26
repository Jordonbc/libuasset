#ifndef LIBUASSET_ADVANCED_PROPERTY_COMPACT_STRING_H
#define LIBUASSET_ADVANCED_PROPERTY_COMPACT_STRING_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Compact string property encodings. The ABI stores these as uint32_t. */
enum { UASSET_COMPACT_STRING_UTF8 = 1, UASSET_COMPACT_STRING_ANSI = 2 };

/** Copy the counted bytes from a plain modern or legacy Utf8StrProperty or
 * AnsiStrProperty in a verified tagged stream. UTF-8 is validated; ANSI is kept
 * as raw bytes. No C-string terminator is appended. Release *out_bytes with
 * uasset_buffer_release; it is NULL for a zero-length value. All outputs are
 * unchanged on failure. */
UASSET_API uasset_status uasset_package_get_compact_string_property(uasset_package* package,
                                                        const uasset_tagged_stream_range* range,
                                                        uint32_t ordinal, uint32_t* out_encoding,
                                                        uint8_t** out_bytes, size_t* out_size,
                                                        uasset_error* error);

/** Set the raw value of a tagged compact string without changing its byte size
 * or encoding. The encoding must match the stored tag. Supplying zero bytes is
 * permitted (bytes may be NULL); any failed operation leaves the export
 * unchanged. */
UASSET_API uasset_status uasset_package_set_compact_string_property(uasset_package* package,
                                                        const uasset_tagged_stream_range* range,
                                                        uint32_t ordinal, uint32_t encoding,
                                                        const uint8_t* bytes, size_t size,
                                                        uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
