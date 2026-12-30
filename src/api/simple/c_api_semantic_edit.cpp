// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/advanced/property/c_api_property_adapter_internal.h"
#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_package_options.h"
#include "objects/object_authoring.h"
#include "package/package.h"
#include "package/package_authoring.h"
#include "package/package_lookup.h"
#include "package/package_util.h"
#include "package/package_writer.h"
#include "property/object_flags_private.h"
#include "property/object_values.h"
#include "property/property_mutation.h"
#include "property/property_mutation_internal.h"
#include "property/property_tag_wire.h"

using libuasset::ErrorCategory;
using libuasset::ImportEntry;
using libuasset::Package;
using libuasset::PackageTransaction;
using libuasset::Status;
using libuasset::ValueResult;
using namespace libuasset::c_api_detail;

/** Owns one isolated staged package and its lifetime registration. */
struct uasset_edit_session {
    uasset_package* target = nullptr;
    Package staged{};
    std::vector<std::uint8_t> baseline_bytes;
    bool open = true;
    bool registered = false;
    /** True while a session entry point is running; forbids reentrant lifetime changes. */
    bool busy = false;
    /** Deferred release requested from inside a callback; freed once not busy. */
    bool release_pending = false;
};

namespace {

constexpr const char* GSection = "simple-semantic-edit";
/**
 * Serialized size of an empty object script: one root class-control byte
 * followed by the None terminator NameRef for class streams under UE5.
 */
constexpr std::size_t GEmptyScriptSize =
    static_cast<std::size_t>(libuasset::GTagByteWireBytes + libuasset::GTagNameRefWireBytes);

std::mutex GSessionMutex;
std::set<const uasset_package*> GActiveSessionTargets;

uasset_status invalid(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                             message, GSection);
}

uasset_status unsupported(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                             ErrorCategory::unsupported_operation, message, GSection);
}

uasset_status preservation(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_PRESERVATION, ErrorCategory::preservation, message,
                             GSection);
}

/** Converts a failed internal Status into the public error/status pair. */
uasset_status from_status(uasset_error* error, const Status& status) {
    if (status) {
        return UASSET_OK;
    }
    return set_error(error, status.error());
}

uasset_status from_error(uasset_error* error, const libuasset::Error& failure) {
    return set_error(error, failure);
}

void unregister_session(uasset_edit_session* session) noexcept {
    if (session == nullptr || !session->registered) {
        return;
    }
    try {
        std::lock_guard<std::mutex> lock(GSessionMutex);
        GActiveSessionTargets.erase(session->target);
    } catch (...) {
    }
    session->registered = false;
}

uasset_status check_open(uasset_edit_session* session, uasset_error* error) {
    if (session == nullptr) {
        return invalid(error, "Edit session must be non-NULL");
    }
    if (!session->open) {
        return unsupported(error, "Edit session is closed or otherwise unavailable");
    }
    if (session->busy) {
        return unsupported(error, "Edit session cannot be re-entered from a resolver callback");
    }
    return UASSET_OK;
}

/** Marks the session busy for the duration of one entry point and completes deferred release. */
class SessionBusyGuard {
  public:
    explicit SessionBusyGuard(uasset_edit_session* session) noexcept : session_(session) {
        if (session_ != nullptr) {
            session_->busy = true;
        }
    }
    ~SessionBusyGuard() {
        if (session_ == nullptr) {
            return;
        }
        session_->busy = false;
        if (session_->release_pending) {
            session_->release_pending = false;
            unregister_session(session_);
            delete session_;
        }
    }
    SessionBusyGuard(const SessionBusyGuard&) = delete;
    SessionBusyGuard& operator=(const SessionBusyGuard&) = delete;

  private:
    uasset_edit_session* session_;
};

/** Parses one canonical object path into package segment and object components. */
bool parse_object_path(const std::string& path, std::string& package_segment,
                       std::vector<std::string>& components) {
    package_segment.clear();
    components.clear();
    if (path.empty()) {
        return false;
    }
    const std::size_t dot = path.find('.');
    std::string_view rest(path);
    if (dot != std::string::npos) {
        if (dot == 0U || dot + 1U >= path.size()) {
            return false;
        }
        package_segment = path.substr(0U, dot);
        rest = std::string_view(path).substr(dot + 1U);
    }
    std::size_t start = 0U;
    while (start <= rest.size()) {
        const std::size_t colon = rest.find(':', start);
        const std::string_view part = colon == std::string_view::npos
                                          ? rest.substr(start)
                                          : rest.substr(start, colon - start);
        if (part.empty()) {
            return false;
        }
        components.emplace_back(part);
        if (colon == std::string_view::npos) {
            break;
        }
        start = colon + 1U;
    }
    return !components.empty();
}

std::int32_t package_index_for_match(const libuasset::PackageLookupMatch& match) noexcept {
    if (match.is_export) {
        return static_cast<std::int32_t>(match.index) + 1;
    }
    return -static_cast<std::int32_t>(match.index) - 1;
}

uasset_status ensure_name(PackageTransaction& local, const char* text, std::uint32_t& out_index,
                          uasset_error* error) {
    const Status added = local.add_name(text, out_index);
    if (!added) {
        return from_status(error, added);
    }
    return UASSET_OK;
}

uasset_status ensure_package_root_import(PackageTransaction& local, const std::string& package_path,
                                         std::int32_t& out_reference, uasset_error* error) {
    if (package_path.empty()) {
        return invalid(error, "Object path has no package segment");
    }
    std::uint32_t core_name = 0U;
    std::uint32_t package_class = 0U;
    std::uint32_t package_path_name = 0U;
    uasset_status status = ensure_name(local, "/Script/CoreUObject", core_name, error);
    if (status != UASSET_OK) {
        return status;
    }
    status = ensure_name(local, "Package", package_class, error);
    if (status != UASSET_OK) {
        return status;
    }
    status = ensure_name(local, package_path.c_str(), package_path_name, error);
    if (status != UASSET_OK) {
        return status;
    }
    ImportEntry entry;
    entry.class_package = {static_cast<std::int32_t>(core_name), 0};
    entry.class_name = {static_cast<std::int32_t>(package_class), 0};
    entry.object_name = {static_cast<std::int32_t>(package_path_name), 0};
    entry.outer_index = 0;
    std::uint32_t index = 0U;
    const Status added = local.add_or_reuse_import(entry, index);
    if (!added) {
        return from_status(error, added);
    }
    out_reference = -static_cast<std::int32_t>(index) - 1;
    return UASSET_OK;
}

enum class ImportRole { object, class_type };

uasset_status ensure_object_index(PackageTransaction& local, const std::string& path,
                                  ImportRole role, std::int32_t& out_index, uasset_error* error) {
    if (path.empty()) {
        return invalid(error, "Object path must be non-empty");
    }
    ValueResult<libuasset::PackageLookupMatch> found =
        libuasset::find_object_path_matches(local.candidate(), path);
    if (!found) {
        return from_error(error, found.error());
    }
    if (found->match_count > 1U) {
        return invalid(error, "Object path is ambiguous in the package");
    }
    if (found->match_count == 1U) {
        out_index = package_index_for_match(*found);
        return UASSET_OK;
    }
    std::string package_segment;
    std::vector<std::string> components;
    if (!parse_object_path(path, package_segment, components) || package_segment.empty()) {
        return invalid(error, "Import creation requires a package-qualified object path");
    }
    std::int32_t current_reference = 0;
    uasset_status status =
        ensure_package_root_import(local, package_segment, current_reference, error);
    if (status != UASSET_OK) {
        return status;
    }
    std::uint32_t core_name = 0U;
    std::uint32_t object_class = 0U;
    std::uint32_t class_name = 0U;
    status = ensure_name(local, "/Script/CoreUObject", core_name, error);
    if (status != UASSET_OK) {
        return status;
    }
    status = ensure_name(local, "Object", object_class, error);
    if (status != UASSET_OK) {
        return status;
    }
    status = ensure_name(local, "Class", class_name, error);
    if (status != UASSET_OK) {
        return status;
    }
    for (std::size_t i = 0U; i < components.size(); ++i) {
        std::uint32_t name_index = 0U;
        status = ensure_name(local, components[i].c_str(), name_index, error);
        if (status != UASSET_OK) {
            return status;
        }
        const bool is_final = i + 1U == components.size();
        const std::uint32_t owner_class =
            (is_final && role == ImportRole::class_type) ? class_name : object_class;
        ImportEntry entry;
        entry.class_package = {static_cast<std::int32_t>(core_name), 0};
        entry.class_name = {static_cast<std::int32_t>(owner_class), 0};
        entry.object_name = {static_cast<std::int32_t>(name_index), 0};
        entry.outer_index = current_reference;
        std::uint32_t import_index = 0U;
        const Status added = local.add_or_reuse_import(entry, import_index);
        if (!added) {
            return from_status(error, added);
        }
        current_reference = -static_cast<std::int32_t>(import_index) - 1;
    }
    out_index = current_reference;
    return UASSET_OK;
}

uasset_status resolve_existing_export(PackageTransaction& local, const std::string& path,
                                      std::uint32_t& out_index, uasset_error* error) {
    if (path.empty()) {
        return invalid(error, "Export path must be non-empty");
    }
    ValueResult<libuasset::PackageLookupMatch> found =
        libuasset::find_object_path_matches(local.candidate(), path);
    if (!found) {
        return from_error(error, found.error());
    }
    if (found->match_count == 0U || !found->is_export) {
        return invalid(error, "Export path was not found in the package");
    }
    if (found->match_count > 1U) {
        return invalid(error, "Export path is ambiguous in the package");
    }
    out_index = found->index;
    return UASSET_OK;
}

uasset_status resolve_export_or_import(PackageTransaction& local, const std::string& path,
                                       std::int32_t& out_index, uasset_error* error) {
    if (path.empty()) {
        return invalid(error, "Outer path must be non-empty");
    }
    ValueResult<libuasset::PackageLookupMatch> found =
        libuasset::find_object_path_matches(local.candidate(), path);
    if (!found) {
        return from_error(error, found.error());
    }
    if (found->match_count == 0U) {
        return invalid(error, "Outer path was not found in the package");
    }
    if (found->match_count > 1U) {
        return invalid(error, "Outer path is ambiguous in the package");
    }
    out_index = package_index_for_match(*found);
    return UASSET_OK;
}

uasset_status derive_outer_index(PackageTransaction& local, const std::string& path,
                                 std::string& out_short_name, std::int32_t& out_outer,
                                 uasset_error* error) {
    std::string package_segment;
    std::vector<std::string> components;
    if (!parse_object_path(path, package_segment, components)) {
        return invalid(error, "Object path is invalid");
    }
    out_short_name = components.back();
    if (components.size() == 1U) {
        if (package_segment.empty()) {
            return invalid(error, "Object path must include a package segment");
        }
        if (!local.candidate().summary.package_name.is_semantically_empty() &&
            libuasset::object_paths_equal(local.candidate().summary.package_name.to_utf8(),
                                          package_segment)) {
            out_outer = 0;
            return UASSET_OK;
        }
        return ensure_package_root_import(local, package_segment, out_outer, error);
    }
    std::string outer_path = package_segment;
    if (!outer_path.empty()) {
        outer_path.push_back('.');
    }
    for (std::size_t i = 0U; i + 1U < components.size(); ++i) {
        if (i > 0U) {
            outer_path.push_back(':');
        }
        outer_path += components[i];
    }
    return resolve_export_or_import(local, outer_path, out_outer, error);
}

uasset_status ensure_absent_object(PackageTransaction& local, const std::string& path,
                                   uasset_error* error) {
    ValueResult<libuasset::PackageLookupMatch> found =
        libuasset::find_object_path_matches(local.candidate(), path);
    if (!found) {
        return from_error(error, found.error());
    }
    if (found->match_count != 0U) {
        return invalid(error, "Object path already exists in the package");
    }
    return UASSET_OK;
}

/** Collects every ENUM entry text referenced by a translated value tree. */
void collect_enum_entries(const libuasset::PropertyMutationValue& value, std::size_t depth,
                          std::vector<std::string>& out) {
    if (depth > libuasset::property_mutation_detail::GMaxMutationPathDepth) {
        return;
    }
    if (value.kind == libuasset::PropertyMutationValueKind::enum_name) {
        out.push_back(value.text);
        return;
    }
    if (value.map_key) {
        collect_enum_entries(*value.map_key, depth + 1U, out);
    }
    if (value.map_value) {
        collect_enum_entries(*value.map_value, depth + 1U, out);
    }
}

/** Translates a simple edit request through the shared property adapter helpers. */
uasset_status translate_simple_request(const uasset_edit_property_request& request,
                                       libuasset::PropertyMutation& out, uasset_error* error) {
    const Status translated =
        libuasset::c_api_detail::translate_simple_property_request(request, GSection, out);
    if (!translated) {
        return set_error(error, translated.error());
    }
    return UASSET_OK;
}

uasset_status apply_object_operation(PackageTransaction& local,
                                     const uasset_edit_object_request& request,
                                     uasset_error* error) {
    const Package& package_context = local.candidate();
    const std::uint32_t allowed = UASSET_EDIT_OBJECT_HAS_CLASS | UASSET_EDIT_OBJECT_HAS_SUPER |
                                  UASSET_EDIT_OBJECT_HAS_TEMPLATE | UASSET_EDIT_OBJECT_HAS_OUTER |
                                  UASSET_EDIT_OBJECT_HAS_FLAGS | UASSET_EDIT_OBJECT_HAS_IS_ASSET |
                                  UASSET_EDIT_OBJECT_REMAP_REFERENCES |
                                  UASSET_EDIT_OBJECT_REMOVE_DESCENDANTS;
    if ((request.flags & ~allowed) != 0U) {
        return invalid(error, "uasset_edit_object_request.flags contains unknown bits");
    }
    if (request.path == nullptr || request.path[0] == '\0') {
        return invalid(error, "Object path must be non-empty");
    }
    switch (request.operation) {
    case UASSET_EDIT_OBJECT_CREATE: {
        const std::uint32_t disallowed =
            UASSET_EDIT_OBJECT_REMAP_REFERENCES | UASSET_EDIT_OBJECT_REMOVE_DESCENDANTS;
        if ((request.flags & disallowed) != 0U) {
            return invalid(error, "Create does not accept duplicate/remove option flags");
        }
        if (request.class_path == nullptr || request.class_path[0] == '\0') {
            return invalid(error, "Create requires class_path");
        }
        const std::string target_path(request.path);
        uasset_status status = ensure_absent_object(local, target_path, error);
        if (status != UASSET_OK) {
            return status;
        }
        std::string short_name;
        std::int32_t outer_index = 0;
        status = derive_outer_index(local, target_path, short_name, outer_index, error);
        if (status != UASSET_OK) {
            return status;
        }
        if ((request.flags & UASSET_EDIT_OBJECT_HAS_OUTER) != 0U) {
            if (request.outer_path == nullptr || request.outer_path[0] == '\0') {
                return invalid(error, "HAS_OUTER requires outer_path");
            }
            status = ensure_object_index(local, request.outer_path, ImportRole::object, outer_index,
                                         error);
            if (status != UASSET_OK) {
                return status;
            }
        }
        std::int32_t class_index = 0;
        status = ensure_object_index(local, request.class_path, ImportRole::class_type, class_index,
                                     error);
        if (status != UASSET_OK) {
            return status;
        }
        std::int32_t super_index = 0;
        if ((request.flags & UASSET_EDIT_OBJECT_HAS_SUPER) != 0U) {
            if (request.super_path == nullptr || request.super_path[0] == '\0') {
                return invalid(error, "HAS_SUPER requires super_path");
            }
            status = ensure_object_index(local, request.super_path, ImportRole::object, super_index,
                                         error);
            if (status != UASSET_OK) {
                return status;
            }
        }
        std::int32_t template_index = 0;
        if ((request.flags & UASSET_EDIT_OBJECT_HAS_TEMPLATE) != 0U) {
            if (request.template_path == nullptr || request.template_path[0] == '\0') {
                return invalid(error, "HAS_TEMPLATE requires template_path");
            }
            status = ensure_object_index(local, request.template_path, ImportRole::object,
                                         template_index, error);
            if (status != UASSET_OK) {
                return status;
            }
        }
        std::uint32_t name_index = 0U;
        status = ensure_name(local, short_name.c_str(), name_index, error);
        if (status != UASSET_OK) {
            return status;
        }
        const std::uint32_t object_flags =
            (request.flags & UASSET_EDIT_OBJECT_HAS_FLAGS) != 0U ? request.object_flags : 0U;
        const bool is_asset =
            (request.flags & UASSET_EDIT_OBJECT_HAS_IS_ASSET) != 0U && request.is_asset != 0U;
        const std::vector<std::uint8_t> script(GEmptyScriptSize, 0U);
        libuasset::OrdinaryObjectPayloadRequest payload_request;
        payload_request.script = script;
        payload_request.class_default_object =
            (object_flags &
             libuasset::object_flag_detail::kAuthorableObjectFlagClassDefaultObject) != 0U;
        ValueResult<std::vector<std::uint8_t>> payload =
            libuasset::author_ordinary_object_payload(package_context, payload_request);
        if (!payload) {
            return from_error(error, payload.error());
        }
        const bool stores_offsets = package_context.summary.versions.ue5_at_least(
            libuasset::ue5_version::kScriptSerializationOffset);
        libuasset::ExportEntry entry;
        entry.class_index = class_index;
        entry.super_index = super_index;
        entry.template_index = template_index;
        entry.outer_index = outer_index;
        entry.object_name = {static_cast<std::int32_t>(name_index), 0};
        entry.object_flags = object_flags;
        entry.is_asset = is_asset;
        entry.has_script_offsets = stores_offsets;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset =
            stores_offsets ? static_cast<std::int64_t>(script.size()) : 0;
        std::uint32_t export_index = 0U;
        const Status added = local.add_export(
            entry, std::span<const std::uint8_t>(payload->data(), payload->size()), export_index);
        if (!added) {
            return from_status(error, added);
        }
        return UASSET_OK;
    }
    case UASSET_EDIT_OBJECT_DUPLICATE: {
        const std::uint32_t disallowed =
            UASSET_EDIT_OBJECT_HAS_CLASS | UASSET_EDIT_OBJECT_HAS_SUPER |
            UASSET_EDIT_OBJECT_HAS_TEMPLATE | UASSET_EDIT_OBJECT_HAS_FLAGS |
            UASSET_EDIT_OBJECT_HAS_IS_ASSET | UASSET_EDIT_OBJECT_REMOVE_DESCENDANTS;
        if ((request.flags & disallowed) != 0U) {
            return invalid(error, "Duplicate does not accept field override flags");
        }
        std::uint32_t source_index = 0U;
        uasset_status status = resolve_existing_export(local, request.path, source_index, error);
        if (status != UASSET_OK) {
            return status;
        }
        libuasset::DuplicateExportOptions options;
        options.remap_source_references =
            (request.flags & UASSET_EDIT_OBJECT_REMAP_REFERENCES) != 0U;
        if (request.destination != nullptr && request.destination[0] != '\0') {
            const std::string destination(request.destination);
            ValueResult<libuasset::PackageLookupMatch> existing =
                libuasset::find_object_path_matches(local.candidate(), destination);
            if (!existing) {
                return from_error(error, existing.error());
            }
            if (existing->match_count != 0U) {
                return invalid(error, "Duplicate destination already exists");
            }
            std::string short_name;
            std::int32_t outer_index = 0;
            std::string package_segment;
            std::vector<std::string> components;
            const bool parsed = parse_object_path(destination, package_segment, components);
            if (parsed && components.size() == 1U && package_segment.empty()) {
                short_name = components[0];
                outer_index = local.candidate().exports[source_index].outer_index;
            } else {
                status = derive_outer_index(local, destination, short_name, outer_index, error);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            options.object_name = short_name;
            if ((request.flags & UASSET_EDIT_OBJECT_HAS_OUTER) != 0U) {
                if (request.outer_path == nullptr || request.outer_path[0] == '\0') {
                    return invalid(error, "HAS_OUTER requires outer_path");
                }
                status = ensure_object_index(local, request.outer_path, ImportRole::object,
                                             outer_index, error);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            options.outer_index = outer_index;
        } else if ((request.flags & UASSET_EDIT_OBJECT_HAS_OUTER) != 0U) {
            if (request.outer_path == nullptr || request.outer_path[0] == '\0') {
                return invalid(error, "HAS_OUTER requires outer_path");
            }
            std::int32_t outer_index = 0;
            status = ensure_object_index(local, request.outer_path, ImportRole::object, outer_index,
                                         error);
            if (status != UASSET_OK) {
                return status;
            }
            options.outer_index = outer_index;
        }
        std::uint32_t new_index = 0U;
        const Status duplicated = local.duplicate_export(source_index, new_index, options);
        if (!duplicated) {
            return from_status(error, duplicated);
        }
        return UASSET_OK;
    }
    case UASSET_EDIT_OBJECT_MODIFY: {
        const std::uint32_t disallowed =
            UASSET_EDIT_OBJECT_REMAP_REFERENCES | UASSET_EDIT_OBJECT_REMOVE_DESCENDANTS;
        if ((request.flags & disallowed) != 0U) {
            return invalid(error, "Modify does not accept duplicate/remove option flags");
        }
        if (request.destination != nullptr && request.destination[0] != '\0') {
            return invalid(error, "Modify does not rename; destination must be NULL");
        }
        std::uint32_t export_index = 0U;
        uasset_status status = resolve_existing_export(local, request.path, export_index, error);
        if (status != UASSET_OK) {
            return status;
        }
        libuasset::ExportEntryPatch patch;
        if ((request.flags & UASSET_EDIT_OBJECT_HAS_CLASS) != 0U) {
            if (request.class_path == nullptr || request.class_path[0] == '\0') {
                return invalid(error, "HAS_CLASS requires class_path");
            }
            std::int32_t index = 0;
            status = ensure_object_index(local, request.class_path, ImportRole::class_type, index,
                                         error);
            if (status != UASSET_OK) {
                return status;
            }
            patch.class_index = index;
        }
        if ((request.flags & UASSET_EDIT_OBJECT_HAS_SUPER) != 0U) {
            if (request.super_path == nullptr || request.super_path[0] == '\0') {
                return invalid(error, "HAS_SUPER requires super_path");
            }
            std::int32_t index = 0;
            status =
                ensure_object_index(local, request.super_path, ImportRole::object, index, error);
            if (status != UASSET_OK) {
                return status;
            }
            patch.super_index = index;
        }
        if ((request.flags & UASSET_EDIT_OBJECT_HAS_TEMPLATE) != 0U) {
            if (request.template_path == nullptr || request.template_path[0] == '\0') {
                return invalid(error, "HAS_TEMPLATE requires template_path");
            }
            std::int32_t index = 0;
            status =
                ensure_object_index(local, request.template_path, ImportRole::object, index, error);
            if (status != UASSET_OK) {
                return status;
            }
            patch.template_index = index;
        }
        if ((request.flags & UASSET_EDIT_OBJECT_HAS_OUTER) != 0U) {
            if (request.outer_path == nullptr || request.outer_path[0] == '\0') {
                return invalid(error, "HAS_OUTER requires outer_path");
            }
            std::int32_t index = 0;
            status =
                ensure_object_index(local, request.outer_path, ImportRole::object, index, error);
            if (status != UASSET_OK) {
                return status;
            }
            patch.outer_index = index;
        }
        if ((request.flags & UASSET_EDIT_OBJECT_HAS_FLAGS) != 0U) {
            patch.object_flags = request.object_flags;
        }
        if ((request.flags & UASSET_EDIT_OBJECT_HAS_IS_ASSET) != 0U) {
            patch.is_asset = request.is_asset != 0U;
        }
        const Status modified = local.modify_export(export_index, patch);
        if (!modified) {
            return from_status(error, modified);
        }
        return UASSET_OK;
    }
    case UASSET_EDIT_OBJECT_REMOVE: {
        const std::uint32_t disallowed =
            UASSET_EDIT_OBJECT_HAS_CLASS | UASSET_EDIT_OBJECT_HAS_SUPER |
            UASSET_EDIT_OBJECT_HAS_TEMPLATE | UASSET_EDIT_OBJECT_HAS_OUTER |
            UASSET_EDIT_OBJECT_HAS_FLAGS | UASSET_EDIT_OBJECT_HAS_IS_ASSET |
            UASSET_EDIT_OBJECT_REMAP_REFERENCES;
        if ((request.flags & disallowed) != 0U) {
            return invalid(error, "Remove does not accept field/duplicate option flags");
        }
        std::uint32_t export_index = 0U;
        uasset_status status = resolve_existing_export(local, request.path, export_index, error);
        if (status != UASSET_OK) {
            return status;
        }
        libuasset::RemoveExportOptions options;
        options.remove_descendants = (request.flags & UASSET_EDIT_OBJECT_REMOVE_DESCENDANTS) != 0U;
        if (request.destination != nullptr && request.destination[0] != '\0') {
            if (options.remove_descendants) {
                return invalid(error, "Remove replacement and descendants are mutually exclusive");
            }
            std::uint32_t replacement = 0U;
            status = resolve_existing_export(local, request.destination, replacement, error);
            if (status != UASSET_OK) {
                return status;
            }
            options.replacement_export_index = replacement;
        }
        const Status removed = local.remove_export(export_index, options);
        if (!removed) {
            return from_status(error, removed);
        }
        return UASSET_OK;
    }
    default:
        return invalid(error, "uasset_edit_object_request.operation is invalid");
    }
}

} // namespace

extern "C" {

uasset_status uasset_package_edit_begin(uasset_package* package, uasset_edit_session** out_session,
                                        uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected edit session begin failure", [&]() -> uasset_status {
            if (package == nullptr || out_session == nullptr) {
                return invalid(error, "Package and output session must be non-NULL");
            }
            if (!package->owned) {
                return unsupported(
                    error, "A transaction-scoped borrowed package cannot start an edit session");
            }
            {
                std::lock_guard<std::mutex> lock(GSessionMutex);
                if (GActiveSessionTargets.find(package) != GActiveSessionTargets.end()) {
                    return unsupported(error, "An edit session is already open on this package");
                }
                GActiveSessionTargets.insert(package);
            }
            // Registration is published before the staged copy/baseline so a
            // concurrent begin cannot race; every failure path below must undo
            // it, including exceptions escaping allocation or serialization.
            struct RegistrationGuard {
                const uasset_package* target = nullptr;
                bool active = true;
                ~RegistrationGuard() {
                    if (!active) {
                        return;
                    }
                    try {
                        std::lock_guard<std::mutex> lock(GSessionMutex);
                        GActiveSessionTargets.erase(target);
                    } catch (...) {
                    }
                }
            } guard{package};
            std::unique_ptr<uasset_edit_session> session = std::make_unique<uasset_edit_session>();
            session->target = package;
            session->staged = package->package;
            ValueResult<libuasset::WriteResult> baseline =
                libuasset::serialize_package(package->package, libuasset::WriteOptions{});
            if (!baseline) {
                return from_error(error, baseline.error());
            }
            session->baseline_bytes = std::move(baseline->bytes);
            session->registered = true;
            guard.active = false;
            *out_session = session.release();
            return UASSET_OK;
        });
}

void uasset_edit_session_release(uasset_edit_session* session) {
    if (session == nullptr) {
        return;
    }
    try {
        if (session->busy) {
            // Released from inside a callback: defer deletion until the active
            // entry point returns and never touch the session again there.
            session->release_pending = true;
            session->open = false;
            return;
        }
        unregister_session(session);
        delete session;
    } catch (...) {
    }
}

void uasset_edit_session_rollback(uasset_edit_session* session) {
    if (session == nullptr || !session->open || session->busy) {
        return;
    }
    unregister_session(session);
    session->open = false;
    session->target = nullptr;
}

uasset_status uasset_edit_session_commit(uasset_edit_session* session,
                                         const uasset_write_options* options, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected edit session commit failure", [&]() -> uasset_status {
            const uasset_status open = check_open(session, error);
            if (open != UASSET_OK) {
                return open;
            }
            SessionBusyGuard busy(session);
            if (!session->open) {
                return unsupported(error, "Edit session is closed or otherwise unavailable");
            }
            libuasset::WriteOptions write_options;
            const char* option_error = nullptr;
            if (!parse_write_options(options, write_options, &option_error)) {
                return invalid(error, option_error != nullptr ? option_error
                                                              : "Invalid uasset_write_options");
            }
            uasset_package* target = session->target;
            if (target == nullptr) {
                return unsupported(error, "Edit session target package is unavailable");
            }
            ValueResult<libuasset::WriteResult> current =
                libuasset::serialize_package(target->package, libuasset::WriteOptions{});
            if (!current) {
                return preservation(
                    error, "Live package could not be serialized while the session was open");
            }
            if (current->bytes != session->baseline_bytes) {
                return preservation(error, "Live package changed while the edit session was open");
            }
            Package target_copy = session->staged;
            PackageTransaction local(target_copy);
            ValueResult<libuasset::WriteResult> written = local.commit(write_options);
            if (!written) {
                return from_error(error, written.error());
            }
            Package committed = target_copy;
            if (target->package.loaded_from_source) {
                libuasset::OpenOptions reopen_options;
                reopen_options.source_name = "<edit-session>";
                // Preserve the original package validation policy and limits so
                // an invalid strict result fails commit rather than silently
                // downgrading to a lenient handle.
                reopen_options.limits = target->package.limits;
                reopen_options.validation_mode = target->package.validation_mode;
                ValueResult<Package> baseline =
                    libuasset::load_package_from_memory(written->bytes, reopen_options);
                if (!baseline) {
                    return from_error(error, baseline.error());
                }
                committed = std::move(*baseline);
            }
            std::swap(target->package, committed);
            target->edit_owner.reset();
            session->open = false;
            unregister_session(session);
            session->target = nullptr;
            return UASSET_OK;
        });
}

uasset_status uasset_edit_session_apply_property(uasset_edit_session* session,
                                                 const char* export_path,
                                                 const uasset_edit_property_request* request,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected property edit failure", [&]() -> uasset_status {
            const uasset_status open = check_open(session, error);
            if (open != UASSET_OK) {
                return open;
            }
            SessionBusyGuard busy(session);
            if (!session->open) {
                return unsupported(error, "Edit session is closed or otherwise unavailable");
            }
            if (export_path == nullptr || export_path[0] == '\0' || request == nullptr) {
                return invalid(error, "Export path and property request must be non-NULL");
            }
            libuasset::PropertyMutation mutation;
            const uasset_status translated = translate_simple_request(*request, mutation, error);
            if (translated != UASSET_OK) {
                return translated;
            }
            Package next = session->staged;
            ValueResult<std::optional<std::uint32_t>> export_index =
                libuasset::find_export_index_by_path(next, export_path);
            if (!export_index) {
                return from_error(error, export_index.error());
            }
            if (!export_index->has_value()) {
                return invalid(error, "Export path was not found in the staged package");
            }
            libuasset::c_api_detail::SimpleEnumResolverState enum_state;
            std::vector<std::string> entries;
            collect_enum_entries(mutation.value, 0U, entries);
            if (!entries.empty() && request->enum_resolver != nullptr) {
                libuasset::c_api_detail::attach_simple_enum_resolver(
                    enum_state, request->enum_resolver, request->enum_user_data, std::move(entries),
                    mutation.enum_resolver);
            }
            const std::uint64_t digest =
                libuasset::property_mutation_detail::mutation_context_digest(mutation);
            ValueResult<libuasset::ObjectPropertySnapshot> snapshot =
                libuasset::read_object_property_snapshot(next, **export_index, digest);
            if (!snapshot) {
                return from_error(error, snapshot.error());
            }
            const Status applied = libuasset::mutate_object_property(next, *snapshot, mutation);
            if (!applied) {
                return from_status(error, applied);
            }
            std::swap(session->staged, next);
            return UASSET_OK;
        });
}

uasset_status uasset_edit_session_apply_object(uasset_edit_session* session,
                                               const uasset_edit_object_request* request,
                                               uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected object authoring failure", [&]() -> uasset_status {
            const uasset_status open = check_open(session, error);
            if (open != UASSET_OK) {
                return open;
            }
            SessionBusyGuard busy(session);
            if (!session->open) {
                return unsupported(error, "Edit session is closed or otherwise unavailable");
            }
            if (request == nullptr) {
                return invalid(error, "Object request must be non-NULL");
            }
            if (request->struct_size != 0U && request->struct_size < sizeof(*request)) {
                return invalid(error, "uasset_edit_object_request.struct_size is too small");
            }
            if (request->reserved != 0U || request->reserved2[0] != 0U ||
                request->reserved2[1] != 0U || request->reserved2[2] != 0U) {
                return invalid(error, "uasset_edit_object_request reserved fields must be zero");
            }
            Package next = session->staged;
            PackageTransaction local(next);
            const uasset_status applied = apply_object_operation(local, *request, error);
            if (applied != UASSET_OK) {
                return applied;
            }
            Package candidate = local.candidate();
            std::swap(session->staged, candidate);
            return UASSET_OK;
        });
}

} // extern "C"
