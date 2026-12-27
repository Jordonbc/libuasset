// SPDX-License-Identifier: MPL-2.0

#include "package/package_section_listing.h"

#include "package/package.h"

namespace libuasset {

std::vector<PackageSectionDescriptor> list_package_sections(const Package& package) {
    std::vector<PackageSectionDescriptor> sections;
    sections.push_back(
        PackageSectionDescriptor{"summary", true, 0U, package.summary.summary_end_offset});
    sections.push_back(PackageSectionDescriptor{
        "offset table", package.offset_table.present,
        package.offset_table.present ? package.offset_table.offset : 0U,
        package.offset_table.present ? package.offset_table.end_offset : 0U});
    sections.push_back(PackageSectionDescriptor{"name table", package.name_range.present,
                                                package.name_range.offset, package.name_range.end});
    sections.push_back(
        PackageSectionDescriptor{"soft object paths", package.soft_path_range.present,
                                 package.soft_path_range.offset, package.soft_path_range.end});
    sections.push_back(PackageSectionDescriptor{"gatherable text", package.gatherable_range.present,
                                                package.gatherable_range.offset,
                                                package.gatherable_range.end});
    sections.push_back(PackageSectionDescriptor{"package metadata", package.metadata_range.present,
                                                package.metadata_range.offset,
                                                package.metadata_range.end});
    sections.push_back(PackageSectionDescriptor{"import table", package.import_range.present,
                                                package.import_range.offset,
                                                package.import_range.end});
    sections.push_back(PackageSectionDescriptor{"export table", package.export_range.present,
                                                package.export_range.offset,
                                                package.export_range.end});
    sections.push_back(PackageSectionDescriptor{"depends map", package.depends_range.present,
                                                package.depends_range.offset,
                                                package.depends_range.end});
    sections.push_back(
        PackageSectionDescriptor{"soft package references", package.soft_ref_range.present,
                                 package.soft_ref_range.offset, package.soft_ref_range.end});
    sections.push_back(
        PackageSectionDescriptor{"searchable names", package.searchable_range.present,
                                 package.searchable_range.offset, package.searchable_range.end});
    sections.push_back(PackageSectionDescriptor{"import type hierarchies",
                                                package.ith_range.present, package.ith_range.offset,
                                                package.ith_range.end});
    sections.push_back(PackageSectionDescriptor{
        "thumbnail table", package.thumbnail_table_range.present,
        package.thumbnail_table_range.offset, package.thumbnail_table_range.end});
    sections.push_back(PackageSectionDescriptor{
        "asset registry", package.registry_main_range.present, package.registry_main_range.offset,
        package.registry_main_range.end});
    sections.push_back(PackageSectionDescriptor{
        "asset registry dependencies", package.registry_dep_range.present,
        package.registry_dep_range.offset, package.registry_dep_range.end});
    sections.push_back(PackageSectionDescriptor{"world tile info", package.world_tile_range.present,
                                                package.world_tile_range.offset,
                                                package.world_tile_range.end});
    sections.push_back(
        PackageSectionDescriptor{"preload dependencies", package.preload_range.present,
                                 package.preload_range.offset, package.preload_range.end});
    const std::uint64_t trailer_end =
        package.trailer.present ? package.trailer.offset + package.trailer.trailer_length : 0U;
    sections.push_back(PackageSectionDescriptor{
        "package trailer", package.trailer.present,
        package.trailer.present ? package.trailer.offset : 0U, trailer_end});
    sections.push_back(PackageSectionDescriptor{"end tag", true, package.end_tag_offset,
                                                package.end_tag_offset + 4U});
    return sections;
}

} // namespace libuasset
