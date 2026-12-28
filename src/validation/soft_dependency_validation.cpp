// SPDX-License-Identifier: MPL-2.0

#include "validation/soft_dependency_validation.h"

#include <string_view>
#include <utility>

#include "package/package_soft_path.h"
#include "package/package_tables.h"
#include "package/package_util.h"

namespace libuasset {

namespace {

constexpr const char* GEmptyDeclarationDetail =
    "Soft package reference entry is None or empty and is ignored by normalization";
constexpr const char* GDuplicateDeclarationDetail =
    "Duplicate soft package reference declaration is collapsed by normalized set";
constexpr const char* GSelfReferenceDetail =
    "Soft dependency targets the current package and is excluded from external dependencies";
constexpr const char* GPathWithoutPackageDetail =
    "Non-null soft object path has no collectable non-None package part and is not extracted";
constexpr const char* GUndeclaredPathDetail =
    "Soft object path package is absent from soft package reference declarations";
constexpr const char* GUnresolvedTargetDetail =
    "External soft dependency target is unresolved from this package alone; missing targets "
    "are semantic findings, not structural failures";

bool is_null_soft_path(const Package& package, const SoftObjectPath& path) {
    if (path.variant == SoftObjectPath::Variant::modern_direct) {
        return package.names.is_none(path.package_name) && package.names.is_none(path.asset_name) &&
               path.sub_path.bytes.empty();
    }
    if (path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
        return package.names.is_none(path.legacy_asset_path) &&
               path.legacy_sub_path.is_semantically_empty();
    }
    return path.legacy_full_path.is_semantically_empty();
}

void add_finding(std::vector<SoftDependencyFinding>& findings, SoftDependencyFindingKind kind,
                 std::uint32_t source_flags, std::uint32_t entry_index, std::string package_name,
                 const char* detail) {
    SoftDependencyFinding finding;
    finding.kind = kind;
    finding.source_flags = source_flags;
    finding.entry_index = entry_index;
    finding.package_name = std::move(package_name);
    finding.detail = detail;
    findings.push_back(std::move(finding));
}

} // namespace

ValueResult<std::vector<SoftDependencyFinding>>
collect_soft_dependency_findings(const Package& package) {
    ValueResult<PackageDependencySet> normalized = collect_package_dependencies(package);
    if (!normalized) {
        return std::unexpected(normalized.error());
    }
    std::vector<SoftDependencyFinding> findings;
    const std::string self_name = package.summary.package_name.to_utf8();

    std::vector<std::string> seen_declarations;
    for (std::size_t index = 0U; index < package.soft_package_references.references.size();
         ++index) {
        const NameRef& reference = package.soft_package_references.references[index];
        if (package.names.is_none(reference)) {
            add_finding(findings, SoftDependencyFindingKind::empty_declaration,
                        soft_dependency_source::kDeclaration, static_cast<std::uint32_t>(index),
                        std::string(), GEmptyDeclarationDetail);
            continue;
        }
        ValueResult<std::string> name = resolve_name_ref(package, reference);
        if (!name) {
            return std::unexpected(name.error());
        }
        if (name->empty() || *name == "None") {
            add_finding(findings, SoftDependencyFindingKind::empty_declaration,
                        soft_dependency_source::kDeclaration, static_cast<std::uint32_t>(index),
                        std::string(), GEmptyDeclarationDetail);
            continue;
        }
        if (package_contains_name_case_insensitive(seen_declarations, *name)) {
            add_finding(findings, SoftDependencyFindingKind::duplicate_declaration,
                        soft_dependency_source::kDeclaration, static_cast<std::uint32_t>(index),
                        *name, GDuplicateDeclarationDetail);
        } else {
            seen_declarations.push_back(*name);
        }
        if (!self_name.empty() && object_paths_equal(*name, self_name)) {
            add_finding(findings, SoftDependencyFindingKind::self_reference,
                        soft_dependency_source::kDeclaration, static_cast<std::uint32_t>(index),
                        *name, GSelfReferenceDetail);
        }
    }

    std::vector<std::string> reported_undeclared;
    for (std::size_t index = 0U; index < package.soft_object_paths.entries.size(); ++index) {
        const SoftObjectPath& path = package.soft_object_paths.entries[index];
        std::string package_part;
        const Status status =
            package_extract_soft_path_package(package, path, true, package_part);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (package_part.empty()) {
            if (!is_null_soft_path(package, path)) {
                add_finding(findings, SoftDependencyFindingKind::path_without_package,
                            soft_dependency_source::kSoftPath, static_cast<std::uint32_t>(index),
                            std::string(), GPathWithoutPackageDetail);
            }
            continue;
        }
        if (!self_name.empty() && object_paths_equal(package_part, self_name)) {
            add_finding(findings, SoftDependencyFindingKind::self_reference,
                        soft_dependency_source::kSoftPath, static_cast<std::uint32_t>(index),
                        package_part, GSelfReferenceDetail);
            continue;
        }
        if (!package_contains_name_case_insensitive(normalized->soft_package_declarations,
                                                    package_part) &&
            !package_contains_name_case_insensitive(reported_undeclared, package_part)) {
            reported_undeclared.push_back(package_part);
            add_finding(findings, SoftDependencyFindingKind::undeclared_path_package,
                        soft_dependency_source::kSoftPath, static_cast<std::uint32_t>(index),
                        package_part, GUndeclaredPathDetail);
        }
    }

    std::vector<std::string> targets;
    for (const std::string& declared : normalized->soft_package_declarations) {
        if (!package_contains_name_case_insensitive(targets, declared)) {
            targets.push_back(declared);
        }
    }
    for (const std::string& from_path : normalized->soft_object_path_packages) {
        if (!package_contains_name_case_insensitive(targets, from_path)) {
            targets.push_back(from_path);
        }
    }
    for (std::size_t index = 0U; index < targets.size(); ++index) {
        const std::string& target = targets[index];
        std::uint32_t flags = 0U;
        if (package_contains_name_case_insensitive(normalized->soft_package_declarations,
                                                   target)) {
            flags |= soft_dependency_source::kDeclaration;
        }
        if (package_contains_name_case_insensitive(normalized->soft_object_path_packages,
                                                   target)) {
            flags |= soft_dependency_source::kSoftPath;
        }
        if (package_contains_name_case_insensitive(normalized->hard_packages, target)) {
            flags |= soft_dependency_source::kHardImport;
        }
        add_finding(findings, SoftDependencyFindingKind::unresolved_target, flags,
                    static_cast<std::uint32_t>(index), target, GUnresolvedTargetDetail);
    }
    return findings;
}

} // namespace libuasset
