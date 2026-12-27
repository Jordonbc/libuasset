// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/schema/external_schema.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "core/blake3.h"
#include "package/package.h"
#include "package/package_util.h"
#include "schema/external_schema_context.h"

namespace {

constexpr const char* GSection = "external-schema-context";
constexpr std::uint32_t GDefaultMaxPackages = 1024U;

/** Builds and maps a structured context error with no partial output. */
uasset_status set_context_error(uasset_error* error, libuasset::ErrorCategory category,
                                std::string message, std::string path = {},
                                std::string limit = {}) {
    libuasset::Error source;
    source.category = category;
    source.message = std::move(message);
    source.section = GSection;
    source.path = std::move(path);
    source.limit = std::move(limit);
    source.no_output = true;
    return libuasset::c_api_detail::set_error(error, source);
}

/** Fills internal budgets from validated public limits or defaults. */
void apply_limits(const uasset_external_schema_context_limits* limits,
                  uasset_external_schema_context& context) {
    if (limits != nullptr && limits->struct_size == 0U) {
        limits = nullptr;
    }
    const std::uint32_t max_packages = limits != nullptr && limits->max_packages != 0U
                                           ? limits->max_packages
                                           : GDefaultMaxPackages;
    const std::uint32_t max_schema_nodes =
        limits != nullptr && limits->max_schema_nodes != 0U
            ? limits->max_schema_nodes
            : static_cast<std::uint32_t>(libuasset::GDefaultSchemaNodeBudget);
    const std::uint32_t max_nesting_depth =
        limits != nullptr && limits->max_nesting_depth != 0U
            ? limits->max_nesting_depth
            : static_cast<std::uint32_t>(libuasset::GDefaultSchemaDepthBudget);
    const std::uint32_t max_inheritance_depth =
        limits != nullptr && limits->max_inheritance_depth != 0U
            ? limits->max_inheritance_depth
            : static_cast<std::uint32_t>(libuasset::GDefaultSchemaDepthBudget);
    context.max_packages = max_packages;
    context.budgets.max_schema_nodes = max_schema_nodes;
    context.budgets.max_nesting_depth = max_nesting_depth;
    context.budgets.max_inheritance_depth = max_inheritance_depth;
}

/** Validates public context limits and returns the structured failure status on error. */
uasset_status validate_limits(const uasset_external_schema_context_limits* limits,
                              uasset_error* error) {
    if (limits == nullptr || limits->struct_size == 0U) {
        return UASSET_OK;
    }
    if (limits->struct_size < sizeof(uasset_external_schema_context_limits)) {
        return set_context_error(error, libuasset::ErrorCategory::invalid_argument,
                                 "uasset_external_schema_context_limits.struct_size is too small",
                                 "limits");
    }
    if (limits->reserved != 0U) {
        return set_context_error(error, libuasset::ErrorCategory::invalid_argument,
                                 "uasset_external_schema_context_limits.reserved must be zero",
                                 "limits");
    }
    return UASSET_OK;
}

/** BLAKE3 digest of all schema-resolution inputs for one cache lookup. */
using InputDigest = std::array<std::uint8_t, 32>;

/** Appends one byte to a canonical fingerprint stream. */
void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

/** Appends one boolean as a byte to a canonical fingerprint stream. */
void append_bool(std::vector<std::uint8_t>& out, bool value) {
    append_u8(out, value ? 1U : 0U);
}

/** Appends one little-endian 32-bit value. */
void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

/** Appends one signed 32-bit value. */
void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

/** Appends one little-endian 64-bit value. */
void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

/** Appends one signed 64-bit value. */
void append_i64(std::vector<std::uint8_t>& out, std::int64_t value) {
    append_u64(out, static_cast<std::uint64_t>(value));
}

/** Appends length-prefixed raw text bytes. */
void append_string(std::vector<std::uint8_t>& out, std::string_view text) {
    append_u64(out, text.size());
    out.insert(out.end(), text.begin(), text.end());
}

/** Appends length-prefixed raw bytes. */
void append_bytes(std::vector<std::uint8_t>& out, std::span<const std::uint8_t> bytes) {
    append_u64(out, bytes.size());
    out.insert(out.end(), bytes.begin(), bytes.end());
}

/** Appends an FString preserving its stored representation. */
void append_fstring(std::vector<std::uint8_t>& out, const libuasset::FString& text) {
    append_bool(out, text.is_wide());
    append_bool(out, text.encoded_as_zero_length);
    if (text.is_wide()) {
        append_u64(out, text.utf16.size());
        for (const char16_t unit : text.utf16) {
            append_u32(out, static_cast<std::uint32_t>(unit));
        }
        return;
    }
    append_string(out, text.ansi);
}

/** Appends a package FName reference pair. */
void append_name_ref(std::vector<std::uint8_t>& out, const libuasset::NameRef& reference) {
    append_i32(out, reference.index);
    append_i32(out, reference.number);
}

/** Appends all parsing limits that feed schema and payload decoding. */
void append_parse_limits(std::vector<std::uint8_t>& out, const libuasset::ParseLimits& limits) {
    append_u64(out, static_cast<std::uint64_t>(limits.max_string_characters));
    append_u64(out, static_cast<std::uint64_t>(limits.max_name_characters));
    append_u64(out, static_cast<std::uint64_t>(limits.max_type_tree_nodes));
    append_u64(out, static_cast<std::uint64_t>(limits.max_nesting_depth));
    append_u64(out, static_cast<std::uint64_t>(limits.max_container_elements));
    append_u64(out, static_cast<std::uint64_t>(limits.max_property_tags));
    append_u64(out, static_cast<std::uint64_t>(limits.max_section_entries));
    append_u64(out, limits.max_metadata_entries);
    append_u64(out, static_cast<std::uint64_t>(limits.max_value_nodes));
    append_u64(out, static_cast<std::uint64_t>(limits.max_value_depth));
}

/** Appends package file versions consumed by schema decoding. */
void append_versions(std::vector<std::uint8_t>& out,
                     const libuasset::PackageFileVersion& versions) {
    append_i32(out, versions.legacy_file_version);
    append_i32(out, versions.legacy_ue3_version);
    append_i32(out, versions.ue4);
    append_i32(out, versions.ue5);
    append_i32(out, versions.licensee);
    append_bool(out, versions.legacy_ue3_field_present);
    append_bool(out, versions.ue5_field_present);
}

/** Appends custom version entries consumed by schema decoding. */
void append_custom_versions(std::vector<std::uint8_t>& out,
                            const libuasset::CustomVersionContainer& versions) {
    append_u64(out, versions.entries().size());
    for (const libuasset::CustomVersionEntry& entry : versions.entries()) {
        append_u32(out, entry.key.a);
        append_u32(out, entry.key.b);
        append_u32(out, entry.key.c);
        append_u32(out, entry.key.d);
        append_i32(out, entry.version);
        append_bool(out, entry.has_friendly_name);
        append_fstring(out, entry.friendly_name);
    }
}

/** Appends summary fields used by package and schema resolution. */
void append_summary_state(std::vector<std::uint8_t>& out,
                          const libuasset::PackageSummary& summary) {
    append_bool(out, summary.byte_swapped);
    append_versions(out, summary.versions);
    append_custom_versions(out, summary.custom_versions);
    append_fstring(out, summary.package_name);
    append_u32(out, summary.package_flags);
}

/** Appends all package name-table entries. */
void append_name_table(std::vector<std::uint8_t>& out, const libuasset::NameTable& names) {
    append_u64(out, names.entries().size());
    for (const libuasset::NameEntry& entry : names.entries()) {
        append_fstring(out, entry.name);
        append_u32(out, entry.non_case_preserving_hash);
        append_u32(out, entry.case_preserving_hash);
        append_bool(out, entry.has_hashes);
    }
}

/** Appends all import-table entries. */
void append_import_table(std::vector<std::uint8_t>& out, const libuasset::ImportTable& imports) {
    append_u64(out, imports.entries().size());
    for (const libuasset::ImportEntry& entry : imports.entries()) {
        append_name_ref(out, entry.class_package);
        append_name_ref(out, entry.class_name);
        append_i32(out, entry.outer_index);
        append_name_ref(out, entry.object_name);
        append_name_ref(out, entry.package_name);
        append_bool(out, entry.has_package_name);
        append_bool(out, entry.import_optional);
    }
}

/** Appends all export-table entries. */
void append_export_table(std::vector<std::uint8_t>& out, const libuasset::ExportTable& exports) {
    append_u64(out, exports.entries().size());
    for (const libuasset::ExportEntry& entry : exports.entries()) {
        append_i32(out, entry.class_index);
        append_i32(out, entry.super_index);
        append_i32(out, entry.template_index);
        append_i32(out, entry.outer_index);
        append_name_ref(out, entry.object_name);
        append_u32(out, entry.object_flags);
        append_i64(out, entry.serial_size);
        append_i64(out, entry.serial_offset);
        append_bool(out, entry.forced_export);
        append_bool(out, entry.not_for_client);
        append_bool(out, entry.not_for_server);
        append_bool(out, entry.has_package_guid);
        append_u32(out, entry.package_guid.a);
        append_u32(out, entry.package_guid.b);
        append_u32(out, entry.package_guid.c);
        append_u32(out, entry.package_guid.d);
        append_bool(out, entry.is_inherited_instance);
        append_u32(out, entry.package_flags);
        append_bool(out, entry.not_always_loaded_for_editor_game);
        append_bool(out, entry.is_asset);
        append_bool(out, entry.generate_public_hash);
        append_i32(out, entry.first_export_dependency);
        append_i32(out, entry.serialization_before_serialization_dependencies);
        append_i32(out, entry.create_before_serialization_dependencies);
        append_i32(out, entry.serialization_before_create_dependencies);
        append_i32(out, entry.create_before_create_dependencies);
        append_bool(out, entry.has_script_offsets);
        append_i64(out, entry.script_serialization_start_offset);
        append_i64(out, entry.script_serialization_end_offset);
    }
}

/** Appends every export payload visible through Package::get_export_payload. */
void append_export_payloads(std::vector<std::uint8_t>& out, const libuasset::Package& package) {
    append_u64(out, package.exports.entries().size());
    for (std::uint32_t index = 0U; index < package.exports.entries().size(); ++index) {
        std::span<const std::uint8_t> payload;
        const bool available = package.get_export_payload(index, payload);
        append_bool(out, available);
        if (available) {
            append_bytes(out, payload);
        }
    }
}

/** Appends the complete semantic package state relevant to schema resolution. */
void append_package_state(std::vector<std::uint8_t>& out, const libuasset::Package& package) {
    append_bool(out, package.byte_swapped);
    append_parse_limits(out, package.limits);
    append_summary_state(out, package.summary);
    append_name_table(out, package.names);
    append_import_table(out, package.imports);
    append_export_table(out, package.exports);
    append_export_payloads(out, package);
}

/** Computes the digest covering the root package, registrations and budgets. */
InputDigest compute_input_digest(const uasset_external_schema_context& context,
                                 const libuasset::Package& package) {
    std::vector<std::uint8_t> canonical;
    append_package_state(canonical, package);
    append_u64(canonical, static_cast<std::uint64_t>(context.budgets.max_schema_nodes));
    append_u64(canonical, static_cast<std::uint64_t>(context.budgets.max_nesting_depth));
    append_u64(canonical, static_cast<std::uint64_t>(context.budgets.max_inheritance_depth));
    append_u64(canonical, context.registrations.size());
    for (const ExternalSchemaRegistration& registration : context.registrations) {
        append_u64(canonical, registration.view.id);
        append_string(canonical, registration.view.path);
        if (registration.view.package != nullptr) {
            append_u8(canonical, 1U);
            append_package_state(canonical, *registration.view.package);
        } else {
            append_u8(canonical, 0U);
        }
    }
    return libuasset::blake3_32(canonical);
}

/** Builds the cache key for one root resolution request. */
ExternalSchemaResolutionCacheKey make_cache_key(const libuasset::Package& package,
                                                std::int32_t reference) {
    ExternalSchemaResolutionCacheKey key;
    key.package = &package;
    key.reference = reference;
    key.export_count = package.exports.entries().size();
    key.import_count = package.imports.entries().size();
    key.name_count = package.names.size();
    if (!package.summary.package_name.is_semantically_empty()) {
        key.package_name = package.summary.package_name.to_utf8();
    }
    return key;
}

} // namespace

namespace libuasset::external_schema_detail {

ContextSchemaEnvironment::ContextSchemaEnvironment(
    const uasset_external_schema_context& context) noexcept
    : context_(context) {}

const RegisteredSchemaPackage*
ContextSchemaEnvironment::find_schema_package(std::string_view package_path) const {
    return find_registered_schema_package(context_, package_path);
}

const SchemaResolutionBudgets&
ContextSchemaEnvironment::schema_resolution_budgets() const noexcept {
    return context_.budgets;
}

const RegisteredSchemaPackage*
find_registered_schema_package(const uasset_external_schema_context& context,
                               std::string_view package_path) {
    for (const ExternalSchemaRegistration& registration : context.registrations) {
        if (object_paths_equal(registration.view.path, package_path)) {
            return &registration.view;
        }
    }
    return nullptr;
}

const SchemaResolutionBudgets&
context_schema_budgets(const uasset_external_schema_context& context) {
    return context.budgets;
}

std::shared_ptr<const StructSchemaResolution>
resolve_or_cache(uasset_external_schema_context& context, const Package& package,
                 std::int32_t reference) {
    const ExternalSchemaResolutionCacheKey key = make_cache_key(package, reference);
    const InputDigest digest = compute_input_digest(context, package);
    const std::map<ExternalSchemaResolutionCacheKey, ExternalSchemaResolutionCacheEntry>::iterator
        cached = context.cache.find(key);
    if (cached != context.cache.end() && cached->second.input_digest == digest) {
        return cached->second.resolution;
    }
    for (std::map<ExternalSchemaResolutionCacheKey, ExternalSchemaResolutionCacheEntry>::iterator
             it = context.cache.begin();
         it != context.cache.end();) {
        if (it->first.package == &package && it->first.reference == reference) {
            it = context.cache.erase(it);
        } else {
            ++it;
        }
    }
    const ContextSchemaEnvironment environment(context);
    StructSchemaResolution resolution =
        resolve_script_struct_schema(package, reference, &environment);
    std::shared_ptr<const StructSchemaResolution> stored =
        std::make_shared<StructSchemaResolution>(std::move(resolution));
    ExternalSchemaResolutionCacheEntry entry;
    entry.input_digest = digest;
    entry.resolution = stored;
    context.cache.emplace(key, std::move(entry));
    return stored;
}

} // namespace libuasset::external_schema_detail

uasset_status
uasset_external_schema_context_create(const uasset_external_schema_context_limits* limits,
                                      uasset_external_schema_context** out, uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected external schema context create failure",
        [&]() -> uasset_status {
            if (out == nullptr) {
                return set_context_error(error, libuasset::ErrorCategory::invalid_argument,
                                         "External schema context output is required");
            }
            const uasset_status limits_status = validate_limits(limits, error);
            if (limits_status != UASSET_OK) {
                return limits_status;
            }
            std::unique_ptr<uasset_external_schema_context> context =
                std::make_unique<uasset_external_schema_context>();
            apply_limits(limits, *context);
            *out = context.release();
            return UASSET_OK;
        });
}

void uasset_external_schema_context_release(uasset_external_schema_context* context) {
    delete context;
}

uasset_status uasset_external_schema_context_add_package(uasset_external_schema_context* context,
                                                         const char* package_path,
                                                         const uasset_package* package,
                                                         uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected external schema context add failure", [&]() -> uasset_status {
            if (context == nullptr || package_path == nullptr || package_path[0] == '\0' ||
                package == nullptr) {
                return set_context_error(
                    error, libuasset::ErrorCategory::invalid_argument,
                    "Context, non-empty package path and package are required");
            }
            for (const ExternalSchemaRegistration& existing : context->registrations) {
                if (!libuasset::object_paths_equal(existing.view.path, package_path)) {
                    continue;
                }
                if (existing.handle == package) {
                    return UASSET_OK;
                }
                return set_context_error(
                    error, libuasset::ErrorCategory::invalid_argument,
                    "Package path is already registered with a different package handle",
                    package_path);
            }
            if (context->registrations.size() >= context->max_packages) {
                return set_context_error(error, libuasset::ErrorCategory::schema_unresolved,
                                         "External schema registry package budget exceeded",
                                         package_path, std::to_string(context->max_packages));
            }
            ExternalSchemaRegistration registration;
            registration.view.id = context->next_package_id++;
            registration.view.package = &package->package;
            registration.view.path = package_path;
            registration.view.handle = package;
            registration.handle = package;
            context->registrations.push_back(std::move(registration));
            context->cache.clear();
            return UASSET_OK;
        });
}

uasset_status uasset_external_schema_context_remove_package(uasset_external_schema_context* context,
                                                            const char* package_path,
                                                            uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected external schema context remove failure",
        [&]() -> uasset_status {
            if (context == nullptr || package_path == nullptr || package_path[0] == '\0') {
                return set_context_error(error, libuasset::ErrorCategory::invalid_argument,
                                         "Context and non-empty package path are required");
            }
            for (std::vector<ExternalSchemaRegistration>::iterator it =
                     context->registrations.begin();
                 it != context->registrations.end(); ++it) {
                if (libuasset::object_paths_equal(it->view.path, package_path)) {
                    context->registrations.erase(it);
                    context->cache.clear();
                    return UASSET_OK;
                }
            }
            return set_context_error(error, libuasset::ErrorCategory::invalid_argument,
                                     "Package path is not registered", package_path);
        });
}

uasset_status uasset_external_schema_context_clear(uasset_external_schema_context* context,
                                                   uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected external schema context clear failure",
        [&]() -> uasset_status {
            if (context == nullptr) {
                return set_context_error(error, libuasset::ErrorCategory::invalid_argument,
                                         "Context is required");
            }
            context->registrations.clear();
            context->cache.clear();
            return UASSET_OK;
        });
}

uint32_t
uasset_external_schema_context_package_count(const uasset_external_schema_context* context) {
    if (context == nullptr || context->registrations.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<std::uint32_t>(context->registrations.size());
}
