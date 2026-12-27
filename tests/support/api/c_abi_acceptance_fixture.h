// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_C_ABI_ACCEPTANCE_FIXTURE_H
#define LIBUASSET_TESTS_SUPPORT_C_ABI_ACCEPTANCE_FIXTURE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Builds a single-export canonical synthetic package whose export contains the
 * reconstructable tagged stream used for proof-based structural edits.
 * Returns a uasset_buffer_release-owned buffer and the export's script end.
 */
void uasset_test_build_c_abi_acceptance_proof_package(int swapped, uint8_t** out_data,
                                                      size_t* out_size, size_t* out_script_end);

/**
 * Builds a synthetic uncooked UE5.9 package for the C ABI acceptance workflow.
 *
 * Export 0 contains a BoolProperty and a native Guid property, export 1 a
 * proved IntProperty carrying the four preserved opaque bytes, and export 2
 * the ordinary tagged stream used for scalar, container and structural edits.
 * Returns a uasset_buffer_release-owned buffer plus the editable export's script
 * end and the preserved opaque value bytes.
 */
void uasset_test_build_c_abi_acceptance_package(int swapped, uint8_t** out_data, size_t* out_size,
                                                size_t* out_script_end, uint8_t out_opaque[4]);

/**
 * Builds a synthetic uncooked UE5.9 package for the simple reference edit workflow.
 *
 * Export 0 holds six reference properties: an object import reference
 * (/Script/CoreUObject.Object), then null weak, lazy, class, interface and hard
 * object references. Export 1 is the local target /Game/Test.Target carrying a
 * present lazy GUID annotation (11223344, 55667788, 99aabbcc, ddeeff00). Export 2
 * reuses the /Game/Test.Asset path, so that path and an import package path are
 * ambiguous for reference edits. The package summary stays consistent for save
 * and reopen.
 */
void uasset_test_build_c_abi_reference_edit_package(int swapped, uint8_t** out_data,
                                                    size_t* out_size);

#ifdef __cplusplus
}
#endif
#endif
