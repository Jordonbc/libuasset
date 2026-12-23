#ifndef LIBUASSET_DATA_TABLE_H
#define LIBUASSET_DATA_TABLE_H

#include "libuasset_asset_types.h"
#include "libuasset_schema.h"
#include "libuasset_values.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Owned decoded field values of one UDataTable row under a caller row schema. */
typedef struct lu_data_table_row_values lu_data_table_row_values;

/**
 * Decodes one UDataTable row's tagged RowStruct field stream using a
 * caller-supplied decoded RowStruct schema.
 *
 * The row must come from rows decoded for the same package. Its stored row
 * stream is matched against the caller's schema list using the existing
 * identity, type/type-tree and static ArrayIndex matching rules; every stored
 * row tag must match a top-level schema field. Unmatched tags, type or
 * type-tree mismatches, out-of-range ArrayIndex values and duplicate
 * schema-field/index identities return LU_ERROR_SCHEMA_UNRESOLVED without
 * guessing layouts or inventing omitted fields. Schema fields absent from the
 * row stream are not fabricated; raw row stream bytes remain available through
 * lu_data_table_rows_get.
 *
 * Each present field is decoded through the canonical tagged-property value
 * decoder, so exact Size consumption, malformed known values and bounded
 * unsupported values preserved as LU_VALUE_UNKNOWN follow the same rules as
 * lu_package_decode_property_value. Fields are exposed in stored row tag
 * order. On success *out_values owns the decoded fields and must be released
 * with lu_data_table_row_values_release. On failure *out_values is unchanged.
 * error may be NULL.
 */
LU_API lu_status lu_package_decode_data_table_row_values(const lu_package* package,
                                                         const lu_data_table_rows* rows,
                                                         uint32_t row_index,
                                                         const lu_schema_list* row_struct_schema,
                                                         lu_data_table_row_values** out_values,
                                                         lu_error* error);

/**
 * Decodes one UDataTable row using the schema of its package-local RowStruct.
 *
 * This additive entry point resolves the decoded RowStruct object reference
 * stored in rows to a package-local UScriptStruct export and decodes its
 * schema property list before applying the same matching and value-decoding
 * rules as lu_package_decode_data_table_row_values. Only a direct local export
 * whose class is the exact /Script/CoreUObject.ScriptStruct import chain is
 * resolved; cross-package struct imports are never followed. The schema decode
 * is a single property-list decode and does not recursively resolve nested
 * StructProperty references.
 *
 * A missing RowStruct property, null RowStruct reference, imported RowStruct,
 * local export that is not an exact ScriptStruct, inherited RowStruct with a
 * non-null SuperStruct whose complete schema is not resolved, or otherwise
 * unresolved RowStruct schema returns LU_ERROR_SCHEMA_UNRESOLVED. An
 * out-of-range RowStruct package index or malformed struct payload returns a
 * malformed structure/property status, and legacy/pre-FProperties or otherwise
 * unsupported local struct layouts return LU_ERROR_UNSUPPORTED_OPERATION. On
 * any failure *out_values is unchanged. On success *out_values owns the decoded
 * fields and must be released with lu_data_table_row_values_release.
 * error may be NULL.
 *
 * @param package Package the rows were decoded from.
 * @param rows Decoded DataTable rows belonging to package.
 * @param row_index Row index within rows.
 * @param out_values Receives owned decoded row values on success; unchanged on failure.
 * @param error Optional error output.
 * @return LU_OK or a public status code.
 */
LU_API lu_status lu_package_decode_data_table_row_values_resolved(
    const lu_package* package, const lu_data_table_rows* rows, uint32_t row_index,
    lu_data_table_row_values** out_values, lu_error* error);

/** Returns the number of present decoded row fields, or 0 for NULL. */
LU_API uint32_t lu_data_table_row_values_count(const lu_data_table_row_values* values);

/**
 * Copies one decoded row field's schema mapping and owned property value.
 *
 * index is the stored row tag order. out_schema_node_index receives the
 * matching top-level schema node index in row_struct_schema; out_tag_ordinal
 * receives the row stream tag ordinal; out_value receives an owned property
 * value snapshot released with lu_property_value_release. Outputs are
 * unchanged on error and error may be NULL.
 */
LU_API lu_status lu_data_table_row_values_get(const lu_data_table_row_values* values,
                                              uint32_t index, uint32_t* out_schema_node_index,
                                              uint32_t* out_tag_ordinal,
                                              lu_property_value** out_value, lu_error* error);

/** Releases decoded row values. NULL is accepted. */
LU_API void lu_data_table_row_values_release(lu_data_table_row_values* values);

#ifdef __cplusplus
}
#endif
#endif
