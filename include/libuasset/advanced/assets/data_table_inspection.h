#ifndef LIBUASSET_ADVANCED_ASSETS_DATA_TABLE_INSPECTION_H
#define LIBUASSET_ADVANCED_ASSETS_DATA_TABLE_INSPECTION_H

#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Owned read-side inspection of one UDataTable export.
 *
 * The report retains exact top-level tagged property metadata, raw value bytes,
 * decoded property snapshots where the stored tag type is supported, and the
 * exact custom Data section bytes. It never rewrites the package or assumes a
 * RowStruct layout.
 */
typedef struct lu_data_table_inspection lu_data_table_inspection;

/** Role assigned to one top-level DataTable tagged property by exact name. */
typedef enum lu_data_table_property_role {
    /** Not one of the explicitly named row-struct fields; includes import options. */
    LU_DATA_TABLE_PROPERTY_UNCLASSIFIED = 0,
    /** Exact top-level RowStruct property. */
    LU_DATA_TABLE_PROPERTY_ROW_STRUCT = 1,
    /** Exact top-level RowStructPathName property. */
    LU_DATA_TABLE_PROPERTY_ROW_STRUCT_PATH_NAME = 2,
    /** Exact top-level RowStructName_DEPRECATED property. */
    LU_DATA_TABLE_PROPERTY_ROW_STRUCT_NAME_DEPRECATED = 3
} lu_data_table_property_role;

/** Summary flags for one DataTable inspection report. */
typedef enum lu_data_table_inspection_flag {
    /** A RowStruct top-level property was present. */
    LU_DATA_TABLE_INSPECTION_ROW_STRUCT_PRESENT = 1U << 0,
    /** RowStruct decoded as an object/class/interface reference. */
    LU_DATA_TABLE_INSPECTION_ROW_STRUCT_IS_REFERENCE = 1U << 1,
    /** RowStruct decoded as the null package reference. */
    LU_DATA_TABLE_INSPECTION_ROW_STRUCT_IS_NULL = 1U << 2,
    /** A RowStructPathName top-level property was present. */
    LU_DATA_TABLE_INSPECTION_ROW_STRUCT_PATH_NAME_PRESENT = 1U << 3,
    /** A RowStructName_DEPRECATED top-level property was present. */
    LU_DATA_TABLE_INSPECTION_ROW_STRUCT_NAME_DEPRECATED_PRESENT = 1U << 4,
    /** One or more deprecated/path row-struct fields have unspecified legacy gates. */
    LU_DATA_TABLE_INSPECTION_LEGACY_GATE_UNRESOLVED = 1U << 5,
    /** At least one top-level property raw value region was retained exactly. */
    LU_DATA_TABLE_INSPECTION_RAW_PROPERTY_VALUES_PRESERVED = 1U << 6,
    /** At least one top-level property was not one of the explicitly named fields. */
    LU_DATA_TABLE_INSPECTION_UNCLASSIFIED_PROPERTIES_PRESENT = 1U << 7,
    /** The custom Data section header and exact section bytes were retained. */
    LU_DATA_TABLE_INSPECTION_DATA_SECTION_PRESENT = 1U << 8,
    /** Row names and row tagged-stream boundaries were decoded. */
    LU_DATA_TABLE_INSPECTION_ROWS_FRAMING_VALID = 1U << 9,
    /** Exact raw row name plus row-stream bytes are available from the report. */
    LU_DATA_TABLE_INSPECTION_ROW_BYTES_PRESERVED = 1U << 10
} lu_data_table_inspection_flag;

/** Summary of one UDataTable inspection report. */
typedef struct lu_data_table_inspection_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** lu_data_table_inspection_flag bitmask. */
    uint32_t flags;
    /** Number of top-level non-terminating tagged properties. */
    uint32_t property_count;
    /** Number of top-level properties not explicitly named RowStruct fields. */
    uint32_t unclassified_property_count;
    /** Number of decoded row framing entries when rows_framing_valid is nonzero. */
    uint32_t row_count;
    /** Ordinal of the first RowStruct property when present. */
    uint32_t row_struct_property_ordinal;
    /** Ordinal of the first RowStructPathName property when present. */
    uint32_t row_struct_path_name_ordinal;
    /** Ordinal of the first RowStructName_DEPRECATED property when present. */
    uint32_t row_struct_name_deprecated_ordinal;
    /** lu_status from decoding the row framing; LU_OK when valid. */
    uint32_t rows_decode_status;
    /** Stored RowStruct package index when decoded as a reference, else zero. */
    int32_t row_struct_package_index;
    /** Custom Data section NumRows from the stored int32 header. */
    int32_t num_rows;
    /** Export payload offset of the custom Data section. */
    uint64_t data_section_offset;
    /** Exact byte size of the custom Data section, including NumRows. */
    uint64_t data_section_size;
    /** Nonzero when RowStruct was present. */
    uint8_t has_row_struct;
    /** Nonzero when RowStruct was the null reference. */
    uint8_t row_struct_is_null;
    /** Nonzero when the RowStruct property decoded as an object-family reference. */
    uint8_t row_struct_is_reference;
    /** Nonzero when RowStructPathName was present. */
    uint8_t has_row_struct_path_name;
    /** Nonzero when RowStructName_DEPRECATED was present. */
    uint8_t has_row_struct_name_deprecated;
    /** Nonzero when exact legacy gate values are not specified by available docs. */
    uint8_t legacy_gate_unresolved;
    /** Nonzero when exact custom Data section bytes were retained. */
    uint8_t data_section_preserved;
    /** Nonzero when row framing produced valid row boundaries. */
    uint8_t rows_framing_valid;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} lu_data_table_inspection_info;

/** Metadata and retained bytes for one top-level DataTable tagged property. */
typedef struct lu_data_table_property_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Zero-based property tag ordinal in the reflected stream. */
    uint32_t ordinal;
    /** lu_data_table_property_role value. */
    uint32_t role;
    /** lu_status from canonical value decoding; LU_OK when a snapshot is available. */
    uint32_t value_decode_status;
    /** Stored property name reference. */
    lu_name_ref name;
    /** Stored root type name reference. */
    lu_name_ref root_type;
    /** Export payload offset of the property tag. */
    uint64_t tag_offset;
    /** Serialized tag header size. */
    uint64_t tag_size;
    /** Export payload offset of the value region when has_value_bytes is nonzero. */
    uint64_t value_offset;
    /** Exact value region byte count when has_value_bytes is nonzero. */
    uint64_t value_size;
    /** Stored tag Size field, even for skipped properties. */
    int32_t declared_size;
    /** Stored ArrayIndex, or zero when has_array_index is zero. */
    int32_t array_index;
    /** Nonzero when the tag carries a value region. */
    uint8_t has_value_bytes;
    /** Nonzero when the tag uses modern complete-type framing. */
    uint8_t modern;
    /** Uninterpreted modern tag flags byte; zero for legacy tags. */
    uint8_t flags;
    /** Nonzero when the tag records skipped serialization. */
    uint8_t skipped_serialize;
    /** Nonzero when the modern binary/native serializer flag is set. */
    uint8_t binary_or_native_serialize;
    /** Nonzero when the tag carries unknown flag bits. */
    uint8_t has_unknown_flags;
    /** Nonzero when a decoded property value snapshot is available. */
    uint8_t has_decoded_value;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} lu_data_table_property_info;

/** Row framing and raw byte range for one custom Data section row. */
typedef struct lu_data_table_row_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Zero-based row ordinal. */
    uint32_t ordinal;
    /** Stored row name reference. */
    lu_name_ref name;
    /** Export payload offset of the row's tagged property stream. */
    uint64_t stream_offset;
    /** Row tagged property stream byte length, including None terminator. */
    uint64_t stream_length;
    /** Offset of raw row name plus row stream relative to the Data section start. */
    uint64_t raw_offset;
    /** Byte length of raw row name plus row stream. */
    uint64_t raw_size;
} lu_data_table_row_info;

/**
 * Inspects a UDataTable export's reflected fields and custom Data section.
 *
 * Requires a /Script/Engine.DataTable export with a framed tagged property
 * stream. Top-level properties are exposed in wire order with exact names,
 * root types, tag metadata, raw value bytes and a canonical decoded snapshot
 * when the stored type is supported. RowStruct, RowStructPathName and
 * RowStructName_DEPRECATED are recognized only by exact top-level name; import
 * options and other properties remain unclassified but fully accessible rather
 * than being guessed. The specification does not enumerate exact legacy gates
 * for RowStructPathName or RowStructName_DEPRECATED, so their presence reports
 * the legacy_gate_unresolved flag instead of inventing version thresholds.
 *
 * The custom Data section header is validated and its exact bytes are copied
 * into the report. Row names and tagged-stream boundaries are decoded when
 * possible; if row framing cannot be decoded, the report still succeeds with
 * rows_framing_valid == 0, rows_decode_status set and the exact Data section
 * bytes preserved. No RowStruct field layout is parsed or rearranged.
 *
 * On success *out_report owns the report and must be released with
 * lu_data_table_inspection_release. On failure *out_report is unchanged.
 * error may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param export_index Export table index.
 * @param out_report Non-NULL report output; unchanged on failure.
 * @param error Optional structured error output.
 * @return LU_OK or an argument, structure or schema error.
 */
LU_API lu_status lu_package_inspect_data_table(const lu_package* package, uint32_t export_index,
                                               lu_data_table_inspection** out_report,
                                               lu_error* error);

/** Copies the DataTable inspection summary. out is unchanged on error. */
LU_API lu_status lu_data_table_inspection_get_info(const lu_data_table_inspection* report,
                                                   lu_data_table_inspection_info* out,
                                                   lu_error* error);

/** Returns the number of top-level properties, or 0 for NULL. */
LU_API uint32_t lu_data_table_inspection_property_count(const lu_data_table_inspection* report);

/** Copies one top-level property's metadata. out is unchanged on error. */
LU_API lu_status lu_data_table_inspection_get_property(const lu_data_table_inspection* report,
                                                       uint32_t index,
                                                       lu_data_table_property_info* out,
                                                       lu_error* error);

/** Copies one property's resolved stored name text. */
LU_API lu_status lu_data_table_inspection_get_property_name(const lu_data_table_inspection* report,
                                                            uint32_t index, lu_string* out,
                                                            lu_error* error);

/** Copies one property's resolved stored root type text. */
LU_API lu_status lu_data_table_inspection_get_property_type_name(
    const lu_data_table_inspection* report, uint32_t index, lu_string* out, lu_error* error);

/**
 * Borrows the exact stored value bytes copied for one property.
 *
 * Pointer is valid until report release. When no value region exists, size is
 * zero and data is NULL. Outputs are unchanged on invalid arguments.
 */
LU_API lu_status lu_data_table_inspection_get_property_raw_value(
    const lu_data_table_inspection* report, uint32_t index, const uint8_t** out_data,
    size_t* out_size, lu_error* error);

/**
 * Returns an owned canonical decoded snapshot for one supported property.
 *
 * Returns the recorded value_decode_status when decoding was not possible;
 * a zero-byte property region or supported unknown value may still yield a
 * snapshot with LU_VALUE_UNKNOWN preserving exact bytes. Release success with
 * lu_property_value_release. out_value is unchanged on failure.
 */
LU_API lu_status lu_data_table_inspection_get_property_value(const lu_data_table_inspection* report,
                                                             uint32_t index,
                                                             lu_property_value** out_value,
                                                             lu_error* error);

/** Returns the number of decoded row framing entries, or 0 when unavailable. */
LU_API uint32_t lu_data_table_inspection_row_count(const lu_data_table_inspection* report);

/** Copies one row name and raw byte-range metadata. out is unchanged on error. */
LU_API lu_status lu_data_table_inspection_get_row(const lu_data_table_inspection* report,
                                                  uint32_t index, lu_data_table_row_info* out,
                                                  lu_error* error);

/** Copies one row's resolved name text. */
LU_API lu_status lu_data_table_inspection_get_row_name(const lu_data_table_inspection* report,
                                                       uint32_t index, lu_string* out,
                                                       lu_error* error);

/**
 * Borrows exact raw row bytes (8-byte row FName plus tagged row stream).
 *
 * The pointer references the report's retained Data section copy and is valid
 * until report release. Outputs are unchanged on invalid arguments.
 */
LU_API lu_status lu_data_table_inspection_get_row_raw_bytes(const lu_data_table_inspection* report,
                                                            uint32_t index,
                                                            const uint8_t** out_data,
                                                            size_t* out_size, lu_error* error);

/**
 * Borrows exact custom Data section bytes including the NumRows int32 header.
 *
 * The pointer is valid until report release. Outputs are unchanged on error.
 */
LU_API lu_status lu_data_table_inspection_get_data_section_raw(
    const lu_data_table_inspection* report, const uint8_t** out_data, size_t* out_size,
    lu_error* error);

/** Releases a DataTable inspection report. NULL is accepted. */
LU_API void lu_data_table_inspection_release(lu_data_table_inspection* report);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_ASSETS_DATA_TABLE_INSPECTION_H */
