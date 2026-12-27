// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/world_serialization.h>
#include <libuasset/libuasset.h>

#include <cstdint>

#include "support/allocation/allocation_failure_support.h"

namespace {

int GOutputSentinel = 0;

void test_invalid_world_composition_tile_allocation_safe() {
    uasset_world_tile_info_data info{};
    info.struct_size = sizeof info;
    allocation_test::sweep_allocation_failures(
        "uasset_world_composition_tile_encode invalid flags", [&info](long failure_index) {
            return allocation_test::injected_call(failure_index, [&info]() {
                uint8_t* sentinel = reinterpret_cast<uint8_t*>(&GOutputSentinel);
                size_t sentinel_size = 13U;
                const uasset_status status = uasset_world_composition_tile_encode(
                    0U, 4U, uasset_name_ref{1, 0}, &info, nullptr, nullptr, nullptr, 0U, nullptr,
                    0U, &sentinel, &sentinel_size, nullptr);
                allocation_test::check(status == UASSET_ERROR_UNSUPPORTED_OPERATION &&
                                           sentinel ==
                                               reinterpret_cast<uint8_t*>(&GOutputSentinel) &&
                                           sentinel_size == 13U,
                                       "invalid flags leave outputs untouched", __LINE__);
                return UASSET_OK;
            });
        });
}

void test_invalid_world_composition_tile_string_allocation_safe() {
    const uint8_t layer_text[] = "LongAllocationSensitiveLayerNameForInvalidTileEncoding";
    uasset_fstring_view view{};
    view.form = UASSET_FSTRING_ANSI;
    view.units = sizeof layer_text - 1U;
    view.ansi = layer_text;
    uasset_fstring_value* layer = nullptr;
    allocation_test::check(uasset_fstring_create(&view, &layer, nullptr) == UASSET_OK &&
                               layer != nullptr,
                           "layer FString creation", __LINE__);
    if (layer == nullptr) {
        return;
    }
    uasset_world_tile_info_data info{};
    info.struct_size = sizeof info;
    info.position_z = 3;
    info.hide_in_tile_view = 1U; // Refused after string conversion by the hide/parent gate.
    allocation_test::sweep_allocation_failures(
        "uasset_world_composition_tile_encode invalid 2D Z with string",
        [&info, layer](long failure_index) {
            return allocation_test::injected_call(failure_index, [&info, layer]() {
                uint8_t* sentinel = reinterpret_cast<uint8_t*>(&GOutputSentinel);
                size_t sentinel_size = 13U;
                const uasset_status status = uasset_world_composition_tile_encode(
                    0U, 0U, uasset_name_ref{1, 0}, &info, layer, nullptr, nullptr, 0U, nullptr, 0U,
                    &sentinel, &sentinel_size, nullptr);
                allocation_test::check(status == UASSET_ERROR_INVALID_ARGUMENT &&
                                           sentinel ==
                                               reinterpret_cast<uint8_t*>(&GOutputSentinel) &&
                                           sentinel_size == 13U,
                                       "invalid 2D Z leaves outputs untouched", __LINE__);
                return UASSET_OK;
            });
        });
    uasset_fstring_release(layer);
}

void test_invalid_world_composition_tiles_allocation_safe() {
    allocation_test::sweep_allocation_failures(
        "uasset_world_composition_tiles_encode invalid byte order", [](long failure_index) {
            return allocation_test::injected_call(failure_index, []() {
                uint8_t* sentinel = reinterpret_cast<uint8_t*>(&GOutputSentinel);
                size_t sentinel_size = 17U;
                const uasset_status status = uasset_world_composition_tiles_encode(
                    2U, 0U, nullptr, 0U, &sentinel, &sentinel_size, nullptr);
                allocation_test::check(status == UASSET_ERROR_INVALID_ARGUMENT &&
                                           sentinel ==
                                               reinterpret_cast<uint8_t*>(&GOutputSentinel) &&
                                           sentinel_size == 17U,
                                       "invalid byte order leaves outputs untouched", __LINE__);
                return UASSET_OK;
            });
        });
}

} // namespace

int main() {
    test_invalid_world_composition_tile_allocation_safe();
    test_invalid_world_composition_tile_string_allocation_safe();
    test_invalid_world_composition_tiles_allocation_safe();
    return allocation_test::GFailures == 0 ? 0 : 1;
}
