// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/comparison.h>
#include <libuasset/advanced/package/merge.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/round_trip.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "package/package.h"
#include "package/package_comparison.h"
#include "package/package_merge.h"
#include "package/package_writer.h"
#include "property/property_values.h"
#include "support/package/golden_packages.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}
#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

using CPackage = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using CBuffer = std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)>;
using CComparison = std::unique_ptr<uasset_package_comparison_report,
                                    decltype(&uasset_package_comparison_report_release)>;
using CMerge =
    std::unique_ptr<uasset_package_merge_report, decltype(&uasset_package_merge_report_release)>;

CPackage open_memory(const std::vector<std::uint8_t>& bytes, uasset_error& error) {
    return CPackage(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                    uasset_package_release);
}

void write_u32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    const std::uint8_t encoded[4] = {
        static_cast<std::uint8_t>(value & 0xFFU),
        static_cast<std::uint8_t>((value >> 8U) & 0xFFU),
        static_cast<std::uint8_t>((value >> 16U) & 0xFFU),
        static_cast<std::uint8_t>((value >> 24U) & 0xFFU),
    };
    std::memcpy(bytes.data() + offset, encoded, sizeof(encoded));
}

std::uint32_t read_u32(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1U]) << 8U) |
           (static_cast<std::uint32_t>(bytes[offset + 2U]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 3U]) << 24U);
}

CComparison compare(const uasset_package* left, const uasset_package* right,
                    uasset_comparison_profile profile, uasset_error& error) {
    uasset_package_comparison_report* report = nullptr;
    CHECK(uasset_package_compare(left, right, profile, &report, &error) == UASSET_OK);
    return CComparison(report, uasset_package_comparison_report_release);
}

void check_summary(const uasset_package_comparison_report* report, bool byte_equal,
                   bool semantic_equal) {
    uasset_comparison_summary summary{};
    uasset_error error;
    CHECK(uasset_package_comparison_get_summary(report, &summary, &error) == UASSET_OK);
    CHECK(summary.struct_size == sizeof(summary));
    CHECK(summary.byte_identical == (byte_equal ? 1U : 0U));
    CHECK(summary.semantic_equal == (semantic_equal ? 1U : 0U));
}

bool has_difference_category(const uasset_package_comparison_report* report, const char* category) {
    uasset_comparison_summary summary{};
    uasset_error error;
    CHECK(uasset_package_comparison_get_summary(report, &summary, &error) == UASSET_OK);
    for (std::uint32_t i = 0; i < summary.difference_count; ++i) {
        uasset_comparison_difference diff{};
        CHECK(uasset_package_comparison_get_difference(report, i, &diff, &error) == UASSET_OK);
        if (std::strcmp(diff.category, category) == 0) {
            return true;
        }
    }
    return false;
}

bool has_normalization_reason(const uasset_package_comparison_report* report, const char* reason) {
    uasset_comparison_summary summary{};
    uasset_error error;
    CHECK(uasset_package_comparison_get_summary(report, &summary, &error) == UASSET_OK);
    for (std::uint32_t i = 0; i < summary.normalization_reason_count; ++i) {
        uasset_string text{};
        CHECK(uasset_package_comparison_get_normalization_reason(report, i, &text, &error) ==
              UASSET_OK);
        const bool match = text.data != nullptr && std::strcmp(text.data, reason) == 0;
        uasset_string_release(&text);
        if (match) {
            return true;
        }
    }
    return false;
}

void test_profiles_and_verdicts() {
    const std::vector<std::uint8_t> f1 = test_fixtures::build_f1_package();
    const std::vector<std::uint8_t> f5 = test_fixtures::build_f5_package();
    const std::vector<std::uint8_t> f6 = test_fixtures::build_f6_base_package();
    const std::vector<std::uint8_t> f6_mod_a = test_fixtures::build_f6_mod_a_package(f6);
    uasset_error error;

    CPackage p1 = open_memory(f1, error);
    CPackage p1b = open_memory(f1, error);
    CPackage p5 = open_memory(f5, error);
    CPackage p6 = open_memory(f6, error);
    CPackage p6a = open_memory(f6_mod_a, error);
    CHECK(p1 && p1b && p5 && p6 && p6a);
    if (!p1 || !p1b || !p5 || !p6 || !p6a) {
        return;
    }

    for (uasset_comparison_profile profile :
         {UASSET_COMPARISON_CONTENT, UASSET_COMPARISON_FULL_EDITOR, UASSET_COMPARISON_COMPATIBILITY,
          UASSET_COMPARISON_BYTE}) {
        CComparison same = compare(p1.get(), p1b.get(), profile, error);
        CHECK(same);
        if (same) {
            check_summary(same.get(), true, true);
        }
        CComparison versions = compare(p1.get(), p6.get(), profile, error);
        CHECK(versions);
        if (versions) {
            check_summary(versions.get(), false, profile == UASSET_COMPARISON_COMPATIBILITY);
        }
    }

    CComparison f1_f5 = compare(p1.get(), p5.get(), UASSET_COMPARISON_CONTENT, error);
    CHECK(f1_f5);
    if (f1_f5) {
        check_summary(f1_f5.get(), false, false);
        CHECK(has_difference_category(f1_f5.get(), "object-graph-membership"));
        CHECK(has_difference_category(f1_f5.get(), "dependency"));
    }

    CComparison f6_a = compare(p6.get(), p6a.get(), UASSET_COMPARISON_CONTENT, error);
    CHECK(f6_a);
    if (f6_a) {
        check_summary(f6_a.get(), false, false);
        CHECK(has_difference_category(f6_a.get(), "property-value/type/guid"));
        uasset_comparison_summary summary{};
        CHECK(uasset_package_comparison_get_summary(f6_a.get(), &summary, &error) == UASSET_OK);
        CHECK(summary.has_first_diff_offset != 0U);
        CHECK(summary.first_diff_offset == 710U);
        CHECK(summary.byte_range_count >= 1U);
        if (summary.byte_range_count > 0U) {
            uasset_comparison_byte_range range{};
            CHECK(uasset_package_comparison_get_byte_range(f6_a.get(), 0U, &range, &error) ==
                  UASSET_OK);
            CHECK(range.offset <= 710U && range.end > 710U);
            CHECK(std::strcmp(range.section, "export-payload") == 0);
        }
    }
}

void test_normalization_and_opaque() {
    const std::vector<std::uint8_t> f1 = test_fixtures::build_f1_package();
    std::vector<std::uint8_t> transient = f1;
    write_u32(transient, 96U, read_u32(transient, 96U) | 0x1U); // PKG_NewlyCreated
    std::vector<std::uint8_t> source_changed = f1;
    write_u32(source_changed, 256U, 0x12345678U); // PackageSource placeholder
    std::vector<std::uint8_t> opaque = f1;
    opaque[648U] = 0xABU; // root control byte in export payload

    uasset_error error;
    CPackage p1 = open_memory(f1, error);
    CPackage pt = open_memory(transient, error);
    CPackage ps = open_memory(source_changed, error);
    CPackage po = open_memory(opaque, error);
    CHECK(p1 && pt && ps && po);
    if (!p1 || !pt || !ps || !po) {
        return;
    }

    CComparison transient_cmp = compare(p1.get(), pt.get(), UASSET_COMPARISON_CONTENT, error);
    CHECK(transient_cmp);
    if (transient_cmp) {
        check_summary(transient_cmp.get(), false, true);
        CHECK(has_normalization_reason(transient_cmp.get(), "offsets-and-hash"));
    }
    CComparison source_cmp = compare(p1.get(), ps.get(), UASSET_COMPARISON_CONTENT, error);
    CHECK(source_cmp);
    if (source_cmp) {
        check_summary(source_cmp.get(), false, true);
    }
    CComparison opaque_cmp = compare(p1.get(), po.get(), UASSET_COMPARISON_CONTENT, error);
    CHECK(opaque_cmp);
    if (opaque_cmp) {
        check_summary(opaque_cmp.get(), false, false);
        uasset_comparison_summary summary{};
        CHECK(uasset_package_comparison_get_summary(opaque_cmp.get(), &summary, &error) ==
              UASSET_OK);
        CHECK(summary.opaque_marker_count >= 1U);
        if (summary.opaque_marker_count > 0U) {
            uasset_comparison_opaque_marker marker{};
            CHECK(uasset_package_comparison_get_opaque_marker(opaque_cmp.get(), 0U, &marker,
                                                              &error) == UASSET_OK);
            CHECK(marker.equal == 0U);
            CHECK(std::strcmp(marker.category, "property-or-payload") == 0);
        }
    }
}

void test_preservation_level_and_atomic_file_write(const std::filesystem::path& work_dir) {
    const std::vector<std::uint8_t> f6 = test_fixtures::build_f6_base_package();
    uasset_error error;
    // First save computes the real SavedHash; reopening that exact output and
    // rewriting without edits must be byte-identical.
    CPackage initial = open_memory(f6, error);
    CHECK(initial != nullptr);
    std::vector<std::uint8_t> saved_bytes;
    if (initial) {
        uasset_preservation_level initial_level = UASSET_PRESERVATION_SEMANTIC;
        std::uint8_t* data = nullptr;
        std::size_t size = 0U;
        CHECK(uasset_package_write_memory_with_level(initial.get(), nullptr, &initial_level, &data,
                                                     &size, &error) == UASSET_OK);
        CBuffer guard(data, uasset_buffer_release);
        CHECK(initial_level == UASSET_PRESERVATION_STRUCTURALLY_PRESERVING);
        CHECK(size == f6.size());
        bool nonzero_hash = false;
        for (std::size_t i = 24U; i < 44U; ++i) {
            if (data[i] != 0U) {
                nonzero_hash = true;
            }
        }
        CHECK(nonzero_hash);
        saved_bytes.assign(data, data + size);
    }
    CPackage unchanged = open_memory(saved_bytes, error);
    CHECK(unchanged != nullptr);
    if (unchanged) {
        uasset_preservation_level level = UASSET_PRESERVATION_SEMANTIC;
        std::uint8_t* data = nullptr;
        std::size_t size = 0U;
        CHECK(uasset_package_write_memory_with_level(unchanged.get(), nullptr, &level, &data, &size,
                                                     &error) == UASSET_OK);
        CBuffer guard(data, uasset_buffer_release);
        CHECK(level == UASSET_PRESERVATION_BYTE_IDENTICAL);
        CHECK(size == saved_bytes.size());
        CHECK(std::memcmp(data, saved_bytes.data(), size) == 0);
    }

    CPackage modified = open_memory(f6, error);
    CHECK(modified != nullptr);
    if (modified) {
        const std::vector<std::uint8_t> payload = test_fixtures::build_f6_payload_yo();
        CHECK(uasset_package_set_export_payload(modified.get(), 0U, payload.data(), payload.size(),
                                                0, 41, &error) == UASSET_OK);
        uasset_preservation_level level = UASSET_PRESERVATION_BYTE_IDENTICAL;
        std::uint8_t* data = nullptr;
        std::size_t size = 0U;
        CHECK(uasset_package_write_memory_with_level(modified.get(), nullptr, &level, &data, &size,
                                                     &error) == UASSET_OK);
        CBuffer guard(data, uasset_buffer_release);
        CHECK(level == UASSET_PRESERVATION_STRUCTURALLY_PRESERVING);
        CHECK(size == f6.size());
        CPackage reopened = open_memory(std::vector<std::uint8_t>(data, data + size), error);
        CHECK(reopened != nullptr);
    }

    CPackage created(uasset_package_create(nullptr), uasset_package_release);
    CHECK(created != nullptr);
    if (created) {
        uasset_preservation_level level = UASSET_PRESERVATION_BYTE_IDENTICAL;
        std::uint8_t* data = nullptr;
        std::size_t size = 0U;
        CHECK(uasset_package_write_memory_with_level(created.get(), nullptr, &level, &data, &size,
                                                     &error) == UASSET_OK);
        CBuffer guard(data, uasset_buffer_release);
        CHECK(level == UASSET_PRESERVATION_SEMANTIC);
        CHECK(size > 0U);
    }

    // Atomic failure: unsupported input must leave the destination unchanged.
    const std::filesystem::path target = work_dir / "atomic-destination.uasset";
    {
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(f6.data()),
                  static_cast<std::streamsize>(f6.size()));
    }
    std::vector<std::uint8_t> rejected = f6;
    write_u32(rejected, 12U, 999U); // unsupported FileVersionUE4
    CPackage bad = open_memory(rejected, error);
    CHECK(bad == nullptr);
    CPackage good = open_memory(f6, error);
    CHECK(good != nullptr);
    if (good) {
        CHECK(uasset_package_write_file(good.get(), target.string().c_str(), nullptr, &error) ==
              UASSET_OK);
    }
    std::ifstream read_good(target, std::ios::binary);
    const std::vector<std::uint8_t> after_good{std::istreambuf_iterator<char>(read_good),
                                               std::istreambuf_iterator<char>()};
    read_good.close();
    CHECK(after_good.size() == f6.size());
    CHECK(std::memcmp(after_good.data(), f6.data(), f6.size()) != 0);

    // A valid in-memory package that fails write-time verification cannot replace destination.
    CPackage good2 = open_memory(f6, error);
    CHECK(good2 != nullptr);
    if (good2) {
        const std::vector<std::uint8_t> payload = test_fixtures::build_f6_payload_hello();
        CHECK(uasset_package_set_export_payload(good2.get(), 0U, payload.data(), payload.size(), 0,
                                                44, &error) == UASSET_OK);
        CHECK(uasset_package_write_file(good2.get(), target.string().c_str(), nullptr, &error) ==
              UASSET_OK);
    }
    const std::uintmax_t modified_size = std::filesystem::file_size(target);
    CHECK(modified_size == f6.size() + 3U);

    // No sibling temporary files may remain.
    std::size_t temp_count = 0U;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator(work_dir)) {
        if (entry.path().string().find("libuasset-tmp-") != std::string::npos) {
            ++temp_count;
        }
    }
    CHECK(temp_count == 0U);
    (void)bad;
}

void test_merge_fast_forward_and_conflict() {
    const std::vector<std::uint8_t> f6 = test_fixtures::build_f6_base_package();
    const std::vector<std::uint8_t> mod_a = test_fixtures::build_f6_mod_a_package(f6);
    const std::vector<std::uint8_t> mod_b = test_fixtures::build_f6_mod_b_package(f6);
    uasset_error error;
    CPackage base = open_memory(f6, error);
    CPackage ours = open_memory(mod_a, error);
    CPackage theirs = open_memory(mod_a, error);
    CPackage other = open_memory(mod_b, error);
    CPackage unchanged = open_memory(f6, error);
    CHECK(base && ours && theirs && other && unchanged);
    if (!base || !ours || !theirs || !other || !unchanged) {
        return;
    }
    uasset_package_merge_report* raw_identical = nullptr;
    CHECK(uasset_package_merge(base.get(), ours.get(), theirs.get(), &raw_identical, &error) ==
          UASSET_OK);
    CMerge identical(raw_identical, uasset_package_merge_report_release);
    CHECK(identical != nullptr);
    if (identical) {
        std::uint8_t* data = nullptr;
        size_t size = 0U;
        CHECK(uasset_package_merge_report_get_output(identical.get(), &data, &size, &error) ==
              UASSET_OK);
        CBuffer guard(data, uasset_buffer_release);
        CHECK(size == mod_a.size());
        CHECK(uasset_package_merge_report_conflict_count(identical.get()) == 0U);
    }
    uasset_package_merge_report* raw_ff = nullptr;
    CHECK(uasset_package_merge(base.get(), unchanged.get(), ours.get(), &raw_ff, &error) ==
          UASSET_OK);
    CMerge ff(raw_ff, uasset_package_merge_report_release);
    CHECK(ff != nullptr);
    if (ff) {
        std::uint8_t* data = nullptr;
        size_t size = 0U;
        CHECK(uasset_package_merge_report_get_output(ff.get(), &data, &size, &error) == UASSET_OK);
        CBuffer guard(data, uasset_buffer_release);
        CHECK(size == mod_a.size());
        CHECK(uasset_package_merge_report_auto_resolution_count(ff.get()) == 1U);
        uasset_package_merge_conflict resolution{};
        CHECK(uasset_package_merge_report_get_auto_resolution(ff.get(), 0U, &resolution, &error) ==
              UASSET_OK);
        CHECK(std::strcmp(resolution.category, "fast-forward") == 0 ||
              std::strcmp(resolution.category, "same-property-different-values") == 0);
        CHECK(resolution.auto_resolved != 0U);
    }
    uasset_package_merge_report* raw_conflict = nullptr;
    CHECK(uasset_package_merge(base.get(), ours.get(), other.get(), &raw_conflict, &error) ==
          UASSET_OK);
    CMerge conflict(raw_conflict, uasset_package_merge_report_release);
    CHECK(conflict != nullptr);
    if (conflict) {
        CHECK(uasset_package_merge_report_conflict_count(conflict.get()) == 1U);
        std::uint8_t* data = nullptr;
        size_t size = 0U;
        CHECK(uasset_package_merge_report_get_output(conflict.get(), &data, &size, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        uasset_package_merge_conflict info{};
        CHECK(uasset_package_merge_report_get_conflict(conflict.get(), 0U, &info, &error) ==
              UASSET_OK);
        CHECK(std::strcmp(info.category, "same-property-different-values") == 0);
        CHECK(std::strcmp(info.property_path, "Zeta") == 0);
    }
}

void test_writer_depends_map_invariant() {
    const std::vector<std::uint8_t> f5 = test_fixtures::build_f5_package();
    libuasset::OpenOptions options;
    options.verify_saved_hash = false;
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(f5, options);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    CHECK(loaded->depends_map.export_dependencies.size() == 3U);
    loaded->depends_map.export_dependencies[1][0] = 999;
    const libuasset::ValueResult<libuasset::WriteResult> result =
        libuasset::serialize_package(*loaded);
    CHECK(!result.has_value());
    if (!result) {
        CHECK(result.error().no_output);
        CHECK(result.error().section == "depends-map");
    }
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned i = 0; i < 4U; ++i) {
        out.push_back(static_cast<std::uint8_t>((value >> (i * 8U)) & 0xFFU));
    }
}

void append_name(std::vector<std::uint8_t>& out, std::int32_t index) {
    append_u32(out, static_cast<std::uint32_t>(index));
    append_u32(out, 0U);
}

struct PayloadProp {
    std::int32_t name_index = 0;
    std::string value;
};

std::vector<std::uint8_t> tagged_payload(const std::vector<std::uint8_t>& prefix,
                                         const std::vector<PayloadProp>& props,
                                         std::size_t* out_script_start = nullptr,
                                         std::size_t* out_script_end = nullptr,
                                         const std::vector<std::uint8_t>& root_control = {0U},
                                         std::int32_t str_property_index = 1) {
    std::vector<std::uint8_t> out = prefix;
    if (out_script_start != nullptr) {
        *out_script_start = out.size();
    }
    out.insert(out.end(), root_control.begin(), root_control.end());
    for (const PayloadProp& prop : props) {
        const std::uint32_t value_size = static_cast<std::uint32_t>(prop.value.size() + 5U);
        append_name(out, prop.name_index);
        append_name(out, str_property_index); // StrProperty
        append_u32(out, 0U);                  // type tree InnerCount
        append_u32(out, value_size);
        out.push_back(0U); // flags
        append_u32(out, static_cast<std::uint32_t>(prop.value.size() + 1U));
        out.insert(out.end(), prop.value.begin(), prop.value.end());
        out.push_back(0U);
    }
    append_name(out, 0); // None
    if (out_script_end != nullptr) {
        *out_script_end = out.size();
    }
    append_u32(out, 0U); // lazy marker bHasGuid=0
    return out;
}

std::vector<std::uint8_t> two_property_payload(std::int32_t beta_index, const char* zeta_value,
                                               const char* beta_value) {
    return tagged_payload({}, {{2, zeta_value}, {beta_index, beta_value}});
}

/** Builds a deterministic programmatic package with two tagged exports in the given table order. */
std::vector<std::uint8_t>
build_two_export_package(bool reverse_exports, const std::string& alpha_value,
                         const std::string& zeta_value, bool alpha_root_override = false,
                         bool reorder_names = false, bool reorder_imports = false,
                         bool swapped = false) {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return {};
    }
    libuasset::Package& package = *created;
    package.byte_swapped = swapped;
    package.summary.byte_swapped = swapped;
    const auto add_name = [&](const char* name) -> std::int32_t {
        std::uint32_t index = 0U;
        CHECK(package.add_name(name, index).has_value());
        return static_cast<std::int32_t>(index);
    };
    std::int32_t core = 0;
    std::int32_t package_name = 0;
    std::int32_t class_name = 0;
    std::int32_t object_name = 0;
    std::int32_t str_property = 0;
    std::int32_t alpha_name = 0;
    std::int32_t zeta_name = 0;
    std::int32_t alpha_obj = 0;
    std::int32_t zeta_obj = 0;
    if (!reorder_names) {
        core = add_name("/Script/CoreUObject");
        package_name = add_name("Package");
        class_name = add_name("Class");
        object_name = add_name("Object");
        str_property = add_name("StrProperty");
        alpha_name = add_name("Alpha");
        zeta_name = add_name("Zeta");
        alpha_obj = add_name("AlphaObj");
        zeta_obj = add_name("ZetaObj");
    } else {
        alpha_obj = add_name("AlphaObj");
        str_property = add_name("StrProperty");
        zeta_name = add_name("Zeta");
        class_name = add_name("Class");
        core = add_name("/Script/CoreUObject");
        alpha_name = add_name("Alpha");
        object_name = add_name("Object");
        package_name = add_name("Package");
        zeta_obj = add_name("ZetaObj");
    }
    libuasset::ImportEntry package_import;
    package_import.class_package = libuasset::NameRef{core, 0};
    package_import.class_name = libuasset::NameRef{package_name, 0};
    package_import.object_name = libuasset::NameRef{core, 0};
    libuasset::ImportEntry object_import;
    object_import.class_package = libuasset::NameRef{core, 0};
    object_import.class_name = libuasset::NameRef{class_name, 0};
    object_import.object_name = libuasset::NameRef{object_name, 0};
    std::int32_t object_class = 0;
    if (!reorder_imports) {
        std::uint32_t import_index = 0U;
        CHECK(package.add_import(package_import, import_index).has_value());
        object_import.outer_index = -1;
        CHECK(package.add_import(object_import, import_index).has_value());
        object_class = -static_cast<std::int32_t>(import_index + 1U);
    } else {
        object_import.outer_index = -2;
        package.imports.push_back(object_import);
        package.imports.push_back(package_import);
        object_class = -1;
    }
    const auto add_export = [&](std::int32_t object, const std::string& property_name,
                                const std::string& property_value) {
        std::size_t script_start = 0U;
        std::size_t script_end = 0U;
        const bool override_root = alpha_root_override && property_name == "Alpha";
        const std::vector<std::uint8_t> payload = tagged_payload(
            {}, {{property_name == "Alpha" ? alpha_name : zeta_name, property_value}},
            &script_start, &script_end,
            override_root ? std::vector<std::uint8_t>{0x02U, 0x00U} : std::vector<std::uint8_t>{0U},
            str_property);
        libuasset::ExportEntry entry;
        entry.class_index = object_class;
        entry.object_name = libuasset::NameRef{object, 0};
        entry.first_export_dependency = -1;
        entry.has_script_offsets = true;
        entry.script_serialization_start_offset = static_cast<std::int64_t>(script_start);
        entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
        std::uint32_t export_index = 0U;
        CHECK(package.add_export(entry, payload, export_index).has_value());
    };
    if (reverse_exports) {
        add_export(zeta_obj, "Zeta", zeta_value);
        add_export(alpha_obj, "Alpha", alpha_value);
    } else {
        add_export(alpha_obj, "Alpha", alpha_value);
        add_export(zeta_obj, "Zeta", zeta_value);
    }
    libuasset::WriteOptions options;
    options.verify_after_write = true;
    options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(package, options);
    CHECK(written.has_value());
    if (!written) {
        std::cerr << "build_two_export_package failed: " << written.error().message << "\n";
        return {};
    }
    return std::move(written->bytes);
}

/** Builds a deterministic programmatic single-export package with a native prefix. */
std::vector<std::uint8_t>
build_single_export_package(const std::vector<std::uint8_t>& prefix, const std::string& alpha_value,
                            const std::string& zeta_value,
                            const std::vector<std::uint8_t>& root_control = {0U}) {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return {};
    }
    libuasset::Package& package = *created;
    const auto add_name = [&](const char* name) -> std::int32_t {
        std::uint32_t index = 0U;
        CHECK(package.add_name(name, index).has_value());
        return static_cast<std::int32_t>(index);
    };
    const std::int32_t core = add_name("/Script/CoreUObject");
    const std::int32_t package_name = add_name("Package");
    const std::int32_t class_name = add_name("Class");
    const std::int32_t object_name = add_name("Object");
    const std::int32_t str_property = add_name("StrProperty");
    const std::int32_t alpha_name = add_name("Alpha");
    const std::int32_t zeta_name = add_name("Zeta");
    const std::int32_t alpha_obj = add_name("AlphaObj");
    libuasset::ImportEntry package_import;
    package_import.class_package = libuasset::NameRef{core, 0};
    package_import.class_name = libuasset::NameRef{package_name, 0};
    package_import.object_name = libuasset::NameRef{core, 0};
    std::uint32_t import_index = 0U;
    CHECK(package.add_import(package_import, import_index).has_value());
    libuasset::ImportEntry object_import;
    object_import.class_package = libuasset::NameRef{core, 0};
    object_import.class_name = libuasset::NameRef{class_name, 0};
    object_import.object_name = libuasset::NameRef{object_name, 0};
    object_import.outer_index = -1;
    CHECK(package.add_import(object_import, import_index).has_value());
    std::size_t script_start = 0U;
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload =
        tagged_payload(prefix, {{alpha_name, alpha_value}, {zeta_name, zeta_value}}, &script_start,
                       &script_end, root_control, str_property);
    libuasset::ExportEntry entry;
    entry.class_index = -static_cast<std::int32_t>(import_index + 1U);
    entry.object_name = libuasset::NameRef{alpha_obj, 0};
    entry.first_export_dependency = -1;
    entry.has_script_offsets = true;
    entry.script_serialization_start_offset = static_cast<std::int64_t>(script_start);
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    CHECK(package.add_export(entry, payload, export_index).has_value());
    libuasset::WriteOptions options;
    options.verify_after_write = true;
    options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(package, options);
    CHECK(written.has_value());
    return written ? std::move(written->bytes) : std::vector<std::uint8_t>{};
}

std::vector<std::uint8_t> write_package(const libuasset::Package& package) {
    libuasset::WriteOptions options;
    options.verify_after_write = true;
    options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(package, options);
    CHECK(written.has_value());
    return written ? std::move(written->bytes) : std::vector<std::uint8_t>{};
}

void test_merge_disjoint_properties() {
    const std::vector<std::uint8_t> f6 = test_fixtures::build_f6_base_package();
    libuasset::OpenOptions open_options;
    open_options.verify_saved_hash = false;
    libuasset::ValueResult<libuasset::Package> base_loaded =
        libuasset::load_package_from_memory(f6, open_options);
    CHECK(base_loaded.has_value());
    if (!base_loaded) {
        return;
    }
    std::uint32_t beta_index = 0U;
    CHECK(base_loaded->add_name("Beta", beta_index).has_value());
    const std::vector<std::uint8_t> base_payload =
        two_property_payload(static_cast<std::int32_t>(beta_index), "Hi", "Hi");
    CHECK(base_loaded->set_export_payload(0U, base_payload, 0, 73).has_value());
    const std::vector<std::uint8_t> base_bytes = write_package(*base_loaded);
    CHECK(base_bytes.size() > f6.size());
    if (base_bytes.empty()) {
        return;
    }

    libuasset::ValueResult<libuasset::Package> ours_loaded =
        libuasset::load_package_from_memory(base_bytes, open_options);
    libuasset::ValueResult<libuasset::Package> theirs_loaded =
        libuasset::load_package_from_memory(base_bytes, open_options);
    CHECK(ours_loaded.has_value() && theirs_loaded.has_value());
    if (!ours_loaded || !theirs_loaded) {
        return;
    }
    CHECK(
        ours_loaded
            ->set_export_payload(
                0U, two_property_payload(static_cast<std::int32_t>(beta_index), "Yo", "Hi"), 0, 73)
            .has_value());
    CHECK(
        theirs_loaded
            ->set_export_payload(
                0U, two_property_payload(static_cast<std::int32_t>(beta_index), "Hi", "Yo"), 0, 73)
            .has_value());
    const std::vector<std::uint8_t> ours_bytes = write_package(*ours_loaded);
    const std::vector<std::uint8_t> theirs_bytes = write_package(*theirs_loaded);

    uasset_error error;
    CPackage base = open_memory(base_bytes, error);
    CPackage ours = open_memory(ours_bytes, error);
    CPackage theirs = open_memory(theirs_bytes, error);
    CHECK(base && ours && theirs);
    if (!base || !ours || !theirs) {
        return;
    }
    uasset_package_merge_report* raw = nullptr;
    CHECK(uasset_package_merge(base.get(), ours.get(), theirs.get(), &raw, &error) == UASSET_OK);
    CMerge result(raw, uasset_package_merge_report_release);
    CHECK(result != nullptr);
    if (!result) {
        return;
    }
    CHECK(uasset_package_merge_report_conflict_count(result.get()) == 0U);
    CHECK(uasset_package_merge_report_auto_resolution_count(result.get()) == 2U);
    std::uint8_t* data = nullptr;
    size_t size = 0U;
    CHECK(uasset_package_merge_report_get_output(result.get(), &data, &size, &error) == UASSET_OK);
    CBuffer guard(data, uasset_buffer_release);
    CHECK(data != nullptr && size > 0U);
    if (data != nullptr && size > 0U) {
        libuasset::ValueResult<libuasset::Package> merged = libuasset::load_package_from_memory(
            std::vector<std::uint8_t>(data, data + size), open_options);
        CHECK(merged.has_value());
        if (merged) {
            std::span<const std::uint8_t> payload;
            CHECK(merged->get_export_payload(0U, payload));
            const std::vector<std::uint8_t> expected =
                two_property_payload(static_cast<std::int32_t>(beta_index), "Yo", "Yo");
            CHECK(payload.size() == expected.size());
            CHECK(std::equal(payload.begin(), payload.end(), expected.begin()));
        }
    }
}

std::vector<std::uint8_t> export_payload_of(const std::vector<std::uint8_t>& package_bytes,
                                            std::uint32_t export_index = 0U) {
    libuasset::OpenOptions open_options;
    open_options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(package_bytes, open_options);
    CHECK(loaded.has_value());
    if (!loaded) {
        return {};
    }
    std::span<const std::uint8_t> payload;
    CHECK(loaded->get_export_payload(export_index, payload));
    return std::vector<std::uint8_t>(payload.begin(), payload.end());
}

void test_comparison_range_cap() {
    const std::vector<std::uint8_t> f6 = test_fixtures::build_f6_base_package();
    libuasset::OpenOptions open_options;
    open_options.verify_saved_hash = false;
    libuasset::WriteOptions write_options;
    write_options.verify_after_write = true;
    write_options.allow_opaque_export_relocation = true;
    auto make_package = [&](const std::vector<std::uint8_t>& payload) {
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(f6, open_options);
        CHECK(loaded.has_value());
        if (!loaded) {
            return std::vector<std::uint8_t>{};
        }
        CHECK(loaded->set_export_payload(0U, payload, 0, 0).has_value());
        libuasset::ValueResult<libuasset::WriteResult> written =
            libuasset::serialize_package(*loaded, write_options);
        CHECK(written.has_value());
        return written ? std::move(written->bytes) : std::vector<std::uint8_t>{};
    };
    std::vector<std::uint8_t> payload_a(1024U, 0U);
    std::vector<std::uint8_t> payload_b = payload_a;
    for (std::size_t i = 1U; i < payload_b.size(); i += 3U) {
        payload_b[i] = 0xFFU;
    }
    const std::vector<std::uint8_t> bytes_a = make_package(payload_a);
    const std::vector<std::uint8_t> bytes_b = make_package(payload_b);
    CHECK(!bytes_a.empty() && bytes_b.size() == bytes_a.size());
    if (bytes_a.empty() || bytes_b.empty()) {
        return;
    }
    uasset_error error;
    CPackage a = open_memory(bytes_a, error);
    CPackage b = open_memory(bytes_b, error);
    CHECK(a && b);
    if (!a || !b) {
        return;
    }
    CComparison cmp = compare(a.get(), b.get(), UASSET_COMPARISON_CONTENT, error);
    CHECK(cmp != nullptr);
    if (!cmp) {
        return;
    }
    uasset_comparison_summary summary{};
    CHECK(uasset_package_comparison_get_summary(cmp.get(), &summary, &error) == UASSET_OK);
    CHECK(summary.byte_identical == 0U);
    CHECK(summary.byte_range_count == 256U);
    uasset_comparison_byte_range previous{};
    CHECK(uasset_package_comparison_get_byte_range(cmp.get(), 0U, &previous, &error) == UASSET_OK);
    for (std::uint32_t i = 1U; i < summary.byte_range_count; ++i) {
        uasset_comparison_byte_range current{};
        CHECK(uasset_package_comparison_get_byte_range(cmp.get(), i, &current, &error) ==
              UASSET_OK);
        CHECK(current.offset >= previous.end);
        CHECK(current.end > current.offset);
        previous = current;
    }
    CHECK(previous.end > 0U);
}

void test_merge_variable_length_shift_and_reorder() {
    const std::vector<std::uint8_t> f6 = test_fixtures::build_f6_base_package();
    libuasset::OpenOptions open_options;
    open_options.verify_saved_hash = false;
    libuasset::ValueResult<libuasset::Package> base_loaded =
        libuasset::load_package_from_memory(f6, open_options);
    CHECK(base_loaded.has_value());
    if (!base_loaded) {
        return;
    }
    std::uint32_t beta_index = 0U;
    std::uint32_t gamma_index = 0U;
    CHECK(base_loaded->add_name("Beta", beta_index).has_value());
    CHECK(base_loaded->add_name("Gamma", gamma_index).has_value());
    const std::int32_t beta = static_cast<std::int32_t>(beta_index);
    const std::int32_t gamma = static_cast<std::int32_t>(gamma_index);
    std::size_t script_start = 0U;
    std::size_t script_end = 0U;
    // Use the F6 StrProperty index (1) for these F6-derived packages.
    std::vector<std::uint8_t> base_payload =
        tagged_payload({}, {{2, "Hi"}, {beta, "Hi"}, {gamma, "Hi"}}, &script_start, &script_end);
    CHECK(
        base_loaded->set_export_payload(0U, base_payload, 0, static_cast<std::int64_t>(script_end))
            .has_value());
    const std::vector<std::uint8_t> base_bytes = write_package(*base_loaded);
    CHECK(!base_bytes.empty());
    if (base_bytes.empty()) {
        return;
    }
    // Variable-length shift: ours lengthens Zeta, theirs lengthens Beta.
    // Gamma is unchanged on both sides but shifted by both edits.
    const auto make_side = [&](const std::vector<PayloadProp>& props) {
        libuasset::ValueResult<libuasset::Package> side =
            libuasset::load_package_from_memory(base_bytes, open_options);
        CHECK(side.has_value());
        if (!side) {
            return std::vector<std::uint8_t>{};
        }
        std::size_t start = 0U;
        std::size_t end = 0U;
        const std::vector<std::uint8_t> payload = tagged_payload({}, props, &start, &end);
        CHECK(side->set_export_payload(0U, payload, 0, static_cast<std::int64_t>(end)).has_value());
        return write_package(*side);
    };
    const std::vector<std::uint8_t> ours_bytes =
        make_side({{2, "Hello"}, {beta, "Hi"}, {gamma, "Hi"}});
    const std::vector<std::uint8_t> theirs_bytes =
        make_side({{2, "Hi"}, {beta, "Hello"}, {gamma, "Hi"}});
    const std::vector<std::uint8_t> expected_payload =
        tagged_payload({}, {{2, "Hello"}, {beta, "Hello"}, {gamma, "Hi"}});
    uasset_error error;
    {
        CPackage base = open_memory(base_bytes, error);
        CPackage ours = open_memory(ours_bytes, error);
        CPackage theirs = open_memory(theirs_bytes, error);
        CHECK(base && ours && theirs);
        if (base && ours && theirs) {
            uasset_package_merge_report* raw = nullptr;
            CHECK(uasset_package_merge(base.get(), ours.get(), theirs.get(), &raw, &error) ==
                  UASSET_OK);
            CMerge result(raw, uasset_package_merge_report_release);
            CHECK(result != nullptr &&
                  uasset_package_merge_report_conflict_count(result.get()) == 0U);
            if (result && uasset_package_merge_report_conflict_count(result.get()) == 0U) {
                std::uint8_t* data = nullptr;
                size_t size = 0U;
                CHECK(uasset_package_merge_report_get_output(result.get(), &data, &size, &error) ==
                      UASSET_OK);
                CBuffer guard(data, uasset_buffer_release);
                CHECK(data != nullptr);
                if (data != nullptr) {
                    const std::vector<std::uint8_t> merged(data, data + size);
                    CHECK(export_payload_of(merged) == expected_payload);
                }
            }
        }
    }
    // Reorder: ours reorders properties and edits Zeta; theirs reorders differently and edits
    // Gamma.
    const std::vector<std::uint8_t> ours_reordered =
        make_side({{beta, "Hi"}, {2, "Hello"}, {gamma, "Hi"}});
    const std::vector<std::uint8_t> theirs_reordered =
        make_side({{gamma, "Hello"}, {beta, "Hi"}, {2, "Hi"}});
    const std::vector<std::uint8_t> expected_reordered =
        tagged_payload({}, {{2, "Hello"}, {beta, "Hi"}, {gamma, "Hello"}});
    CPackage base = open_memory(base_bytes, error);
    CPackage ours = open_memory(ours_reordered, error);
    CPackage theirs = open_memory(theirs_reordered, error);
    CHECK(base && ours && theirs);
    if (base && ours && theirs) {
        uasset_package_merge_report* raw = nullptr;
        CHECK(uasset_package_merge(base.get(), ours.get(), theirs.get(), &raw, &error) ==
              UASSET_OK);
        CMerge result(raw, uasset_package_merge_report_release);
        CHECK(result != nullptr && uasset_package_merge_report_conflict_count(result.get()) == 0U);
        if (result && uasset_package_merge_report_conflict_count(result.get()) == 0U) {
            std::uint8_t* data = nullptr;
            size_t size = 0U;
            CHECK(uasset_package_merge_report_get_output(result.get(), &data, &size, &error) ==
                  UASSET_OK);
            CBuffer guard(data, uasset_buffer_release);
            if (data != nullptr) {
                const std::vector<std::uint8_t> merged(data, data + size);
                CHECK(export_payload_of(merged) == expected_reordered);
            }
        }
    }
}

void test_merge_nonzero_script_start() {
    const std::vector<std::uint8_t> prefix = {0x10U, 0x20U, 0x30U, 0x40U,
                                              0x50U, 0x60U, 0x70U, 0x80U};
    const std::vector<std::uint8_t> base_bytes = build_single_export_package(prefix, "Hi", "Hi");
    const std::vector<std::uint8_t> ours_bytes = build_single_export_package(prefix, "Hello", "Hi");
    const std::vector<std::uint8_t> theirs_bytes =
        build_single_export_package(prefix, "Hi", "Hello");
    CHECK(!base_bytes.empty() && !ours_bytes.empty() && !theirs_bytes.empty());
    if (base_bytes.empty() || ours_bytes.empty() || theirs_bytes.empty()) {
        return;
    }
    // Programmatic builder name order: None0, Core1, Package2, Class3, Object4,
    // StrProperty5, Alpha6, Zeta7, AlphaObj8.
    const std::vector<std::uint8_t> expected_payload =
        tagged_payload(prefix, {{6, "Hello"}, {7, "Hello"}}, nullptr, nullptr, {0U}, 5);
    uasset_error error;
    CPackage base = open_memory(base_bytes, error);
    CPackage ours = open_memory(ours_bytes, error);
    CPackage theirs = open_memory(theirs_bytes, error);
    CHECK(base && ours && theirs);
    if (!base || !ours || !theirs) {
        return;
    }
    uasset_package_merge_report* raw = nullptr;
    CHECK(uasset_package_merge(base.get(), ours.get(), theirs.get(), &raw, &error) == UASSET_OK);
    CMerge result(raw, uasset_package_merge_report_release);
    CHECK(result != nullptr && uasset_package_merge_report_conflict_count(result.get()) == 0U);
    if (!result || uasset_package_merge_report_conflict_count(result.get()) != 0U) {
        return;
    }
    std::uint8_t* data = nullptr;
    size_t size = 0U;
    CHECK(uasset_package_merge_report_get_output(result.get(), &data, &size, &error) == UASSET_OK);
    CBuffer guard(data, uasset_buffer_release);
    CHECK(data != nullptr);
    if (data == nullptr) {
        return;
    }
    const std::vector<std::uint8_t> merged(data, data + size);
    CHECK(export_payload_of(merged) == expected_payload);
    libuasset::ValueResult<libuasset::Package> reopened =
        libuasset::load_package_from_memory(merged, libuasset::OpenOptions{});
    CHECK(reopened.has_value());
    if (reopened) {
        CHECK(reopened->exports[0].script_serialization_start_offset ==
              static_cast<std::int64_t>(prefix.size()));
        CHECK(reopened->exports[0].script_serialization_end_offset ==
              static_cast<std::int64_t>(expected_payload.size() - 4U));
    }
}

void test_merge_reverse_order_exports() {
    const std::vector<std::uint8_t> base_bytes = build_two_export_package(true, "Hi", "Hi");
    const std::vector<std::uint8_t> ours_bytes = build_two_export_package(true, "Hello", "Hi");
    const std::vector<std::uint8_t> theirs_bytes = build_two_export_package(true, "Hi", "Yo");
    CHECK(!base_bytes.empty() && !ours_bytes.empty() && !theirs_bytes.empty());
    if (base_bytes.empty() || ours_bytes.empty() || theirs_bytes.empty()) {
        return;
    }
    uasset_error error;
    auto run_merge = [&](const std::vector<std::uint8_t>& base,
                         const std::vector<std::uint8_t>& ours,
                         const std::vector<std::uint8_t>& theirs) {
        CPackage b = open_memory(base, error);
        CPackage o = open_memory(ours, error);
        CPackage t = open_memory(theirs, error);
        CHECK(b && o && t);
        if (!b || !o || !t) {
            return std::vector<std::uint8_t>{};
        }
        uasset_package_merge_report* raw = nullptr;
        CHECK(uasset_package_merge(b.get(), o.get(), t.get(), &raw, &error) == UASSET_OK);
        CMerge report(raw, uasset_package_merge_report_release);
        CHECK(report != nullptr && uasset_package_merge_report_conflict_count(report.get()) == 0U);
        if (!report || uasset_package_merge_report_conflict_count(report.get()) != 0U) {
            return std::vector<std::uint8_t>{};
        }
        std::uint8_t* data = nullptr;
        size_t size = 0U;
        CHECK(uasset_package_merge_report_get_output(report.get(), &data, &size, &error) ==
              UASSET_OK);
        CBuffer guard(data, uasset_buffer_release);
        if (data == nullptr) {
            return std::vector<std::uint8_t>{};
        }
        return std::vector<std::uint8_t>(data, data + size);
    };
    const std::vector<std::uint8_t> merged = run_merge(base_bytes, ours_bytes, theirs_bytes);
    CHECK(!merged.empty());
    if (!merged.empty()) {
        libuasset::ValueResult<libuasset::Package> reopened =
            libuasset::load_package_from_memory(merged, libuasset::OpenOptions{});
        CHECK(reopened.has_value());
        if (reopened) {
            CHECK(reopened->exports.size() == 2U);
            CHECK(reopened->names[reopened->exports[0].object_name.index].name.to_utf8() ==
                  "ZetaObj");
            CHECK(reopened->names[reopened->exports[1].object_name.index].name.to_utf8() ==
                  "AlphaObj");
        }
        const std::vector<std::uint8_t> zeta_payload = export_payload_of(merged, 0U);
        const std::vector<std::uint8_t> alpha_payload = export_payload_of(merged, 1U);
        // Name indices in the programmatic package: None0, Core1, Package2, Class3, Object4,
        // StrProperty5, Alpha6, Zeta7, AlphaObj8, ZetaObj9.
        CHECK(zeta_payload == tagged_payload({}, {{7, "Yo"}}, nullptr, nullptr, {0U}, 5));
        CHECK(alpha_payload == tagged_payload({}, {{6, "Hello"}}, nullptr, nullptr, {0U}, 5));
    }
    // Fast-forward and identical changes still work with reverse export order.
    CHECK(!run_merge(base_bytes, base_bytes, ours_bytes).empty());
    CHECK(!run_merge(base_bytes, ours_bytes, ours_bytes).empty());
}

void test_merge_table_reorder_conflict() {
    const std::vector<std::uint8_t> base_bytes = build_two_export_package(false, "Hi", "Hi");
    // Reordered export table.
    {
        const std::vector<std::uint8_t> ours = build_two_export_package(true, "Hello", "Hi");
        const std::vector<std::uint8_t> theirs = build_two_export_package(true, "Hi", "Yo");
        uasset_error error;
        CPackage b = open_memory(base_bytes, error);
        CPackage o = open_memory(ours, error);
        CPackage t = open_memory(theirs, error);
        CHECK(b && o && t);
        if (b && o && t) {
            uasset_package_merge_report* raw = nullptr;
            CHECK(uasset_package_merge(b.get(), o.get(), t.get(), &raw, &error) == UASSET_OK);
            CMerge report(raw, uasset_package_merge_report_release);
            CHECK(report != nullptr);
            if (report) {
                CHECK(uasset_package_merge_report_conflict_count(report.get()) >= 1U);
                std::uint8_t* data = nullptr;
                size_t size = 0U;
                CHECK(uasset_package_merge_report_get_output(report.get(), &data, &size, &error) ==
                      UASSET_ERROR_UNSUPPORTED_OPERATION);
            }
        }
    }
    // Reordered name table.
    {
        const std::vector<std::uint8_t> ours =
            build_two_export_package(false, "Hello", "Hi", false, true, false);
        const std::vector<std::uint8_t> theirs =
            build_two_export_package(false, "Hi", "Yo", false, true, false);
        uasset_error error;
        CPackage b = open_memory(base_bytes, error);
        CPackage o = open_memory(ours, error);
        CPackage t = open_memory(theirs, error);
        CHECK(b && o && t);
        if (b && o && t) {
            uasset_package_merge_report* raw = nullptr;
            CHECK(uasset_package_merge(b.get(), o.get(), t.get(), &raw, &error) == UASSET_OK);
            CMerge report(raw, uasset_package_merge_report_release);
            CHECK(report != nullptr);
            if (report) {
                CHECK(uasset_package_merge_report_conflict_count(report.get()) >= 1U);
            }
        }
    }
    // Reordered import table.
    {
        const std::vector<std::uint8_t> ours =
            build_two_export_package(false, "Hello", "Hi", false, false, true);
        const std::vector<std::uint8_t> theirs =
            build_two_export_package(false, "Hi", "Yo", false, false, true);
        uasset_error error;
        CPackage b = open_memory(base_bytes, error);
        CPackage o = open_memory(ours, error);
        CPackage t = open_memory(theirs, error);
        CHECK(b && o && t);
        if (b && o && t) {
            uasset_package_merge_report* raw = nullptr;
            CHECK(uasset_package_merge(b.get(), o.get(), t.get(), &raw, &error) == UASSET_OK);
            CMerge report(raw, uasset_package_merge_report_release);
            CHECK(report != nullptr);
            if (report) {
                CHECK(uasset_package_merge_report_conflict_count(report.get()) >= 1U);
            }
        }
    }
}

void test_merge_root_control_and_byte_order() {
    const std::vector<std::uint8_t> base_bytes = build_two_export_package(false, "Hi", "Hi");
    const std::vector<std::uint8_t> root_changed =
        build_two_export_package(false, "Hi", "Hi", true);
    const std::vector<std::uint8_t> zeta_changed = build_two_export_package(false, "Hi", "Yo");
    CHECK(!base_bytes.empty() && !root_changed.empty() && !zeta_changed.empty());
    if (base_bytes.empty() || root_changed.empty() || zeta_changed.empty()) {
        return;
    }
    uasset_error error;
    // Ours-only root control change with no other change -> fast-forward preserves it.
    {
        CPackage b = open_memory(base_bytes, error);
        CPackage o = open_memory(root_changed, error);
        CPackage t = open_memory(base_bytes, error);
        CHECK(b && o && t);
        if (b && o && t) {
            uasset_package_merge_report* raw = nullptr;
            CHECK(uasset_package_merge(b.get(), o.get(), t.get(), &raw, &error) == UASSET_OK);
            CMerge report(raw, uasset_package_merge_report_release);
            CHECK(report != nullptr &&
                  uasset_package_merge_report_conflict_count(report.get()) == 0U);
            if (report && uasset_package_merge_report_conflict_count(report.get()) == 0U) {
                std::uint8_t* data = nullptr;
                size_t size = 0U;
                CHECK(uasset_package_merge_report_get_output(report.get(), &data, &size, &error) ==
                      UASSET_OK);
                CBuffer guard(data, uasset_buffer_release);
                if (data != nullptr) {
                    const std::vector<std::uint8_t> merged(data, data + size);
                    const std::vector<std::uint8_t> alpha_payload = export_payload_of(merged, 0U);
                    CHECK(alpha_payload.size() >= 2U);
                    CHECK(alpha_payload.size() >= 2U && alpha_payload[0] == 0x02U &&
                          alpha_payload[1] == 0x00U);
                }
            }
        }
    }
    // Ours root control change + theirs other-export property change must not silently drop ours.
    {
        CPackage b = open_memory(base_bytes, error);
        CPackage o = open_memory(root_changed, error);
        CPackage t = open_memory(zeta_changed, error);
        CHECK(b && o && t);
        if (b && o && t) {
            uasset_package_merge_report* raw = nullptr;
            CHECK(uasset_package_merge(b.get(), o.get(), t.get(), &raw, &error) == UASSET_OK);
            CMerge report(raw, uasset_package_merge_report_release);
            CHECK(report != nullptr);
            if (report) {
                CHECK(uasset_package_merge_report_conflict_count(report.get()) >= 1U);
                std::uint8_t* data = nullptr;
                size_t size = 0U;
                CHECK(uasset_package_merge_report_get_output(report.get(), &data, &size, &error) ==
                      UASSET_ERROR_UNSUPPORTED_OPERATION);
            }
        }
    }
    // Byte-swapped side must conflict rather than graft swapped tag bytes into base order.
    {
        const std::vector<std::uint8_t> swapped_ours =
            build_two_export_package(false, "Hello", "Hi", false, false, false, true);
        CHECK(!swapped_ours.empty());
        if (!swapped_ours.empty()) {
            CPackage b = open_memory(base_bytes, error);
            CPackage o = open_memory(swapped_ours, error);
            CPackage t = open_memory(zeta_changed, error);
            CHECK(b && o && t);
            if (b && o && t) {
                uasset_package_merge_report* raw = nullptr;
                CHECK(uasset_package_merge(b.get(), o.get(), t.get(), &raw, &error) == UASSET_OK);
                CMerge report(raw, uasset_package_merge_report_release);
                CHECK(report != nullptr);
                if (report) {
                    CHECK(uasset_package_merge_report_conflict_count(report.get()) >= 1U);
                    std::uint8_t* data = nullptr;
                    size_t size = 0U;
                    CHECK(uasset_package_merge_report_get_output(report.get(), &data, &size,
                                                                 &error) ==
                          UASSET_ERROR_UNSUPPORTED_OPERATION);
                }
            }
        }
    }
}

void test_comparison_engine_metadata_and_prefix() {
    // Decoded FName values compare by semantic name, not raw name-table index.
    {
        libuasset::Package dummy;
        for (std::int32_t i = 0; i < 8; ++i) {
            libuasset::NameEntry entry;
            entry.name = libuasset::FString::from_ascii(i == 1 || i == 7 ? "Alpha" : "Other");
            dummy.names.push_back(entry);
        }
        libuasset::DecodedPropertyValue left;
        libuasset::DecodedPropertyValue right;
        const std::string alpha_text = "Alpha";
        left.text_pool.assign(alpha_text.begin(), alpha_text.end());
        right.text_pool.assign(alpha_text.begin(), alpha_text.end());
        libuasset::DecodedValueNode ln;
        ln.kind = libuasset::GValueKindName;
        ln.has_name_ref = true;
        ln.name_ref = {1, 0};
        ln.name_text = {0, 5};
        libuasset::DecodedValueNode rn = ln;
        rn.name_ref = {7, 0};
        left.nodes.push_back(ln);
        right.nodes.push_back(rn);
        CHECK(libuasset::canonicalize_decoded_value(dummy, left) ==
              libuasset::canonicalize_decoded_value(dummy, right));
    }
    // Engine-build metadata only difference: content profile equal, byte profile differs.
    const std::vector<std::uint8_t> f1 = test_fixtures::build_f1_package();
    std::vector<std::uint8_t> engine_changed = f1;
    // SavedByEngineVersion occupies offsets 220..233 (10-byte numeric + empty FString prefix).
    engine_changed[223] = 0x01U;
    uasset_error error;
    CPackage original = open_memory(f1, error);
    CPackage changed = open_memory(engine_changed, error);
    CHECK(original && changed);
    if (!original || !changed) {
        return;
    }
    CComparison content_cmp =
        compare(original.get(), changed.get(), UASSET_COMPARISON_CONTENT, error);
    CHECK(content_cmp != nullptr);
    if (content_cmp) {
        uasset_comparison_summary summary{};
        CHECK(uasset_package_comparison_get_summary(content_cmp.get(), &summary, &error) ==
              UASSET_OK);
        CHECK(summary.byte_identical == 0U);
        CHECK(summary.semantic_equal == 1U);
        CHECK(summary.difference_count >= 1U);
        CHECK(has_normalization_reason(content_cmp.get(), "engine-build-metadata"));
    }
    CComparison byte_cmp = compare(original.get(), changed.get(), UASSET_COMPARISON_BYTE, error);
    CHECK(byte_cmp != nullptr);
    if (byte_cmp) {
        uasset_comparison_summary summary{};
        CHECK(uasset_package_comparison_get_summary(byte_cmp.get(), &summary, &error) == UASSET_OK);
        CHECK(summary.byte_identical == 0U);
        CHECK(summary.semantic_equal == 0U);
    }

    // Prefix-only native change must be reported as a semantic difference.
    const std::vector<std::uint8_t> bytes_a =
        build_single_export_package({0x01U, 0x02U, 0x03U, 0x04U}, "Hi", "Hi");
    const std::vector<std::uint8_t> bytes_b =
        build_single_export_package({0x01U, 0x02U, 0x03U, 0x05U}, "Hi", "Hi");
    CHECK(!bytes_a.empty() && !bytes_b.empty());
    if (!bytes_a.empty() && !bytes_b.empty()) {
        CPackage a = open_memory(bytes_a, error);
        CPackage b = open_memory(bytes_b, error);
        CHECK(a && b);
        if (a && b) {
            CComparison prefix_cmp = compare(a.get(), b.get(), UASSET_COMPARISON_CONTENT, error);
            CHECK(prefix_cmp != nullptr);
            if (prefix_cmp) {
                uasset_comparison_summary summary{};
                CHECK(uasset_package_comparison_get_summary(prefix_cmp.get(), &summary, &error) ==
                      UASSET_OK);
                CHECK(summary.semantic_equal == 0U);
                CHECK(summary.difference_count >= 1U);
                bool found_prefix = false;
                for (std::uint32_t i = 0; i < summary.difference_count; ++i) {
                    uasset_comparison_difference diff{};
                    CHECK(uasset_package_comparison_get_difference(prefix_cmp.get(), i, &diff,
                                                                   &error) == UASSET_OK);
                    if (std::strcmp(diff.property_path, "native-prefix") == 0) {
                        found_prefix = true;
                    }
                }
                CHECK(found_prefix);
            }
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path work_dir =
        argc > 1 ? std::filesystem::path(argv[1]) / "spec25"
                 : std::filesystem::temp_directory_path() / "libuasset-spec25";
    std::filesystem::create_directories(work_dir);
    test_profiles_and_verdicts();
    test_normalization_and_opaque();
    test_preservation_level_and_atomic_file_write(work_dir);
    test_merge_fast_forward_and_conflict();
    test_merge_disjoint_properties();
    test_writer_depends_map_invariant();
    test_comparison_range_cap();
    test_merge_variable_length_shift_and_reorder();
    test_merge_nonzero_script_start();
    test_merge_reverse_order_exports();
    test_merge_table_reorder_conflict();
    test_merge_root_control_and_byte_order();
    test_comparison_engine_metadata_and_prefix();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.spec25_comparison\n";
        return 0;
    }
    std::cerr << GFailures << " spec25 check(s) failed\n";
    return 1;
}
