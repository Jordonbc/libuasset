#ifndef LIBUASSET_ADVANCED_PACKAGE_LIMITS_H
#define LIBUASSET_ADVANCED_PACKAGE_LIMITS_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Configurable parsing limits for untrusted package input.
 *
 * A zero field selects the compiled default for that field. struct_size may be
 * zero (all defaults; no fields are read), the size of the previously published
 * layout (fields through max_metadata_entries; appended fields use defaults),
 * or at least sizeof(lu_parse_limits). Limits are copied into the opened
 * package and remain in effect for later package-bound parsing and decoding
 * operations.
 */
typedef struct lu_parse_limits {
    /** Size of this structure in bytes. */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved0;
    /** Maximum characters in a general FString; 0 uses default. */
    uint64_t max_string_characters;
    /** Maximum characters in a name-table FString; 0 uses default. */
    uint64_t max_name_characters;
    /** Maximum property type-tree nodes; 0 uses default. */
    uint64_t max_type_tree_nodes;
    /** Maximum recursive nesting depth; 0 uses default. */
    uint64_t max_nesting_depth;
    /** Maximum container elements; 0 uses default. */
    uint64_t max_container_elements;
    /** Maximum non-terminating tags per property stream; 0 uses default. */
    uint64_t max_property_tags;
    /** Maximum section entries; 0 uses default. */
    uint64_t max_section_entries;
    /** Maximum metadata entries; 0 uses default. */
    uint64_t max_metadata_entries;
    /** Maximum nodes per decoded property value tree; 0 uses default (65,536). */
    uint64_t max_value_nodes;
    /** Maximum recursion depth for decoded property values; 0 uses default (64). */
    uint64_t max_value_depth;
} lu_parse_limits;

/** Initializes limits with struct_size and the compiled default values. */
LU_API void lu_parse_limits_init(lu_parse_limits* limits);

/**
 * Opens a memory package with explicit parsing limits.
 *
 * Same ownership/error contract as lu_package_open_memory. Invalid limits
 * struct_size or out-of-range values fail with LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_package* lu_package_open_memory_with_limits(const uint8_t* data, size_t size,
                                                      const lu_open_options* options,
                                                      const lu_parse_limits* limits,
                                                      lu_error* error);

/**
 * Opens a file package with explicit parsing limits.
 *
 * Same path classification/ownership/error contract as lu_package_open_file.
 */
LU_API lu_package* lu_package_open_file_with_limits(const char* path_utf8,
                                                    const lu_open_options* options,
                                                    const lu_parse_limits* limits, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_LIMITS_H */
