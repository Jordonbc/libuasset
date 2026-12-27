// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_WORLD_ALLOCATION_SWEEP_SUPPORT_H
#define LIBUASSET_TESTS_SUPPORT_WORLD_ALLOCATION_SWEEP_SUPPORT_H

/**
 * Shared world-family allocation-failure sweep helpers and synthetic fixtures.
 *
 * The helpers in this header require an observed failure point for every swept
 * export, verify structured internal errors, byte-stable outputs on failure,
 * cleanup of successful outputs, and live-allocation restoration. Allocation-free
 * probes invoke a valid success path with zero tracked allocations.
 */

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/base64.h"
#include "format/binary_types.h"
#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"
#include "support/world/world_asset_fixture.h"

namespace world_allocation {

using allocation_test::check_structured_internal;
using allocation_test::injected_call;
using allocation_test::kMaximumFailurePoints;
using allocation_test::live_allocations;
using allocation_test::object_bytes_equal;
using allocation_test::snapshot_object_bytes;
using allocation_test::SweepResult;
using world_asset_fixture::PackageOwner;

/** No-op success verifier for sweep cases without extra output checks. */
struct NoopVerify {
    template <typename Outputs> void operator()(const Outputs&) const noexcept {}
};

/** No-op cleanup for sweep cases with only scalar/fixed outputs. */
struct NoopCleanup {
    template <typename Outputs> void operator()(Outputs&) const noexcept {}
};

/**
 * Runs one valid operation through every injected allocation failure.
 *
 * Initializes outputs from `initial`, snapshots their exact bytes, requires at
 * least one observed failure point, checks structured internal errors and
 * unchanged failure outputs, verifies and cleans successful outputs, and checks
 * the tracked live-allocation baseline after every iteration.
 */
template <typename Outputs, typename OutputsInit, typename Operation, typename Verify,
          typename Cleanup>
void sweep_checked_case_with(const char* label, OutputsInit initial, Operation operation,
                             Verify verify, Cleanup cleanup) {
    const long baseline = live_allocations();
    long failure_points = 0;
    bool saw_success = false;
    for (long failure_index = 0; failure_index <= kMaximumFailurePoints; ++failure_index) {
        Outputs outputs = initial;
        const std::array<unsigned char, sizeof(Outputs)> before = snapshot_object_bytes(outputs);
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(
            failure_index, [&]() -> uasset_status { return operation(outputs, &error); });
        CHECK(!result.escaped_exception);
        if (result.escaped_exception) {
            break;
        }
        const bool failure_injected = result.allocation_attempts > failure_index;
        if (result.status == UASSET_OK) {
            CHECK(error.code == UASSET_OK);
            saw_success = true;
            verify(outputs);
            cleanup(outputs);
        } else if (failure_injected) {
            ++failure_points;
            if (!object_bytes_equal(outputs, before)) {
                std::fprintf(stderr, "output changed on failure for %s at failure index %ld\n",
                             label, failure_index);
            }
            CHECK(object_bytes_equal(outputs, before));
            if (error.section[0] == '\0') {
                std::fprintf(stderr, "empty error section for %s at failure index %ld: '%s'\n",
                             label, failure_index, error.message);
            }
            check_structured_internal(error);
        } else {
            std::fprintf(stderr, "unexpected no-failure status %d for %s: '%s'\n",
                         static_cast<int>(result.status), label, error.message);
            CHECK(result.status == UASSET_OK);
            break;
        }
        if (live_allocations() != baseline) {
            std::fprintf(stderr, "allocation imbalance for %s at failure index %ld: %ld vs %ld\n",
                         label, failure_index, live_allocations(), baseline);
        }
        CHECK(live_allocations() == baseline);
        if (!failure_injected) {
            break;
        }
    }
    CHECK(saw_success);
    CHECK(failure_points > 0);
    std::printf("[INFO] checked sweep %s: %ld failure point(s)\n", label, failure_points);
}

/** Runs one sweep case with default-initialized outputs. */
template <typename Outputs, typename Operation, typename Verify, typename Cleanup>
void sweep_checked_case(const char* label, Operation operation, Verify verify, Cleanup cleanup) {
    sweep_checked_case_with<Outputs>(label, Outputs{}, operation, verify, cleanup);
}

/** Runs one sweep case with default-initialized outputs and cleanup only. */
template <typename Outputs, typename Operation, typename Cleanup>
void sweep_checked_case(const char* label, Operation operation, Cleanup cleanup) {
    sweep_checked_case_with<Outputs>(label, Outputs{}, operation, NoopVerify{}, cleanup);
}

/** Runs one sweep case with default-initialized outputs and no verifier/cleanup. */
template <typename Outputs, typename Operation>
void sweep_checked_case(const char* label, Operation operation) {
    sweep_checked_case_with<Outputs>(label, Outputs{}, operation, NoopVerify{}, NoopCleanup{});
}

/** Calls one valid operation with allocation injection armed at index zero. */
template <typename Operation> void check_zero_alloc(const char* label, Operation operation) {
    const long baseline = live_allocations();
    uasset_error error{};
    std::memset(&error, 0x5A, sizeof(error));
    SweepResult result = injected_call(0, [&]() -> uasset_status { return operation(&error); });
    CHECK(!result.escaped_exception);
    CHECK(result.status == UASSET_OK);
    CHECK(result.allocation_attempts == 0);
    CHECK(error.code == UASSET_OK);
    CHECK(live_allocations() == baseline);
    if (result.allocation_attempts != 0) {
        std::fprintf(stderr, "allocation-free probe %s attempted %ld allocation(s)\n", label,
                     result.allocation_attempts);
    }
}

/** Parses ASCII text into an internal FString fixture value. */
inline bool set_fstring(libuasset::FString& out, const char* text) {
    libuasset::ValueResult<libuasset::FString> parsed = libuasset::FString::from_ascii(text);
    if (!parsed) {
        return false;
    }
    out = std::move(*parsed);
    return true;
}

/** Encodes one Base64 ActorMetaData wrapper with explicit version entries. */
inline std::string encode_metadata(const std::vector<libuasset::Guid>& keys,
                                   const std::vector<int32_t>& versions,
                                   const std::vector<uint8_t>& descriptor) {
    std::vector<uint8_t> raw;
    world_asset_fixture::put32(raw, static_cast<uint32_t>(keys.size()));
    for (size_t index = 0U; index < keys.size(); ++index) {
        world_asset_fixture::put32(raw, keys[index].a);
        world_asset_fixture::put32(raw, keys[index].b);
        world_asset_fixture::put32(raw, keys[index].c);
        world_asset_fixture::put32(raw, keys[index].d);
        world_asset_fixture::put32(raw, static_cast<uint32_t>(versions[index]));
    }
    raw.insert(raw.end(), descriptor.begin(), descriptor.end());
    return libuasset::encode_base64(raw);
}

/** Adds one package-local synthetic asset-registry object with exact tags. */
inline void add_registry_object(uasset_package& package,
                                std::initializer_list<std::pair<const char*, const char*>> tags) {
    libuasset::RegistryObjectEntry entry;
    entry.tags.resize(tags.size());
    size_t index = 0U;
    for (const std::pair<const char*, const char*>& tag : tags) {
        CHECK(set_fstring(entry.tags[index].key, tag.first));
        CHECK(set_fstring(entry.tags[index].value, tag.second));
        ++index;
    }
    package.package.asset_registry.present = true;
    package.package.asset_registry.objects.push_back(std::move(entry));
}

/**
 * Synthetic un-swapped package builder for world-family fixtures.
 *
 * The base name table always reserves indices 0..3 for None, CoreUObject,
 * Class and /Script/Engine. Extra names are deduplicated so multiple imports
 * and exports can share them.
 */
class SyntheticPackage {
  public:
    SyntheticPackage() : package_(uasset_package_create(nullptr), uasset_package_release) {
        if (package_ == nullptr) {
            return;
        }
        valid_ = add_known("None") == 0U && add_known("/Script/CoreUObject") == 1U &&
                 add_known("Class") == 2U && add_known("/Script/Engine") == 3U;
        if (valid_) {
            package_->package.summary.versions.ue4 = 522;
            package_->package.summary.versions.ue5 = 1018;
            package_->package.byte_swapped = false;
            package_->package.summary.byte_swapped = false;
        }
    }

    /** Returns whether construction completed successfully. */
    bool valid() const {
        return valid_;
    }

    /** Returns the mutable package handle for fixture setup. */
    uasset_package* get() const {
        return package_.get();
    }

    /** Transfers package ownership to caller after fixture setup. */
    PackageOwner release() {
        return std::move(package_);
    }

    /** Returns a stable name-table index, adding the name if needed. */
    uint32_t name(const char* text) {
        if (!valid_ || text == nullptr) {
            return UINT32_MAX;
        }
        for (const std::pair<std::string, uint32_t>& entry : names_) {
            if (entry.first == text) {
                return entry.second;
            }
        }
        return add_known(text);
    }

    /** Adds one class import for /Script/Engine.<class_name>. */
    uint32_t add_class_import(const char* class_name) {
        const uint32_t object_name = name(class_name);
        return add_import(object_name, 3U, 1U, 0);
    }

    /** Adds one import with the shared CoreUObject Class class identity. */
    uint32_t add_import(uint32_t object_name, uint32_t package_name, uint8_t has_package_name,
                        int32_t outer_index) {
        if (!valid_ || package_ == nullptr) {
            return UINT32_MAX;
        }
        uasset_import_info imported;
        std::memset(&imported, 0, sizeof(imported));
        imported.class_package.index = 1;
        imported.class_name.index = 2;
        imported.object_name.index = static_cast<int32_t>(object_name);
        imported.package_name.index = static_cast<int32_t>(package_name);
        imported.has_package_name = has_package_name;
        imported.outer_index = outer_index;
        uint32_t index = UINT32_MAX;
        if (uasset_package_add_import(package_.get(), &imported, &index, nullptr) != UASSET_OK) {
            return UINT32_MAX;
        }
        return index;
    }

    /** Adds one export with optional script offsets. */
    uint32_t add_export(uint32_t class_import, uint32_t object_name,
                        const std::vector<uint8_t>& payload, int64_t script_start,
                        int64_t script_end, int32_t outer_index = 0) {
        if (!valid_ || package_ == nullptr) {
            return UINT32_MAX;
        }
        uasset_export_info entry;
        std::memset(&entry, 0, sizeof(entry));
        entry.class_index = -static_cast<int32_t>(class_import) - 1;
        entry.outer_index = outer_index;
        entry.object_name.index = static_cast<int32_t>(object_name);
        entry.first_export_dependency = -1;
        if (script_end >= 0) {
            entry.has_script_offsets = 1U;
            entry.script_serialization_start_offset = script_start;
            entry.script_serialization_end_offset = script_end;
        }
        uint32_t index = UINT32_MAX;
        if (uasset_package_add_export(package_.get(), &entry, payload.data(), payload.size(),
                                      &index, nullptr) != UASSET_OK) {
            return UINT32_MAX;
        }
        return index;
    }

    /** Sets the package summary package name for path-sensitive fixtures. */
    bool set_package_name(const char* text) {
        return package_ != nullptr && set_fstring(package_->package.summary.package_name, text);
    }

  private:
    uint32_t add_known(const char* text) {
        if (package_ == nullptr) {
            return UINT32_MAX;
        }
        uint32_t index = UINT32_MAX;
        if (uasset_package_add_name(package_.get(), text, &index, nullptr) != UASSET_OK) {
            return UINT32_MAX;
        }
        names_.push_back({text, index});
        return index;
    }

    PackageOwner package_{nullptr, uasset_package_release};
    std::vector<std::pair<std::string, uint32_t>> names_;
    bool valid_ = false;
};

/** Builds an object-reference array value (count followed by int32 indices). */
inline std::vector<uint8_t> object_array(const std::vector<int32_t>& references) {
    std::vector<uint8_t> value;
    world_asset_fixture::put32(value, static_cast<uint32_t>(references.size()));
    for (int32_t reference : references) {
        world_asset_fixture::put32(value, static_cast<uint32_t>(reference));
    }
    return value;
}

/** Builds a Name-reference array value (count followed by FName refs). */
inline std::vector<uint8_t> name_array(const std::vector<std::pair<uint32_t, uint32_t>>& names) {
    std::vector<uint8_t> value;
    world_asset_fixture::put32(value, static_cast<uint32_t>(names.size()));
    for (const std::pair<uint32_t, uint32_t>& entry : names) {
        world_asset_fixture::put_name(value, static_cast<int32_t>(entry.first),
                                      static_cast<int32_t>(entry.second));
    }
    return value;
}

/** Builds a generic bool32-prefixed FName array value (data-layer names). */
inline std::vector<uint8_t>
bool_name_array(bool flag, const std::vector<std::pair<uint32_t, uint32_t>>& names) {
    std::vector<uint8_t> value;
    world_asset_fixture::put_bool32(value, flag);
    world_asset_fixture::put32(value, static_cast<uint32_t>(names.size()));
    for (const std::pair<uint32_t, uint32_t>& entry : names) {
        world_asset_fixture::put_name(value, static_cast<int32_t>(entry.first),
                                      static_cast<int32_t>(entry.second));
    }
    return value;
}

} // namespace world_allocation

#endif // LIBUASSET_TESTS_SUPPORT_WORLD_ALLOCATION_SWEEP_SUPPORT_H
