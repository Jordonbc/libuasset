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
void uasset_test_build_c_abi_acceptance_proof_package(int swapped, uint8_t** out_data, size_t* out_size,
                                                  size_t* out_script_end);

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

#ifdef __cplusplus
}
#endif
#endif
