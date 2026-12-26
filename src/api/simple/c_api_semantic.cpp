#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "package/package.h"
#include "package/package_util.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "package-semantic";

uasset_status invalid(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                              ErrorCategory::invalid_argument, message, GSection);
}

} // namespace

extern "C" {

uasset_status uasset_package_get_metadata(uasset_package* package,
                                          uasset_package_metadata* out_metadata,
                                          uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package metadata failure", [&]() -> uasset_status {
            if (package == nullptr || out_metadata == nullptr) {
                return invalid(error, "Package and output metadata must be non-NULL");
            }
            const libuasset::Package& p = package->package;
            uasset_package_metadata result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.package_flags = p.summary.package_flags;
            result.effective_package_flags = p.summary.effective_package_flags();
            result.file_version_ue4 = p.summary.versions.ue4;
            result.file_version_ue5 = p.summary.versions.ue5;
            result.name_count = static_cast<std::uint32_t>(p.names.entries().size());
            result.import_count = static_cast<std::uint32_t>(p.imports.entries().size());
            result.export_count = static_cast<std::uint32_t>(p.exports.entries().size());
            const std::string package_name = p.summary.package_name.to_utf8();
            const uasset_status status =
                make_uasset_strings({{&package_name, &result.package_name}}, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_metadata = result;
            return UASSET_OK;
        });
}

uasset_status uasset_package_get_object_metadata(uasset_package* package, uasset_object_kind kind,
                                                 std::uint32_t index,
                                                 uasset_object_metadata* out_metadata,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected object metadata failure", [&]() -> uasset_status {
            if (package == nullptr || out_metadata == nullptr) {
                return invalid(error, "Package and output metadata must be non-NULL");
            }
            const std::uint32_t kind_bits = static_cast<std::uint32_t>(enum_storage_bits(kind));
            const bool is_import = kind_bits == static_cast<std::uint32_t>(UASSET_OBJECT_IMPORT);
            const bool is_export = kind_bits == static_cast<std::uint32_t>(UASSET_OBJECT_EXPORT);
            if (!is_import && !is_export) {
                return invalid(error, "Object kind is invalid");
            }
            const libuasset::Package& p = package->package;
            std::string name;
            std::string path;
            std::string class_path;
            if (is_import) {
                if (index >= p.imports.entries().size()) {
                    return invalid(error, "Import object index is out of range");
                }
                const libuasset::ImportEntry& entry = p.imports.entries()[index];
                libuasset::ValueResult<std::string> resolved_name =
                    libuasset::resolve_name_ref(p, entry.object_name);
                if (!resolved_name) {
                    return set_error(error, resolved_name.error());
                }
                name = std::move(*resolved_name);
                if (index > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()) - 1U) {
                    return invalid(error, "Import index exceeds the package index range");
                }
                const std::int32_t reference = -static_cast<std::int32_t>(index) - 1;
                libuasset::ValueResult<std::string> resolved_path =
                    libuasset::resolve_object_path(p, reference);
                if (!resolved_path) {
                    return set_error(error, resolved_path.error());
                }
                path = std::move(*resolved_path);
                if (!p.names.is_none(entry.class_package)) {
                    libuasset::ValueResult<std::string> class_package =
                        libuasset::resolve_name_ref(p, entry.class_package);
                    if (!class_package) {
                        return set_error(error, class_package.error());
                    }
                    class_path = std::move(*class_package);
                }
                if (!p.names.is_none(entry.class_name)) {
                    libuasset::ValueResult<std::string> class_name =
                        libuasset::resolve_name_ref(p, entry.class_name);
                    if (!class_name) {
                        return set_error(error, class_name.error());
                    }
                    if (!class_path.empty()) {
                        class_path.push_back('.');
                    }
                    class_path += *class_name;
                }
            } else {
                if (index >= p.exports.entries().size()) {
                    return invalid(error, "Export object index is out of range");
                }
                const libuasset::ExportEntry& entry = p.exports.entries()[index];
                libuasset::ValueResult<std::string> resolved_name =
                    libuasset::resolve_name_ref(p, entry.object_name);
                if (!resolved_name) {
                    return set_error(error, resolved_name.error());
                }
                name = std::move(*resolved_name);
                libuasset::ValueResult<std::string> resolved_path =
                    libuasset::resolve_export_object_path(p, index);
                if (!resolved_path) {
                    return set_error(error, resolved_path.error());
                }
                path = std::move(*resolved_path);
                if (entry.class_index != 0) {
                    libuasset::ValueResult<std::string> class_object =
                        libuasset::resolve_object_path(p, entry.class_index);
                    if (!class_object) {
                        return set_error(error, class_object.error());
                    }
                    class_path = std::move(*class_object);
                }
            }
            uasset_object_metadata result{};
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.kind = kind_bits;
            result.index = index;
            result.is_asset =
                is_export && p.exports.entries()[index].is_asset ? 1U : 0U;
            const uasset_status status =
                make_uasset_strings({{&name, &result.name},
                                     {&path, &result.path},
                                     {&class_path, &result.class_path}},
                                    error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_metadata = result;
            return UASSET_OK;
        });
}

uasset_status uasset_package_find_name(uasset_package* package, const char* name,
                                       uasset_lookup_result* out_result,
                                       std::uint32_t* out_name_index,
                                       std::uint32_t* out_match_count, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected name lookup failure", [&]() -> uasset_status {
            if (package == nullptr || name == nullptr || out_result == nullptr ||
                out_name_index == nullptr || out_match_count == nullptr) {
                return invalid(error, "Package, name and output pointers must be non-NULL");
            }
            const std::vector<libuasset::NameEntry>& entries =
                package->package.names.entries();
            std::uint32_t matches = 0U;
            std::uint32_t first = 0U;
            for (std::size_t index = 0U; index < entries.size(); ++index) {
                if (entries[index].name.to_utf8() == name) {
                    if (matches == 0U) {
                        first = static_cast<std::uint32_t>(index);
                    }
                    ++matches;
                }
            }
            uasset_lookup_result result = UASSET_LOOKUP_ABSENT;
            if (matches == 1U) {
                result = UASSET_LOOKUP_FOUND;
            } else if (matches > 1U) {
                result = UASSET_LOOKUP_AMBIGUOUS;
            }
            *out_result = result;
            *out_match_count = matches;
            if (matches > 0U) {
                *out_name_index = first;
            }
            return UASSET_OK;
        });
}

uasset_status uasset_package_find_object_by_name(uasset_package* package, const char* name,
                                                 uasset_lookup_result* out_result,
                                                 uasset_object_kind* out_kind,
                                                 std::uint32_t* out_index,
                                                 std::uint32_t* out_match_count,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected object name lookup failure", [&]() -> uasset_status {
            if (package == nullptr || name == nullptr || out_result == nullptr ||
                out_kind == nullptr || out_index == nullptr || out_match_count == nullptr) {
                return invalid(error, "Package, name and output pointers must be non-NULL");
            }
            const libuasset::Package& p = package->package;
            std::uint32_t matches = 0U;
            uasset_object_kind kind = UASSET_OBJECT_IMPORT;
            std::uint32_t index = 0U;
            for (std::size_t i = 0U; i < p.imports.entries().size(); ++i) {
                libuasset::ValueResult<std::string> text =
                    libuasset::resolve_name_ref(p, p.imports.entries()[i].object_name);
                if (!text) {
                    return set_error(error, text.error());
                }
                if (*text == name) {
                    if (matches == 0U) {
                        kind = UASSET_OBJECT_IMPORT;
                        index = static_cast<std::uint32_t>(i);
                    }
                    ++matches;
                }
            }
            for (std::size_t i = 0U; i < p.exports.entries().size(); ++i) {
                libuasset::ValueResult<std::string> text =
                    libuasset::resolve_name_ref(p, p.exports.entries()[i].object_name);
                if (!text) {
                    return set_error(error, text.error());
                }
                if (*text == name) {
                    if (matches == 0U) {
                        kind = UASSET_OBJECT_EXPORT;
                        index = static_cast<std::uint32_t>(i);
                    }
                    ++matches;
                }
            }
            uasset_lookup_result result = UASSET_LOOKUP_ABSENT;
            if (matches == 1U) {
                result = UASSET_LOOKUP_FOUND;
            } else if (matches > 1U) {
                result = UASSET_LOOKUP_AMBIGUOUS;
            }
            *out_result = result;
            *out_match_count = matches;
            if (matches > 0U) {
                *out_kind = kind;
                *out_index = index;
            }
            return UASSET_OK;
        });
}

uasset_status uasset_package_find_object_by_path(uasset_package* package, const char* path,
                                                 uasset_lookup_result* out_result,
                                                 uasset_object_kind* out_kind,
                                                 std::uint32_t* out_index,
                                                 std::uint32_t* out_match_count,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected object path lookup failure", [&]() -> uasset_status {
            if (package == nullptr || path == nullptr || out_result == nullptr ||
                out_kind == nullptr || out_index == nullptr || out_match_count == nullptr) {
                return invalid(error, "Package, path and output pointers must be non-NULL");
            }
            const libuasset::Package& p = package->package;
            const std::string_view query(path);
            std::uint32_t matches = 0U;
            uasset_object_kind kind = UASSET_OBJECT_IMPORT;
            std::uint32_t index = 0U;
            for (std::size_t i = 0U; i < p.imports.entries().size(); ++i) {
                if (i > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) - 1U) {
                    return invalid(error, "Import index exceeds the package index range");
                }
                const std::int32_t reference = -static_cast<std::int32_t>(i) - 1;
                libuasset::ValueResult<std::string> resolved =
                    libuasset::resolve_object_path(p, reference);
                if (!resolved) {
                    return set_error(error, resolved.error());
                }
                if (libuasset::object_paths_equal(*resolved, query)) {
                    if (matches == 0U) {
                        kind = UASSET_OBJECT_IMPORT;
                        index = static_cast<std::uint32_t>(i);
                    }
                    ++matches;
                }
            }
            for (std::size_t i = 0U; i < p.exports.entries().size(); ++i) {
                libuasset::ValueResult<std::string> resolved = libuasset::resolve_export_object_path(
                    p, static_cast<std::uint32_t>(i));
                if (!resolved) {
                    return set_error(error, resolved.error());
                }
                if (libuasset::object_paths_equal(*resolved, query)) {
                    if (matches == 0U) {
                        kind = UASSET_OBJECT_EXPORT;
                        index = static_cast<std::uint32_t>(i);
                    }
                    ++matches;
                }
            }
            uasset_lookup_result result = UASSET_LOOKUP_ABSENT;
            if (matches == 1U) {
                result = UASSET_LOOKUP_FOUND;
            } else if (matches > 1U) {
                result = UASSET_LOOKUP_AMBIGUOUS;
            }
            *out_result = result;
            *out_match_count = matches;
            if (matches > 0U) {
                *out_kind = kind;
                *out_index = index;
            }
            return UASSET_OK;
        });
}

} // extern "C"
