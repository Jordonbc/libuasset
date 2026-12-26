#include <libuasset/advanced/package/asset_registry.h>

#include <cstdint>
#include <limits>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "package/package_sections.h"

namespace {

using libuasset::ErrorCategory;
using libuasset::Package;
using namespace libuasset::c_api_detail;

constexpr std::uint32_t kBitsPerWord = 32U;

/** Reports an invalid asset-registry effective-flag request. */
uasset_status invalid_request(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                             message);
}

/** Reports an inconsistent stored TBitArray for the registry entry count. */
uasset_status malformed_bits(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                             ErrorCategory::malformed_structure, message);
}

} // namespace

extern "C" {

uasset_status uasset_package_get_asset_registry_effective_used_in_game(const uasset_package* package,
                                                               uasset_asset_registry_bitset kind,
                                                               uint32_t entry_index,
                                                               uint8_t* out_used_in_game,
                                                               uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, "asset-registry", "Unexpected asset registry flag read failure", [&]() -> uasset_status {
            if (package == nullptr || out_used_in_game == nullptr) {
                return invalid_request(error, "Package and output pointer must be non-NULL");
            }
            const Package& source = package->package;
            const libuasset::BitArray* bits = nullptr;
            std::size_t item_count = 0U;
            using BitsetUnderlying = std::underlying_type_t<uasset_asset_registry_bitset>;
            const BitsetUnderlying kind_bits = enum_storage_bits(kind);
            switch (kind_bits) {
            case static_cast<BitsetUnderlying>(UASSET_ASSET_REGISTRY_BITSET_IMPORT_USED_IN_GAME):
                bits = &source.asset_registry.dependency.import_used_in_game;
                item_count = source.imports.entries().size();
                break;
            case static_cast<BitsetUnderlying>(UASSET_ASSET_REGISTRY_BITSET_SOFT_PACKAGE_USED_IN_GAME):
                bits = &source.asset_registry.dependency.soft_package_used_in_game;
                item_count = source.soft_package_references.references.size();
                break;
            default:
                return invalid_request(error, "Asset registry bitset kind is invalid");
            }
            if (entry_index >= item_count ||
                entry_index > static_cast<uint32_t>(std::numeric_limits<std::int32_t>::max())) {
                return invalid_request(error, "Asset registry used-in-game index is out of range");
            }
            uint8_t effective = 1U;
            if (source.asset_registry.dependency.present) {
                if (item_count >
                    static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
                    return malformed_bits(error,
                                          "Asset registry entry count exceeds BitArray range");
                }
                const std::int32_t expected_bits = static_cast<std::int32_t>(item_count);
                const std::size_t expected_words =
                    (static_cast<std::size_t>(expected_bits) + kBitsPerWord - 1U) / kBitsPerWord;
                if (bits->num_bits != expected_bits || bits->words.size() != expected_words) {
                    return malformed_bits(
                        error, "Asset registry used-in-game TBitArray does not match entry count");
                }
                effective = bits->get(static_cast<std::int32_t>(entry_index)) ? 1U : 0U;
            }
            *out_used_in_game = effective;
            return UASSET_OK;
        });
}

} // extern "C"
