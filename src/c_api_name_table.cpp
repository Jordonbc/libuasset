#include "libuasset/libuasset_name_table.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "c_api_error_guard.h"
#include "c_api_internal.h"
#include "package_tables.h"
#include "versioning.h"

namespace {

using libuasset::ErrorCategory;
using libuasset::NameEntry;
using libuasset::NameTable;
using libuasset::c_api_detail::guard_c_api_operation;
using libuasset::c_api_detail::make_error_status;

constexpr const char* GSection = "name-table";
constexpr std::size_t GNoneLength = 4U;
constexpr std::uint32_t GNoDuplicate = UINT32_MAX;

/** One comparison group in the stored name table. */
struct NameGroup {
    /** First entry index in wire order. */
    std::uint32_t first_index = 0U;
    /** Number of entries comparing equal under the active comparison rule. */
    std::uint32_t count = 0U;
};

/** Per-entry computed duplicate and representation diagnostics. */
struct EntryAnalysis {
    /** lu_name_table_entry_diagnostics_info fields. */
    lu_name_table_entry_diagnostics_info info{};
    /** Comparison key used for grouping. */
    std::string comparison_key;
};

/** Complete analysis of one stored name table. */
struct NameTableAnalysis {
    /** Summary diagnostics. */
    lu_name_table_diagnostics_info info{};
    /** One computed record per stored entry. */
    std::vector<EntryAnalysis> entries;
};

/** Returns true when text is the conventional None name ignoring ASCII case. */
bool is_none_text(const std::string& text) noexcept {
    static constexpr char kNone[GNoneLength] = {'N', 'o', 'n', 'e'};
    if (text.size() != GNoneLength) {
        return false;
    }
    for (std::size_t index = 0U; index < GNoneLength; ++index) {
        char left = text[index];
        if (left >= 'A' && left <= 'Z') {
            left = static_cast<char>(left + ('a' - 'A'));
        }
        char right = kNone[index];
        if (right >= 'A' && right <= 'Z') {
            right = static_cast<char>(right + ('a' - 'A'));
        }
        if (left != right) {
            return false;
        }
    }
    return true;
}

/** Computes duplicate groups and stored hash metadata for one name table. */
NameTableAnalysis analyze_names(const libuasset::Package& package) {
    const NameTable& names = package.names;
    const bool case_preserving =
        package.summary.versions.ue4_at_least(libuasset::ue4_version::kCasePreservingName);
    const bool hashes_serialized =
        package.summary.versions.ue4_at_least(libuasset::ue4_version::kNameHashesSerialized);
    NameTableAnalysis result;
    result.info.struct_size =
        static_cast<std::uint32_t>(sizeof(lu_name_table_diagnostics_info));
    result.info.file_version_ue4 = package.summary.versions.ue4;
    result.info.comparison_mode =
        static_cast<std::uint32_t>(case_preserving
                                       ? LU_NAME_TABLE_COMPARISON_CASE_SENSITIVE
                                       : LU_NAME_TABLE_COMPARISON_CASE_INSENSITIVE);
    result.info.entry_count = static_cast<std::uint32_t>(names.entries().size());
    result.info.hashes_serialized = hashes_serialized ? 1U : 0U;
    result.entries.reserve(names.entries().size());

    std::map<std::string, NameGroup> groups;
    for (std::size_t index = 0U; index < names.entries().size(); ++index) {
        const NameEntry& entry = names.entries()[index];
        EntryAnalysis analysis;
        analysis.info.struct_size =
            static_cast<std::uint32_t>(sizeof(lu_name_table_entry_diagnostics_info));
        analysis.info.index = static_cast<std::uint32_t>(index);
        analysis.info.duplicate_of_index = GNoDuplicate;
        analysis.info.duplicate_group_size = 1U;
        analysis.info.non_case_preserving_hash = entry.non_case_preserving_hash;
        analysis.info.case_preserving_hash = entry.case_preserving_hash;
        analysis.info.has_hashes = entry.has_hashes ? 1U : 0U;
        const std::string text = entry.name.to_utf8();
        analysis.info.is_empty = text.empty() ? 1U : 0U;
        analysis.info.is_none = is_none_text(text) ? 1U : 0U;
        analysis.comparison_key = libuasset::name_table_duplicate_key(text, case_preserving);

        const std::pair<std::map<std::string, NameGroup>::iterator, bool> inserted =
            groups.emplace(analysis.comparison_key, NameGroup{static_cast<std::uint32_t>(index), 0U});
        if (!inserted.second) {
            analysis.info.is_duplicate = 1U;
            analysis.info.duplicate_of_index = inserted.first->second.first_index;
        }
        ++inserted.first->second.count;

        if (analysis.info.is_empty != 0U) {
            ++result.info.empty_entry_count;
        }
        if (analysis.info.has_hashes != 0U) {
            ++result.info.hash_entry_count;
        }
        if (entry.non_case_preserving_hash != 0U || entry.case_preserving_hash != 0U) {
            ++result.info.nonzero_hash_entry_count;
        }
        result.entries.push_back(std::move(analysis));
    }

    for (const std::pair<const std::string, NameGroup>& group : groups) {
        if (group.second.count > 1U) {
            ++result.info.duplicate_group_count;
            result.info.duplicate_entry_count += group.second.count - 1U;
        }
    }
    result.info.has_duplicates = result.info.duplicate_entry_count != 0U ? 1U : 0U;
    result.info.has_empty_entries = result.info.empty_entry_count != 0U ? 1U : 0U;
    for (EntryAnalysis& entry : result.entries) {
        const std::map<std::string, NameGroup>::const_iterator found =
            groups.find(entry.comparison_key);
        if (found != groups.end()) {
            entry.info.duplicate_group_size = found->second.count;
        }
    }
    return result;
}

} // namespace

lu_status lu_package_get_name_table_diagnostics(const lu_package* package,
                                                lu_name_table_diagnostics_info* out_info,
                                                lu_error* error) {
    return guard_c_api_operation(error, GSection,
                                 "Unexpected name table diagnostics failure",
                                 [&]() -> lu_status {
                                     if (package == nullptr || out_info == nullptr) {
                                         return make_error_status(
                                             error, LU_ERROR_INVALID_ARGUMENT,
                                             ErrorCategory::invalid_argument,
                                             "Package and output diagnostics must be non-NULL");
                                     }
                                     const NameTableAnalysis analysis =
                                         analyze_names(package->package);
                                     *out_info = analysis.info;
                                     out_info->struct_size =
                                         static_cast<std::uint32_t>(sizeof(*out_info));
                                     return LU_OK;
                                 });
}

lu_status lu_package_get_name_table_entry_diagnostics(
    const lu_package* package, uint32_t index, lu_name_table_entry_diagnostics_info* out_info,
    lu_error* error) {
    return guard_c_api_operation(error, GSection,
                                 "Unexpected name table entry diagnostics failure",
                                 [&]() -> lu_status {
                                     if (package == nullptr || out_info == nullptr) {
                                         return make_error_status(
                                             error, LU_ERROR_INVALID_ARGUMENT,
                                             ErrorCategory::invalid_argument,
                                             "Package and output diagnostics must be non-NULL");
                                     }
                                     const NameTableAnalysis analysis =
                                         analyze_names(package->package);
                                     if (index >= analysis.entries.size()) {
                                         return make_error_status(
                                             error, LU_ERROR_INVALID_ARGUMENT,
                                             ErrorCategory::invalid_argument,
                                             "Name table entry index is out of range");
                                     }
                                     *out_info = analysis.entries[index].info;
                                     out_info->struct_size =
                                         static_cast<std::uint32_t>(sizeof(*out_info));
                                     return LU_OK;
                                 });
}
