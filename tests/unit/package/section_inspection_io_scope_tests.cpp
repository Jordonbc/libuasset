// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "format/byte_source.h"
#include "package/package_section_inspection.h"
#include "support/package/golden_packages.h"
#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint32_t kAllSections = static_cast<std::uint32_t>(UASSET_INSPECTION_ALL);
constexpr std::uint32_t kDependencySources =
    UASSET_INSPECTION_IMPORTS | UASSET_INSPECTION_DEPENDS | UASSET_INSPECTION_PRELOAD_DEPENDENCIES |
    UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES | UASSET_INSPECTION_SOFT_OBJECT_PATHS |
    UASSET_INSPECTION_ASSET_REGISTRY;

class RecordingSource final : public libuasset::ByteSource {
  public:
    explicit RecordingSource(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {}

    std::uint64_t size() const noexcept override {
        return static_cast<std::uint64_t>(bytes_.size());
    }

    libuasset::Status read_exact(std::uint64_t offset, std::span<std::uint8_t> dst) const override {
        if (offset > bytes_.size() || dst.size() > bytes_.size() - offset) {
            return std::unexpected(
                libuasset::make_error(libuasset::ErrorCategory::malformed_structure,
                                      "test source bounds", "byte-source", offset));
        }
        if (!dst.empty()) {
            std::memcpy(dst.data(), bytes_.data() + offset, dst.size());
            reads_.emplace_back(offset, static_cast<std::uint64_t>(dst.size()));
        }
        return {};
    }

    const std::vector<std::pair<std::uint64_t, std::uint64_t>>& reads() const noexcept {
        return reads_;
    }

  private:
    std::vector<std::uint8_t> bytes_;
    mutable std::vector<std::pair<std::uint64_t, std::uint64_t>> reads_;
};

struct ActiveSection {
    std::uint64_t offset = 0U;
    std::uint32_t bit = 0U;
};

std::vector<ActiveSection> active_sections(const libuasset::PackageSummary& summary,
                                           std::uint64_t header_limit) {
    std::vector<ActiveSection> active;
    auto add = [&](std::int32_t offset, std::int32_t count, std::uint32_t bit,
                   bool count_required) {
        if (count_required && count <= 0) {
            return;
        }
        if (offset <= 0 || static_cast<std::uint64_t>(offset) < summary.summary_end_offset ||
            static_cast<std::uint64_t>(offset) > header_limit) {
            return;
        }
        active.push_back(ActiveSection{static_cast<std::uint64_t>(offset), bit});
    };
    add(summary.name_offset, summary.name_count, UASSET_INSPECTION_NAMES, true);
    add(summary.import_offset, summary.import_count, UASSET_INSPECTION_IMPORTS, true);
    add(summary.export_offset, summary.export_count, UASSET_INSPECTION_EXPORTS, true);
    add(summary.soft_package_references_offset, summary.soft_package_references_count,
        UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES, true);
    add(summary.soft_object_paths_offset, summary.soft_object_paths_count,
        UASSET_INSPECTION_SOFT_OBJECT_PATHS, true);
    add(summary.gatherable_text_data_offset, summary.gatherable_text_data_count,
        UASSET_INSPECTION_GATHERABLE_TEXT, true);
    add(summary.metadata_offset, 1, UASSET_INSPECTION_PACKAGE_METADATA, false);
    add(summary.searchable_names_offset, 1, UASSET_INSPECTION_SEARCHABLE_NAMES, false);
    add(summary.import_type_hierarchies_offset, 1, UASSET_INSPECTION_IMPORT_TYPE_HIERARCHIES,
        false);
    add(summary.thumbnail_table_offset, 1, UASSET_INSPECTION_THUMBNAILS, false);
    add(summary.asset_registry_data_offset, 1, UASSET_INSPECTION_ASSET_REGISTRY, false);
    if (summary.versions.ue4_at_least(libuasset::ue4_version::kWorldLevelInfo)) {
        add(summary.world_tile_info_data_offset, 1, UASSET_INSPECTION_WORLD_TILE_INFO, false);
    }
    add(summary.depends_offset, summary.export_count, UASSET_INSPECTION_DEPENDS, true);
    add(summary.preload_dependency_offset, summary.preload_dependency_count,
        UASSET_INSPECTION_PRELOAD_DEPENDENCIES, true);
    if (summary.legacy_unpacked.offset_table_offset > 0 &&
        static_cast<std::uint64_t>(summary.legacy_unpacked.offset_table_offset) <= header_limit) {
        active.push_back(
            ActiveSection{static_cast<std::uint64_t>(summary.legacy_unpacked.offset_table_offset),
                          UASSET_INSPECTION_OFFSET_TABLE});
    }
    return active;
}

std::uint64_t upper_bound(std::uint64_t offset, std::uint64_t header_limit,
                          const std::vector<ActiveSection>& active) {
    std::uint64_t bound = header_limit;
    for (const ActiveSection& section : active) {
        if (section.offset > offset && section.offset < bound) {
            bound = section.offset;
        }
    }
    return bound;
}

bool within_any(std::uint64_t offset, std::uint64_t size,
                const std::vector<std::pair<std::uint64_t, std::uint64_t>>& ranges) {
    for (const std::pair<std::uint64_t, std::uint64_t>& range : ranges) {
        if (offset < range.first || offset > range.second) {
            continue;
        }
        if (size <= range.second - offset) {
            return true;
        }
    }
    return false;
}

bool overlaps_export_payload(const libuasset::SectionInspectionSnapshot& full, std::uint64_t offset,
                             std::uint64_t size) {
    for (const libuasset::ExportEntry& entry : full.exports) {
        if (entry.serial_offset < 0 || entry.serial_size <= 0) {
            continue;
        }
        const std::uint64_t start = static_cast<std::uint64_t>(entry.serial_offset);
        const std::uint64_t end = start + static_cast<std::uint64_t>(entry.serial_size);
        if (offset < end && start < offset + size) {
            return true;
        }
    }
    return false;
}

void test_recording_source_selection_scope() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    const libuasset::ParseLimits limits;
    const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> full =
        libuasset::inspect_package_sections(bytes, kAllSections, limits);
    CHECK(full.has_value());
    if (!full) {
        return;
    }
    const std::uint64_t header_limit = static_cast<std::uint64_t>(full->summary.total_header_size);
    const std::uint64_t summary_end = full->summary.summary_end_offset;
    const std::vector<std::pair<std::uint64_t, std::uint64_t>> summary_only = {
        {0U, summary_end}};
    CHECK(!within_any(summary_end + 1U, 1U, summary_only));
    CHECK(!within_any(std::numeric_limits<std::uint64_t>::max() - 3U, 4U, summary_only));
    CHECK(!within_any(summary_end - 1U, 2U, summary_only));
    const std::vector<ActiveSection> active = active_sections(full->summary, header_limit);
    const std::uint32_t masks[] = {
        0U,
        UASSET_INSPECTION_NAMES,
        UASSET_INSPECTION_IMPORTS,
        UASSET_INSPECTION_EXPORTS,
        UASSET_INSPECTION_DEPENDS,
        UASSET_INSPECTION_PRELOAD_DEPENDENCIES,
        UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES,
        UASSET_INSPECTION_SOFT_OBJECT_PATHS,
        UASSET_INSPECTION_PACKAGE_METADATA,
        UASSET_INSPECTION_ASSET_REGISTRY,
        UASSET_INSPECTION_EXPORTS | UASSET_INSPECTION_DEPENDS,
        kAllSections,
    };
    for (const std::uint32_t mask : masks) {
        const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
        const libuasset::ValueResult<libuasset::SectionInspectionSnapshot> snapshot =
            libuasset::inspect_package_sections_source(source, mask, limits);
        CHECK(snapshot.has_value());
        if (!snapshot) {
            continue;
        }
        std::vector<std::pair<std::uint64_t, std::uint64_t>> allowed;
        allowed.emplace_back(0U, summary_end);
        for (const ActiveSection& section : active) {
            if ((snapshot->loaded_sections & section.bit) == 0U) {
                continue;
            }
            allowed.emplace_back(section.offset, upper_bound(section.offset, header_limit, active));
        }
        if ((snapshot->loaded_sections & UASSET_INSPECTION_TRAILER) != 0U &&
            full->summary.payload_toc_offset > 0) {
            const std::uint64_t trailer_offset =
                static_cast<std::uint64_t>(full->summary.payload_toc_offset);
            allowed.emplace_back(trailer_offset - 4U, static_cast<std::uint64_t>(bytes.size()));
        }
        if ((snapshot->loaded_sections & UASSET_INSPECTION_TRAILER) == 0U) {
            CHECK(header_limit <= bytes.size());
        }
        std::uint64_t total_read = 0U;
        for (const std::pair<std::uint64_t, std::uint64_t>& read : source->reads()) {
            total_read += read.second;
            CHECK(within_any(read.first, read.second, allowed));
            CHECK(!overlaps_export_payload(*full, read.first, read.second));
        }
        CHECK(!source->reads().empty());
        CHECK(total_read <= std::max<std::uint64_t>(header_limit, summary_end) +
                                static_cast<std::uint64_t>(bytes.size() - header_limit));
    }
}

void append_u32(std::string& out, std::uint32_t value) {
    for (std::size_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<char>((value >> (index * 8U)) & 0xFFU));
    }
}

void append_u64(std::string& out, std::uint64_t value) {
    for (std::size_t index = 0U; index < 8U; ++index) {
        out.push_back(static_cast<char>((value >> (index * 8U)) & 0xFFU));
    }
}

void append_i32(std::string& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

void append_i64(std::string& out, std::int64_t value) {
    append_u64(out, static_cast<std::uint64_t>(value));
}

void append_text(std::string& out, const std::string& text) {
    append_u32(out, static_cast<std::uint32_t>(text.size()));
    out.append(text);
}

std::string take_string(uasset_string& value) {
    const std::string text = value.data != nullptr ? value.data : "";
    uasset_string_release(&value);
    return text;
}

std::string capture_semantic_text(const uasset_package_inspection* inspection) {
    std::string out;
    uasset_error error{};
    uasset_package_inspection_summary summary{};
    CHECK(uasset_package_inspection_get_summary(inspection, &summary, &error) == UASSET_OK);
    append_u32(out, summary.requested_sections);
    append_u32(out, summary.loaded_sections);
    append_u64(out, summary.summary_end_offset);
    append_u32(out, summary.package_flags);
    append_u32(out, summary.effective_package_flags);
    append_i32(out, summary.file_version_ue4);
    append_i32(out, summary.file_version_ue5);
    append_u32(out, summary.name_count);
    append_u32(out, summary.import_count);
    append_u32(out, summary.export_count);
    append_u32(out, summary.soft_package_reference_count);
    append_u32(out, summary.soft_object_path_count);
    append_u32(out, summary.import_type_hierarchy_count);
    append_u32(out, summary.gatherable_text_count);
    append_i32(out, summary.preload_dependency_count);
    append_i32(out, summary.total_header_size);
    append_i64(out, summary.bulk_data_start_offset);
    append_i64(out, summary.payload_toc_offset);
    append_u32(out, summary.diagnostic_count);
    for (std::uint32_t index = 0U; index < summary.name_count; ++index) {
        uasset_string name{};
        CHECK(uasset_package_inspection_get_name(inspection, index, &name, &error) == UASSET_OK);
        append_text(out, take_string(name));
    }
    for (std::uint32_t index = 0U; index < summary.import_count; ++index) {
        uasset_import_info info{};
        CHECK(uasset_package_inspection_get_import(inspection, index, &info, &error) == UASSET_OK);
        append_i32(out, info.class_package.index);
        append_i32(out, info.class_package.number);
        append_i32(out, info.class_name.index);
        append_i32(out, info.class_name.number);
        append_i32(out, info.outer_index);
        append_i32(out, info.object_name.index);
        append_i32(out, info.object_name.number);
        append_i32(out, info.package_name.index);
        append_i32(out, info.package_name.number);
        append_u32(out, info.has_package_name);
        append_u32(out, info.import_optional);
    }
    for (std::uint32_t index = 0U; index < summary.export_count; ++index) {
        uasset_export_info info{};
        CHECK(uasset_package_inspection_get_export(inspection, index, &info, &error) == UASSET_OK);
        append_i32(out, info.class_index);
        append_i32(out, info.super_index);
        append_i32(out, info.template_index);
        append_i32(out, info.outer_index);
        append_i32(out, info.object_name.index);
        append_i32(out, info.object_name.number);
        append_i64(out, info.serial_size);
        append_i64(out, info.serial_offset);
        append_u32(out, info.is_asset);
        append_i32(out, info.first_export_dependency);
    }
    for (std::uint32_t index = 0U; index < summary.import_count; ++index) {
        uasset_object_metadata metadata{};
        uasset_inspection_object_resolution resolution{};
        CHECK(uasset_package_inspection_get_object_metadata(inspection, UASSET_OBJECT_IMPORT, index,
                                                            nullptr, &metadata, &resolution,
                                                            &error) == UASSET_OK);
        append_u32(out, metadata.kind);
        append_u32(out, metadata.index);
        append_u32(out, metadata.is_asset);
        append_u32(out, resolution.object_path_state);
        append_u32(out, resolution.class_path_state);
        append_text(out, take_string(metadata.name));
        append_text(out, take_string(metadata.path));
        append_text(out, take_string(metadata.class_path));
        append_text(out, take_string(resolution.class_name));
    }
    for (std::uint32_t index = 0U; index < summary.export_count; ++index) {
        uasset_object_metadata metadata{};
        uasset_inspection_object_resolution resolution{};
        CHECK(uasset_package_inspection_get_object_metadata(inspection, UASSET_OBJECT_EXPORT, index,
                                                            nullptr, &metadata, &resolution,
                                                            &error) == UASSET_OK);
        append_u32(out, metadata.kind);
        append_u32(out, metadata.index);
        append_u32(out, metadata.is_asset);
        append_u32(out, resolution.object_path_state);
        append_u32(out, resolution.class_path_state);
        append_text(out, take_string(metadata.name));
        append_text(out, take_string(metadata.path));
        append_text(out, take_string(metadata.class_path));
        append_text(out, take_string(resolution.class_name));
    }
    uasset_dependency_snapshot* snapshot = nullptr;
    uasset_inspection_dependency_scope scope{};
    CHECK(uasset_package_inspection_read_dependencies(inspection, kDependencySources, &snapshot,
                                                      &scope, &error) == UASSET_OK);
    if (snapshot != nullptr) {
        append_u32(out, scope.struct_size);
        append_u32(out, scope.requested_sources);
        append_u32(out, scope.present_sources);
        append_u32(out, scope.not_in_layout_sources);
        for (std::uint32_t cls = 0U; cls < 6U; ++cls) {
            const uasset_dependency_class kind = static_cast<uasset_dependency_class>(cls);
            const std::uint32_t count = uasset_dependency_snapshot_class_count(snapshot, kind);
            append_u32(out, count);
            for (std::uint32_t index = 0U; index < count; ++index) {
                uasset_string name{};
                CHECK(uasset_dependency_snapshot_get_class(snapshot, kind, index, &name, &error) ==
                      UASSET_OK);
                append_text(out, take_string(name));
            }
        }
        const uasset_dependency_category categories[] = {UASSET_DEPENDENCY_CATEGORY_HARD,
                                                         UASSET_DEPENDENCY_CATEGORY_SOFT};
        for (const uasset_dependency_category category : categories) {
            const std::uint32_t count = uasset_dependency_snapshot_count(snapshot, category);
            append_u32(out, count);
            for (std::uint32_t index = 0U; index < count; ++index) {
                uasset_string name{};
                CHECK(uasset_dependency_snapshot_get(snapshot, category, index, &name, &error) ==
                      UASSET_OK);
                append_text(out, take_string(name));
            }
        }
        const std::uint32_t record_count = uasset_dependency_snapshot_record_count(snapshot);
        append_u32(out, record_count);
        for (std::uint32_t index = 0U; index < record_count; ++index) {
            uasset_dependency_record_info info{};
            uasset_string target_package{};
            uasset_string target_path{};
            CHECK(uasset_dependency_snapshot_get_record(snapshot, index, &info, &target_package,
                                                        &target_path, &error) == UASSET_OK);
            append_u32(out, info.source);
            append_u32(out, info.source_index);
            append_i32(out, info.target_package_index);
            append_u32(out, info.preload_category);
            append_u32(out, info.registry_extra_flags);
            append_text(out, take_string(target_package));
            append_text(out, take_string(target_path));
        }
        uasset_dependency_snapshot_release(snapshot);
    }
    return out;
}

std::vector<std::uint8_t> build_padded_f1(std::size_t total_size) {
    const std::vector<std::uint8_t> base = test_fixtures::build_f1_package();
    std::vector<std::uint8_t> padded(base.begin(),
                                     base.begin() + static_cast<std::ptrdiff_t>(base.size() - 4U));
    if (padded.size() + 4U < total_size) {
        padded.resize(total_size - 4U, 0xA5U);
    }
    padded.insert(padded.end(), base.end() - 4, base.end());
    return padded;
}

void write_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!bytes.empty()) {
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
    CHECK(static_cast<bool>(stream));
}

void test_file_and_mapped_payload_independence(const std::filesystem::path& base) {
    const std::vector<std::uint8_t> small = build_padded_f1(8U * 1024U);
    const std::vector<std::uint8_t> large = build_padded_f1(256U * 1024U);
    const std::filesystem::path small_path = base.string() + ".io_scope_small.uasset";
    const std::filesystem::path large_path = base.string() + ".io_scope_large.uasset";
    write_file(small_path, small);
    write_file(large_path, large);
    const std::vector<std::uint8_t>* buffers[2] = {&small, &large};
    const std::filesystem::path* paths[2] = {&small_path, &large_path};
    std::string reference_text;
    for (std::size_t index = 0U; index < 2U; ++index) {
        uasset_error error{};
        uasset_package_inspection* memory = uasset_package_inspection_open_memory(
            buffers[index]->data(), buffers[index]->size(), kAllSections, nullptr, &error);
        uasset_package_inspection* positioned = uasset_package_inspection_open_file(
            paths[index]->string().c_str(), kAllSections, nullptr, &error);
        uasset_package_inspection* mapped = uasset_package_inspection_open_file_mapped(
            paths[index]->string().c_str(), kAllSections, nullptr, &error);
        CHECK(memory != nullptr && positioned != nullptr && mapped != nullptr);
        if (memory != nullptr && positioned != nullptr && mapped != nullptr) {
            uasset_package_inspection_summary summary{};
            CHECK(uasset_package_inspection_get_summary(positioned, &summary, &error) == UASSET_OK);
            CHECK(summary.file_size == static_cast<std::uint64_t>(buffers[index]->size()));
            CHECK(uasset_package_inspection_get_summary(mapped, &summary, &error) == UASSET_OK);
            CHECK(summary.file_size == static_cast<std::uint64_t>(buffers[index]->size()));
            const std::string memory_text = capture_semantic_text(memory);
            const std::string positioned_text = capture_semantic_text(positioned);
            const std::string mapped_text = capture_semantic_text(mapped);
            CHECK(memory_text == positioned_text);
            CHECK(memory_text == mapped_text);
            if (index == 0U) {
                reference_text = memory_text;
            } else {
                CHECK(memory_text == reference_text);
            }
        }
        uasset_package_inspection_release(memory);
        uasset_package_inspection_release(positioned);
        uasset_package_inspection_release(mapped);
    }
    std::filesystem::remove(small_path);
    std::filesystem::remove(large_path);
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path base =
        argc > 1 ? std::filesystem::path(argv[1])
                 : std::filesystem::temp_directory_path() / "libuasset_section_inspection_io_scope";
    test_recording_source_selection_scope();
    test_file_and_mapped_payload_independence(base);
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package.section_inspection_io_scope\n";
        return 0;
    }
    return 1;
}
