#ifndef LIBUASSET_ADVANCED_ASSETS_DATA_TABLE_H
#define LIBUASSET_ADVANCED_ASSETS_DATA_TABLE_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/advanced/property/tagged_struct_writer.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/schema/external_schema.h>
#include <libuasset/advanced/schema/schema.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Owned decoded field values of one UDataTable row under a caller row schema. */
typedef struct uasset_data_table_row_values uasset_data_table_row_values;

/**
 * Decodes one UDataTable row's tagged RowStruct field stream using a
 * caller-supplied decoded RowStruct schema.
 *
 * The row must come from rows decoded for the same package. Its stored row
 * stream is matched against the caller's schema list using the existing
 * identity, type/type-tree and static ArrayIndex matching rules; every stored
 * row tag must match a top-level schema field. Unmatched tags, type or
 * type-tree mismatches, out-of-range ArrayIndex values and duplicate
 * schema-field/index identities return UASSET_ERROR_SCHEMA_UNRESOLVED without
 * guessing layouts or inventing omitted fields. Schema fields absent from the
 * row stream are not fabricated; raw row stream bytes remain available through
 * uasset_data_table_rows_get.
 *
 * Each present field is decoded through the canonical tagged-property value
 * decoder, so exact Size consumption, malformed known values and bounded
 * unsupported values preserved as UASSET_VALUE_UNKNOWN follow the same rules as
 * uasset_package_decode_property_value. Fields are exposed in stored row tag
 * order. On success *out_values owns the decoded fields and must be released
 * with uasset_data_table_row_values_release. On failure *out_values is unchanged.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_package_decode_data_table_row_values(const uasset_package* package,
                                                         const uasset_data_table_rows* rows,
                                                         uint32_t row_index,
                                                         const uasset_schema_list* row_struct_schema,
                                                         uasset_data_table_row_values** out_values,
                                                         uasset_error* error);

/**
 * Decodes one UDataTable row using the schema of its package-local RowStruct.
 *
 * This additive entry point resolves the decoded RowStruct object reference
 * stored in rows to a local UScriptStruct export, including merged local
 * SuperStruct chains and recursively resolved local nested StructProperty
 * schemas, and decodes its schema property list before applying the same
 * matching and value-decoding rules as uasset_package_decode_data_table_row_values.
 * Cross-package struct imports are not followed by this local-only entry point.
 * Equivalent to uasset_package_decode_data_table_row_values_resolved_with_context
 * with a NULL context.
 *
 * A missing RowStruct property, null RowStruct reference, imported RowStruct,
 * local export that is not an exact ScriptStruct, inherited RowStruct with a
 * non-null SuperStruct whose complete schema is not resolved, or otherwise
 * unresolved RowStruct schema returns UASSET_ERROR_SCHEMA_UNRESOLVED. An
 * out-of-range RowStruct package index or malformed struct payload returns a
 * malformed structure/property status, and legacy/pre-FProperties or otherwise
 * unsupported local struct layouts return UASSET_ERROR_UNSUPPORTED_OPERATION. On
 * any failure *out_values is unchanged. On success *out_values owns the decoded
 * fields and must be released with uasset_data_table_row_values_release.
 * error may be NULL.
 *
 * @param package Package the rows were decoded from.
 * @param rows Decoded DataTable rows belonging to package.
 * @param row_index Row index within rows.
 * @param out_values Receives owned decoded row values on success; unchanged on failure.
 * @param error Optional error output.
 * @return UASSET_OK or a public status code.
 */
UASSET_API uasset_status uasset_package_decode_data_table_row_values_resolved(
    const uasset_package* package, const uasset_data_table_rows* rows, uint32_t row_index,
    uasset_data_table_row_values** out_values, uasset_error* error);

/**
 * Decodes one UDataTable row using an external-schema-aware resolved RowStruct.
 *
 * Behaves exactly like uasset_package_decode_data_table_row_values_resolved when
 * context is NULL. When context is non-NULL, imported RowStruct references,
 * imported SuperStruct chains and imported nested StructProperty schemas are
 * resolved through the context's registered borrowed packages after resolving
 * their import outer chains to a containing package path and exact object path.
 * Each schema node's names, type names and object references are interpreted in
 * the package that owns that schema export, while row tag names, package
 * indices, archive versions and value bytes are interpreted in package (the
 * DataTable payload package). Row value decoding is atomic: on any failure
 * *out_values is unchanged and no partial fields are published.
 *
 * Unresolved external schemas (missing registered package, missing or ambiguous
 * export, malformed or cyclic import chains, cross-package inheritance cycles,
 * duplicate effective field identities) and configured depth/node budgets
 * return UASSET_ERROR_SCHEMA_UNRESOLVED with structured error fields; malformed
 * schema payloads retain malformed statuses and unsupported struct layouts
 * return UASSET_ERROR_UNSUPPORTED_OPERATION. Results are cached by context while
 * its registrations are unchanged.
 *
 * @param package Package the rows were decoded from (the value payload package).
 * @param rows Decoded DataTable rows belonging to package.
 * @param row_index Row index within rows.
 * @param context Optional external schema context; NULL is local-only.
 * @param out_values Receives owned decoded row values on success; unchanged on failure.
 * @param error Optional error output.
 * @return UASSET_OK or a public status code.
 */
UASSET_API uasset_status uasset_package_decode_data_table_row_values_resolved_with_context(
    const uasset_package* package, const uasset_data_table_rows* rows, uint32_t row_index,
    uasset_external_schema_context* context, uasset_data_table_row_values** out_values, uasset_error* error);

/** Returns the number of present decoded row fields, or 0 for NULL. */
UASSET_API uint32_t uasset_data_table_row_values_count(const uasset_data_table_row_values* values);

/**
 * Copies one decoded row field's schema mapping and owned property value.
 *
 * index is the stored row tag order. out_schema_node_index receives the
 * matching top-level schema node index in row_struct_schema; out_tag_ordinal
 * receives the row stream tag ordinal; out_value receives an owned property
 * value snapshot released with uasset_property_value_release. Outputs are
 * unchanged on error and error may be NULL.
 */
UASSET_API uasset_status uasset_data_table_row_values_get(const uasset_data_table_row_values* values,
                                              uint32_t index, uint32_t* out_schema_node_index,
                                              uint32_t* out_tag_ordinal,
                                              uasset_property_value** out_value, uasset_error* error);

/** Releases decoded row values. NULL is accepted. */
UASSET_API void uasset_data_table_row_values_release(uasset_data_table_row_values* values);

/**
 * One row to serialize into the UDataTable custom Data section.
 *
 * row_name must resolve in the package name table. Exactly one row-value form
 * is selected:
 * - When has_encoded_value is zero, fields/field_count supply the RowStruct's
 *   selected tagged property fields. They are encoded by the shared tagged
 *   struct writer, which requires UE5 complete-type tags (>= 1012) and emits
 *   the nested RowStruct stream including its None terminator. NULL fields with
 *   field_count zero encode an empty row struct stream.
 * - When has_encoded_value is nonzero, encoded_value/encoded_size supply one
 *   complete already-serialized RowStruct tagged stream (no root class-control
 *   byte, including the RowStruct None terminator) in the package byte order.
 *   The stream is validated as exact tagged framing for the stored package
 *   versions and copied verbatim without semantic normalization. This form
 *   supports historical/opaque row values without guessing their schema.
 */
typedef struct uasset_data_table_row_write_desc {
    /** Size of this structure in bytes; set to sizeof(uasset_data_table_row_write_desc). */
    uint32_t struct_size;
    /** Stored row name FName reference in the package name table. */
    uasset_name_ref row_name;
    /** Selected RowStruct fields when has_encoded_value is zero. */
    const uasset_tagged_struct_field* fields;
    /** Number of entries in fields. */
    size_t field_count;
    /** Complete pre-encoded RowStruct tagged stream when has_encoded_value is nonzero. */
    const uint8_t* encoded_value;
    /** Byte count of encoded_value. */
    size_t encoded_size;
    /** Nonzero to use encoded_value instead of fields/field_count. */
    uint8_t has_encoded_value;
    /** Reserved padding; zero. */
    uint8_t reserved[7];
} uasset_data_table_row_write_desc;

/**
 * Description of one complete UDataTable export payload to encode.
 *
 * The documented UDataTable payload is the reflected tagged property stream
 * (RowStruct, import options and caller fields), followed by the ordinary
 * lazy-object GUID marker for a non-CDO export, then the custom Data section:
 * int32 NumRows followed by NumRows x (row FName + RowStruct SerializeItem
 * stream). The custom Data section has no per-row length prefix outside the
 * row struct's own tagged serialization. An empty row list still emits the
 * four-byte NumRows == 0 header.
 */
typedef struct uasset_data_table_payload_desc {
    /** Size of this structure in bytes; set to sizeof(uasset_data_table_payload_desc). */
    uint32_t struct_size;
    /** Reflected top-level tagged property stream; NULL means an empty stream. */
    const uasset_property_stream_desc* stream;
    /** Contiguous row descriptions; may be NULL only when row_count is zero. */
    const uasset_data_table_row_write_desc* rows;
    /** Number of rows to serialize. */
    size_t row_count;
    /** Nonzero when the export is a class default object (no lazy marker). */
    uint8_t is_class_default_object;
    /** Nonzero when the lazy-object marker carries a nonzero GUID. */
    uint8_t has_lazy_guid;
    /** Reserved padding; zero. */
    uint8_t reserved[6];
    /** Lazy GUID words in native host order; all zero when has_lazy_guid is zero. */
    uint32_t lazy_guid_words[4];
} uasset_data_table_payload_desc;

/**
 * Encodes one complete UDataTable export payload.
 *
 * Top-level properties use the standard tagged stream encoding with top-level
 * UObject class-stream framing. Rows are encoded either from caller-proved schema
 * fields through the shared modern tagged struct writer (UE5 >= 1012) or from
 * validated pre-encoded RowStruct streams for historical packages. Names,
 * row framing, count limits, package version/flag gates and marker fields are
 * validated atomically. Cooked, filtered or unversioned package states are
 * refused. On success release out_data with uasset_buffer_release; on error both
 * outputs remain unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_data_table_payload(const uasset_package* package,
                                                      const uasset_data_table_payload_desc* desc,
                                                      uint8_t** out_data, size_t* out_size,
                                                      uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
