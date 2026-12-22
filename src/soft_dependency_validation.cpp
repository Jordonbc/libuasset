#include "soft_dependency_validation.h"

#include <string_view>
#include <utility>

#include "package_tables.h"
#include "package_util.h"

namespace libuasset {

namespace {

constexpr const char* kEmptyDeclarationDetail =
    "Soft package reference entry is None or empty and is ignored by normalization";
constexpr const char* kDuplicateDeclarationDetail =
    "Duplicate soft package reference declaration is collapsed by normalized set";
constexpr const char* kSelfReferenceDetail =
    "Soft dependency targets the current package and is excluded from external dependencies";
constexpr const char* kPathWithoutPackageDetail =
    "Non-null soft object path has no collectable non-None package part and is not extracted";
constexpr const char* kUndeclaredPathDetail =
    "Soft object path package is absent from soft package reference declarations";
constexpr const char* kUnresolvedTargetDetail =
    "External soft dependency target is unresolved from this package alone; missing targets "
    "are semantic findings, not structural failures";

bool contains_name(const std::vector<std::string>& names, const std::string& candidate) {
    for (const std::string& existing : names) {
        if (object_paths_equal(existing, candidate)) {
            return true;
        }
    }
    return false;
}

bool is_null_soft_path(const Package& package, const SoftObjectPath& path) {
    if (path.variant == SoftObjectPath::Variant::modern_direct) {
        return package.names.is_none(path.package_name) &&
               package.names.is_none(path.asset_name) && path.sub_path.bytes.empty();
    }
    if (path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
        return package.names.is_none(path.legacy_asset_path) &&
               path.legacy_sub_path.is_semantically_empty();
    }
    return path.legacy_full_path.is_semantically_empty();
}

/** Extracts a package part from one soft object path entry. */
Status resolve_soft_path_package(const Package& package, const SoftObjectPath& path,
                                 std::string& out_package) {
    out_package.clear();
    if (path.variant == SoftObjectPath::Variant::modern_direct) {
        if (package.names.is_none(path.package_name)) {
            return {};
        }
        ValueResult<std::string> name = resolve_name_ref(package, path.package_name);
        if (!name) {
            return std::unexpected(name.error());
        }
        if (*name != "None") {
            out_package = std::move(*name);
        }
        return {};
    }
    if (path.variant == SoftObjectPath::Variant::legacy_fname_fstring) {
        if (package.names.is_none(path.legacy_asset_path)) {
            return {};
        }
        ValueResult<std::string> name = resolve_name_ref(package, path.legacy_asset_path);
        if (!name) {
            return std::unexpected(name.error());
        }
        if (*name != "None") {
            out_package = std::move(*name);
        }
        return {};
    }
    std::string full = path.legacy_full_path.to_utf8();
    const std::size_t dot = full.find('.');
    const std::size_t colon = full.find(':');
    std::size_t cut = std::string::npos;
    if (dot != std::string::npos) {
        cut = dot;
    }
    if (colon != std::string::npos && (cut == std::string::npos || colon < cut)) {
        cut = colon;
    }
    if (cut != std::string::npos) {
        full.resize(cut);
    }
    if (full != "None") {
        out_package = std::move(full);
    }
    return {};
}

void add_finding(std::vector<SoftDependencyFinding>& findings,
                 lu_soft_dependency_finding_kind kind, std::uint32_t source_flags,
                 std::uint32_t entry_index, std::string package_name, const char* detail) {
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
            add_finding(findings, LU_SOFT_DEPENDENCY_EMPTY_DECLARATION,
                        LU_SOFT_DEPENDENCY_SOURCE_DECLARATION,
                        static_cast<std::uint32_t>(index), std::string(),
                        kEmptyDeclarationDetail);
            continue;
        }
        ValueResult<std::string> name = resolve_name_ref(package, reference);
        if (!name) {
            return std::unexpected(name.error());
        }
        if (name->empty() || *name == "None") {
            add_finding(findings, LU_SOFT_DEPENDENCY_EMPTY_DECLARATION,
                        LU_SOFT_DEPENDENCY_SOURCE_DECLARATION,
                        static_cast<std::uint32_t>(index), std::string(),
                        kEmptyDeclarationDetail);
            continue;
        }
        if (contains_name(seen_declarations, *name)) {
            add_finding(findings, LU_SOFT_DEPENDENCY_DUPLICATE_DECLARATION,
                        LU_SOFT_DEPENDENCY_SOURCE_DECLARATION,
                        static_cast<std::uint32_t>(index), *name,
                        kDuplicateDeclarationDetail);
        } else {
            seen_declarations.push_back(*name);
        }
        if (!self_name.empty() && object_paths_equal(*name, self_name)) {
            add_finding(findings, LU_SOFT_DEPENDENCY_SELF_REFERENCE,
                        LU_SOFT_DEPENDENCY_SOURCE_DECLARATION,
                        static_cast<std::uint32_t>(index), *name, kSelfReferenceDetail);
        }
    }

    std::vector<std::string> reported_undeclared;
    for (std::size_t index = 0U; index < package.soft_object_paths.entries.size(); ++index) {
        const SoftObjectPath& path = package.soft_object_paths.entries[index];
        std::string package_part;
        const Status status = resolve_soft_path_package(package, path, package_part);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (package_part.empty()) {
            if (!is_null_soft_path(package, path)) {
                add_finding(findings, LU_SOFT_DEPENDENCY_PATH_WITHOUT_PACKAGE,
                            LU_SOFT_DEPENDENCY_SOURCE_SOFT_PATH,
                            static_cast<std::uint32_t>(index), std::string(),
                            kPathWithoutPackageDetail);
            }
            continue;
        }
        if (!self_name.empty() && object_paths_equal(package_part, self_name)) {
            add_finding(findings, LU_SOFT_DEPENDENCY_SELF_REFERENCE,
                        LU_SOFT_DEPENDENCY_SOURCE_SOFT_PATH,
                        static_cast<std::uint32_t>(index), package_part,
                        kSelfReferenceDetail);
            continue;
        }
        if (!contains_name(normalized->soft_package_declarations, package_part) &&
            !contains_name(reported_undeclared, package_part)) {
            reported_undeclared.push_back(package_part);
            add_finding(findings, LU_SOFT_DEPENDENCY_UNDECLARED_PATH_PACKAGE,
                        LU_SOFT_DEPENDENCY_SOURCE_SOFT_PATH,
                        static_cast<std::uint32_t>(index), package_part,
                        kUndeclaredPathDetail);
        }
    }

    std::vector<std::string> targets;
    for (const std::string& declared : normalized->soft_package_declarations) {
        if (!contains_name(targets, declared)) {
            targets.push_back(declared);
        }
    }
    for (const std::string& from_path : normalized->soft_object_path_packages) {
        if (!contains_name(targets, from_path)) {
            targets.push_back(from_path);
        }
    }
    for (std::size_t index = 0U; index < targets.size(); ++index) {
        const std::string& target = targets[index];
        std::uint32_t flags = 0U;
        if (contains_name(normalized->soft_package_declarations, target)) {
            flags |= LU_SOFT_DEPENDENCY_SOURCE_DECLARATION;
        }
        if (contains_name(normalized->soft_object_path_packages, target)) {
            flags |= LU_SOFT_DEPENDENCY_SOURCE_SOFT_PATH;
        }
        if (contains_name(normalized->hard_packages, target)) {
            flags |= LU_SOFT_DEPENDENCY_SOURCE_HARD_IMPORT;
        }
        add_finding(findings, LU_SOFT_DEPENDENCY_UNRESOLVED_TARGET, flags,
                    static_cast<std::uint32_t>(index), target, kUnresolvedTargetDetail);
    }
    return findings;
}

} // namespace libuasset
