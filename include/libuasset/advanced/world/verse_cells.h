#ifndef LIBUASSET_ADVANCED_WORLD_VERSE_CELLS_H
#define LIBUASSET_ADVANCED_WORLD_VERSE_CELLS_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Stored Verse cell table summary fields.
 *
 * present is nonzero when the summary layout includes the four cell fields
 * (FileVersionUE5 >= 1015). The stored counts and offsets are reported exactly
 * as parsed so stored zero values remain observable; accepted packages have
 * zero export/import counts, while nonzero counts are rejected as unsupported
 * during package validation. Offsets remain zero or non-negative when accepted.
 */
typedef struct uasset_verse_cell_summary_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the summary includes the Verse cell fields (UE5 >= 1015). */
    uint8_t present;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Stored CellExportCount value (zero for accepted packages). */
    int32_t cell_export_count;
    /** Stored CellExportOffset value. */
    int32_t cell_export_offset;
    /** Stored CellImportCount value (zero for accepted packages). */
    int32_t cell_import_count;
    /** Stored CellImportOffset value. */
    int32_t cell_import_offset;
} uasset_verse_cell_summary_info;

/**
 * Copies stored Verse cell table summary fields and presence.
 *
 * present reports whether the summary includes the four cell fields
 * (FileVersionUE5 >= 1015), independent of whether they are zero. Counts and
 * offsets are the stored int32 summary values; accepted packages have zero
 * counts and non-negative offsets. Output remains unchanged on failure;
 * error may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param out_summary Non-NULL destination structure.
 * @param error Optional error output.
 * @return UASSET_OK, or UASSET_ERROR_INVALID_ARGUMENT for NULL arguments.
 */
UASSET_API uasset_status uasset_package_get_verse_cell_summary(const uasset_package* package,
                                                   uasset_verse_cell_summary_info* out_summary,
                                                   uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_VERSE_CELLS_H */
