// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_STREAM_H
#define LIBUASSET_ADVANCED_PACKAGE_STREAM_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Callback reader for uasset_package_open_stream.
 *
 * The library calls read repeatedly until it succeeds with out_read == 0
 * (EOF). Return 0 on success and nonzero on callback failure; out_read must
 * not exceed capacity. The library never takes ownership of user.
 */
typedef struct uasset_read_callbacks {
    /** Size of this structure in bytes; 0 or at least sizeof(uasset_read_callbacks). */
    uint32_t struct_size;
    /** Opaque caller pointer passed back to read. */
    void* user;
    /** Reads up to capacity bytes. Returns 0 on success; nonzero maps to IO error. */
    int (*read)(void* user, uint8_t* destination, size_t capacity, size_t* out_read);
} uasset_read_callbacks;

/**
 * Callback writer for uasset_package_write_stream.
 *
 * Called once with the complete serialized package bytes. Return 0 on success;
 * nonzero maps to UASSET_ERROR_IO. The library never takes ownership of user.
 */
typedef struct uasset_write_callbacks {
    /** Size of this structure in bytes; 0 or at least sizeof(uasset_write_callbacks). */
    uint32_t struct_size;
    /** Opaque caller pointer passed back to write. */
    void* user;
    /** Writes the complete buffer once. Returns 0 on success; nonzero maps to IO error. */
    int (*write)(void* user, const uint8_t* data, size_t size);
} uasset_write_callbacks;

/**
 * Reads a complete package from a callback reader and parses it.
 *
 * The read callback is invoked in bounded chunks until EOF. I/O callback
 * failures return NULL with UASSET_ERROR_IO; malformed packages produce their
 * normal load error. options is parsed as in uasset_package_open_memory. On
 * failure the returned pointer is NULL. Release success with
 * uasset_package_release. error may be NULL.
 */
UASSET_API uasset_package* uasset_package_open_stream(const uasset_read_callbacks* callbacks,
                                                      const uasset_open_options* options,
                                                      uasset_error* error);
/**
 * Maps a package file read-only and parses it without copying the whole file.
 *
 * Uses POSIX mmap on Linux and CreateFileMapping/MapViewOfFile on Windows. The
 * returned package owns the mapping until uasset_package_release; original-byte
 * pointers and borrowed export/thumbnail/trailer views remain valid for that
 * lifetime provided the underlying file is not modified or truncated while the
 * package handle is alive (POSIX mappings can raise SIGBUS on truncation).
 * Path classification and split-segment sibling checks match
 * uasset_package_open_file; open options and error contract are identical.
 *
 * This removes the whole-file copy but header sections are still parsed
 * eagerly during open (lazy/selective section parsing remains out of scope).
 *
 * @param path_utf8 Non-empty UTF-8 path to a regular package file.
 * @param options Optional open options; NULL uses defaults.
 * @param error Optional structured error output.
 * @return New mapped package handle owned by the caller, or NULL on failure.
 */
UASSET_API uasset_package* uasset_package_open_file_mapped(const char* path_utf8,
                                                           const uasset_open_options* options,
                                                           uasset_error* error);
/**
 * Returns nonzero when a live package's source bytes are memory-mapped.
 *
 * NULL and programmatic packages return 0. Loaded memory/stream packages
 * return 0; packages opened via uasset_package_open_file_mapped return 1.
 */
UASSET_API uint8_t uasset_package_is_memory_mapped(const uasset_package* package);

/**
 * Serializes a package and delivers the complete byte image to a write callback.
 *
 * The callback is invoked at most once and only after serialization succeeds.
 * On serialization or callback failure the package is unchanged and the return
 * status is non-OK. options is parsed as in uasset_package_write_memory. error may
 * be NULL.
 */
UASSET_API uasset_status uasset_package_write_stream(uasset_package* package,
                                                     const uasset_write_callbacks* callbacks,
                                                     const uasset_write_options* options,
                                                     uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_STREAM_H */
