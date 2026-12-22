#include "libuasset/libuasset_thumbnail.h"

#include "c_api_internal.h"

extern "C" lu_status lu_package_get_thumbnail_payload(const lu_package* package, uint32_t index,
                                                      const uint8_t** out_data, size_t* out_size,
                                                      lu_error* error) {
    if (out_data != nullptr) {
        *out_data = nullptr;
    }
    if (out_size != nullptr) {
        *out_size = 0;
    }
    lu_error_clear(error);
    const char* problem = nullptr;
    if (package == nullptr || out_data == nullptr || out_size == nullptr) {
        problem = "Package and thumbnail payload outputs must be non-NULL";
    } else if (index >= package->package.thumbnails.entries.size()) {
        problem = "Thumbnail index is out of range";
    } else {
        const libuasset::ObjectThumbnail& thumbnail =
            package->package.thumbnails.entries[index].thumbnail;
        if (!thumbnail.compressed_data.empty()) {
            *out_data = thumbnail.compressed_data.data();
            *out_size = thumbnail.compressed_data.size();
        }
        return LU_OK;
    }
    // Populate the fixed C diagnostic without allocating on an argument error.
    if (error != nullptr) {
        using libuasset::c_api_detail::copy_c_string;
        error->code = LU_ERROR_INVALID_ARGUMENT;
        error->severity = LU_SEVERITY_ERROR;
        copy_c_string(error->category, sizeof(error->category), lu_status_name(error->code));
        copy_c_string(error->section, sizeof(error->section), "thumbnails");
        copy_c_string(error->message, sizeof(error->message), problem);
    }
    return LU_ERROR_INVALID_ARGUMENT;
}
