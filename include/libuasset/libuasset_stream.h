#ifndef LIBUASSET_LIBUASSET_STREAM_H
#define LIBUASSET_LIBUASSET_STREAM_H

#include "libuasset.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Callback reader for lu_package_open_stream.
 *
 * The library calls read repeatedly until it succeeds with out_read == 0
 * (EOF). Return 0 on success and nonzero on callback failure; out_read must
 * not exceed capacity. The library never takes ownership of user.
 */
typedef struct lu_read_callbacks {
    /** Size of this structure in bytes; 0 or at least sizeof(lu_read_callbacks). */
    uint32_t struct_size;
    /** Opaque caller pointer passed back to read. */
    void* user;
    /** Reads up to capacity bytes. Returns 0 on success; nonzero maps to IO error. */
    int (*read)(void* user, uint8_t* destination, size_t capacity, size_t* out_read);
} lu_read_callbacks;

/**
 * Callback writer for lu_package_write_stream.
 *
 * Called once with the complete serialized package bytes. Return 0 on success;
 * nonzero maps to LU_ERROR_IO. The library never takes ownership of user.
 */
typedef struct lu_write_callbacks {
    /** Size of this structure in bytes; 0 or at least sizeof(lu_write_callbacks). */
    uint32_t struct_size;
    /** Opaque caller pointer passed back to write. */
    void* user;
    /** Writes the complete buffer once. Returns 0 on success; nonzero maps to IO error. */
    int (*write)(void* user, const uint8_t* data, size_t size);
} lu_write_callbacks;

/**
 * Reads a complete package from a callback reader and parses it.
 *
 * The read callback is invoked in bounded chunks until EOF. I/O callback
 * failures return NULL with LU_ERROR_IO; malformed packages produce their
 * normal load error. options is parsed as in lu_package_open_memory. On
 * failure the returned pointer is NULL. Release success with
 * lu_package_release. error may be NULL.
 */
LU_API lu_package* lu_package_open_stream(const lu_read_callbacks* callbacks,
                                          const lu_open_options* options, lu_error* error);

/**
 * Serializes a package and delivers the complete byte image to a write callback.
 *
 * The callback is invoked at most once and only after serialization succeeds.
 * On serialization or callback failure the package is unchanged and the return
 * status is non-OK. options is parsed as in lu_package_write_memory. error may
 * be NULL.
 */
LU_API lu_status lu_package_write_stream(lu_package* package, const lu_write_callbacks* callbacks,
                                         const lu_write_options* options, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_STREAM_H */
