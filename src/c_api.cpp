#include "libuasset/libuasset.h"

#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#endif

#include "blake3.h"
#include "package.h"
#include "package_writer.h"
#include <libuasset/version.h>

struct lu_package {
    libuasset::Package package;
};

namespace {

using libuasset::Error;
using libuasset::ErrorCategory;

void copy_c_string(char* destination, std::size_t capacity, std::string_view source) {
    if (destination == nullptr || capacity == 0) {
        return;
    }
    const std::size_t count = source.size() < capacity - 1 ? source.size() : capacity - 1;
    if (count > 0) {
        std::memcpy(destination, source.data(), count);
    }
    destination[count] = '\0';
}

lu_status status_from_category(ErrorCategory category) {
    switch (category) {
    case ErrorCategory::none:
        return LU_OK;
    case ErrorCategory::invalid_argument:
        return LU_ERROR_INVALID_ARGUMENT;
    case ErrorCategory::io_error:
        return LU_ERROR_IO;
    case ErrorCategory::unsupported_version:
        return LU_ERROR_UNSUPPORTED_VERSION;
    case ErrorCategory::unsupported_cooked:
        return LU_ERROR_UNSUPPORTED_COOKED;
    case ErrorCategory::unsupported_segment:
        return LU_ERROR_UNSUPPORTED_SEGMENT;
    case ErrorCategory::unsupported_unversioned:
        return LU_ERROR_UNSUPPORTED_UNVERSIONED;
    case ErrorCategory::unsupported_container:
        return LU_ERROR_UNSUPPORTED_CONTAINER;
    case ErrorCategory::unsupported_text_format:
        return LU_ERROR_UNSUPPORTED_TEXT_FORMAT;
    case ErrorCategory::unsupported_compression:
        return LU_ERROR_UNSUPPORTED_COMPRESSION;
    case ErrorCategory::malformed_structure:
        return LU_ERROR_MALFORMED_STRUCTURE;
    case ErrorCategory::malformed_property:
        return LU_ERROR_MALFORMED_PROPERTY;
    case ErrorCategory::schema_unresolved:
        return LU_ERROR_SCHEMA_UNRESOLVED;
    case ErrorCategory::hash_mismatch:
        return LU_ERROR_HASH_MISMATCH;
    case ErrorCategory::preservation:
        return LU_ERROR_PRESERVATION;
    case ErrorCategory::unsupported_operation:
        return LU_ERROR_UNSUPPORTED_OPERATION;
    case ErrorCategory::internal_error:
        return LU_ERROR_INTERNAL;
    }
    return LU_ERROR_INTERNAL;
}

lu_status set_error(lu_error* error, const Error& source) {
    if (error == nullptr) {
        return status_from_category(source.category);
    }
    lu_error_clear(error);
    error->code = status_from_category(source.category);
    error->struct_size = static_cast<std::uint32_t>(sizeof(lu_error));
    copy_c_string(error->category, sizeof(error->category),
                  libuasset::error_category_name(source.category));
    copy_c_string(error->message, sizeof(error->message), source.message);
    copy_c_string(error->section, sizeof(error->section), source.section);
    error->offset = source.offset;
    error->has_offset = source.has_offset ? 1U : 0U;
    return error->code;
}

lu_status make_error_status(lu_error* error, lu_status status, ErrorCategory category,
                            std::string message, std::string section = {}) {
    Error source;
    source.category = category;
    source.message = std::move(message);
    source.section = std::move(section);
    const lu_status result = status;
    if (error != nullptr) {
        set_error(error, source);
        error->code = result;
        return result;
    }
    return result;
}

bool parse_open_options(const lu_open_options* options, libuasset::OpenOptions& out) {
    if (options == nullptr) {
        return true;
    }
    if (options->struct_size != 0 && options->struct_size < sizeof(lu_open_options)) {
        return false;
    }
    out.verify_saved_hash = options->verify_saved_hash != 0U;
    return true;
}

bool parse_write_options(const lu_write_options* options, libuasset::WriteOptions& out) {
    if (options == nullptr) {
        return true;
    }
    if (options->struct_size != 0 && options->struct_size < sizeof(lu_write_options)) {
        return false;
    }
    out.verify_after_write = options->verify_after_write != 0U;
    out.verify_saved_hash = options->verify_saved_hash != 0U;
    return true;
}

libuasset::ValueResult<std::filesystem::path> path_from_utf8(const char* path_utf8) {
    if (path_utf8 == nullptr || path_utf8[0] == '\0') {
        return std::unexpected(libuasset::make_error(ErrorCategory::invalid_argument,
                                                     "Path must be a non-empty UTF-8 string"));
    }
    const std::size_t length = std::strlen(path_utf8);
#if defined(_WIN32)
    const int wide_length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path_utf8,
                                                static_cast<int>(length), nullptr, 0);
    if (wide_length <= 0) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::invalid_argument, "Path is not valid UTF-8"));
    }
    std::wstring wide(static_cast<std::size_t>(wide_length), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path_utf8,
                            static_cast<int>(length), wide.data(), wide_length) <= 0) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::invalid_argument, "Path is not valid UTF-8"));
    }
    return std::filesystem::path(wide);
#else
    return std::filesystem::path(std::string(path_utf8, length));
#endif
}

lu_status make_lu_string(const std::string& text, lu_string* out, lu_error* error) {
    if (out == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument, "Output lu_string is NULL");
    }
    char* buffer = static_cast<char*>(std::malloc(text.size() + 1U));
    if (buffer == nullptr) {
        return make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                                 "Failed to allocate string result");
    }
    if (!text.empty()) {
        std::memcpy(buffer, text.data(), text.size());
    }
    buffer[text.size()] = '\0';
    out->data = buffer;
    out->length = text.size();
    return LU_OK;
}

std::string format_soft_object_path(const libuasset::Package& package,
                                    const libuasset::SoftObjectPath& path) {
    if (path.variant == libuasset::SoftObjectPath::Variant::legacy_fstring_only) {
        return path.legacy_full_path.to_utf8();
    }
    if (path.variant == libuasset::SoftObjectPath::Variant::legacy_fname_fstring) {
        libuasset::ValueResult<std::string> base =
            package.names.resolve_utf8(path.legacy_asset_path);
        std::string result = base ? *base : std::string();
        const std::string sub = path.legacy_sub_path.to_utf8();
        if (!sub.empty()) {
            result.push_back(':');
            result += sub;
        }
        return result;
    }
    const bool package_none = package.names.is_none(path.package_name);
    const bool asset_none = package.names.is_none(path.asset_name);
    if (package_none && asset_none && path.sub_path.bytes.empty()) {
        return {};
    }
    std::string result;
    if (!package_none) {
        libuasset::ValueResult<std::string> package_part =
            package.names.resolve_utf8(path.package_name);
        if (package_part) {
            result = *package_part;
        }
    }
    if (!asset_none) {
        libuasset::ValueResult<std::string> asset_part =
            package.names.resolve_utf8(path.asset_name);
        if (asset_part) {
            if (!result.empty()) {
                result.push_back('.');
            }
            result += *asset_part;
        }
    }
    if (!path.sub_path.bytes.empty()) {
        result.push_back(':');
        result += path.sub_path.bytes;
    }
    return result;
}

} // namespace

extern "C" {

const char* lu_project_name(void) { return "libuasset"; }

const char* lu_version_string(void) {
    static const std::string version_string(libuasset::version);
    return version_string.c_str();
}

const char* lu_status_name(lu_status status) {
    switch (status) {
    case LU_OK:
        return "ok";
    case LU_ERROR_INVALID_ARGUMENT:
        return "invalid-argument";
    case LU_ERROR_IO:
        return "io-error";
    case LU_ERROR_UNSUPPORTED_VERSION:
        return "unsupported-version";
    case LU_ERROR_UNSUPPORTED_COOKED:
        return "unsupported-cooked";
    case LU_ERROR_UNSUPPORTED_SEGMENT:
        return "unsupported-segment";
    case LU_ERROR_UNSUPPORTED_UNVERSIONED:
        return "unsupported-unversioned";
    case LU_ERROR_UNSUPPORTED_CONTAINER:
        return "unsupported-container";
    case LU_ERROR_UNSUPPORTED_TEXT_FORMAT:
        return "unsupported-text-format";
    case LU_ERROR_UNSUPPORTED_COMPRESSION:
        return "unsupported-compression";
    case LU_ERROR_MALFORMED_STRUCTURE:
        return "malformed-structure";
    case LU_ERROR_MALFORMED_PROPERTY:
        return "malformed-property";
    case LU_ERROR_SCHEMA_UNRESOLVED:
        return "schema-unresolved";
    case LU_ERROR_HASH_MISMATCH:
        return "hash-mismatch";
    case LU_ERROR_PRESERVATION:
        return "preservation-error";
    case LU_ERROR_UNSUPPORTED_OPERATION:
        return "unsupported-operation";
    case LU_ERROR_INTERNAL:
        return "internal-error";
    }
    return "internal-error";
}

void lu_error_clear(lu_error* error) {
    if (error == nullptr) {
        return;
    }
    std::memset(error, 0, sizeof(*error));
    error->struct_size = static_cast<std::uint32_t>(sizeof(lu_error));
    error->code = LU_OK;
}

void lu_string_release(lu_string* string) {
    if (string == nullptr) {
        return;
    }
    std::free(string->data);
    string->data = nullptr;
    string->length = 0;
}

void lu_buffer_release(uint8_t* data) { std::free(data); }

void lu_open_options_init(lu_open_options* options) {
    if (options == nullptr) {
        return;
    }
    std::memset(options, 0, sizeof(*options));
    options->struct_size = static_cast<std::uint32_t>(sizeof(lu_open_options));
}

void lu_write_options_init(lu_write_options* options) {
    if (options == nullptr) {
        return;
    }
    std::memset(options, 0, sizeof(*options));
    options->struct_size = static_cast<std::uint32_t>(sizeof(lu_write_options));
    options->verify_after_write = 1U;
    options->verify_saved_hash = 1U;
}

lu_package* lu_package_open_file(const char* path_utf8, const lu_open_options* options,
                                 lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    libuasset::ValueResult<std::filesystem::path> path = path_from_utf8(path_utf8);
    if (!path) {
        set_error(error, path.error());
        return nullptr;
    }
    libuasset::OpenOptions open_options;
    if (!parse_open_options(options, open_options)) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "lu_open_options.struct_size is too small");
        return nullptr;
    }
    if (path_utf8 != nullptr) {
        open_options.source_name = path_utf8;
    }
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_file(*path, open_options);
    if (!loaded) {
        set_error(error, loaded.error());
        return nullptr;
    }
    try {
        lu_package* handle = new lu_package();
        handle->package = std::move(*loaded);
        return handle;
    } catch (const std::bad_alloc&) {
        make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                          "Failed to allocate package handle");
        return nullptr;
    }
}

lu_package* lu_package_open_memory(const uint8_t* data, size_t size,
                                   const lu_open_options* options, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (data == nullptr && size != 0) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "Memory buffer is NULL with nonzero size");
        return nullptr;
    }
    libuasset::OpenOptions open_options;
    if (!parse_open_options(options, open_options)) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "lu_open_options.struct_size is too small");
        return nullptr;
    }
    if (open_options.source_name.empty()) {
        open_options.source_name = "<memory>";
    }
    std::span<const std::uint8_t> bytes;
    if (size != 0) {
        bytes = std::span<const std::uint8_t>(data, size);
    }
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(bytes, open_options);
    if (!loaded) {
        set_error(error, loaded.error());
        return nullptr;
    }
    try {
        lu_package* handle = new lu_package();
        handle->package = std::move(*loaded);
        return handle;
    } catch (const std::bad_alloc&) {
        make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                          "Failed to allocate package handle");
        return nullptr;
    }
}

lu_package* lu_package_create(lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    if (!created) {
        set_error(error, created.error());
        return nullptr;
    }
    try {
        lu_package* handle = new lu_package();
        handle->package = std::move(*created);
        return handle;
    } catch (const std::bad_alloc&) {
        make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                          "Failed to allocate package handle");
        return nullptr;
    }
}

void lu_package_release(lu_package* package) { delete package; }

lu_status lu_package_get_info(lu_package* package, lu_package_info* out_info, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output info must be non-NULL");
    }
    std::memset(out_info, 0, sizeof(*out_info));
    const libuasset::Package& p = package->package;
    out_info->struct_size = static_cast<std::uint32_t>(sizeof(lu_package_info));
    out_info->package_flags = p.summary.package_flags;
    out_info->effective_package_flags = p.summary.effective_package_flags();
    out_info->legacy_file_version = p.summary.versions.legacy_file_version;
    out_info->legacy_ue3_version = p.summary.versions.legacy_ue3_version;
    out_info->file_version_ue4 = p.summary.versions.ue4;
    out_info->file_version_ue5 = p.summary.versions.ue5;
    out_info->file_version_licensee = p.summary.versions.licensee;
    out_info->custom_version_count =
        static_cast<std::uint32_t>(p.summary.custom_versions.size());
    out_info->name_count = static_cast<std::uint32_t>(p.names.entries().size());
    out_info->import_count = static_cast<std::uint32_t>(p.imports.entries().size());
    out_info->export_count = static_cast<std::uint32_t>(p.exports.entries().size());
    out_info->depends_export_count =
        static_cast<std::uint32_t>(p.depends_map.export_dependencies.size());
    out_info->soft_package_reference_count =
        static_cast<std::uint32_t>(p.soft_package_references.references.size());
    out_info->soft_object_path_count =
        static_cast<std::uint32_t>(p.soft_object_paths.entries.size());
    out_info->total_header_size = p.summary.total_header_size;
    out_info->bulk_data_start_offset = p.summary.bulk_data_start_offset;
    out_info->payload_toc_offset = p.summary.payload_toc_offset;
    out_info->data_resource_offset = p.summary.data_resource_offset;
    out_info->has_saved_hash = p.summary.has_saved_hash ? 1U : 0U;
    out_info->saved_hash_verified = p.saved_hash_verified ? 1U : 0U;
    std::memcpy(out_info->saved_hash, p.summary.saved_hash.data(), 20);
    out_info->has_trailer = p.has_trailer ? 1U : 0U;
    out_info->byte_swapped = p.byte_swapped ? 1U : 0U;
    out_info->diagnostic_count = static_cast<std::uint32_t>(p.diagnostics.items().size());
    return LU_OK;
}

uint32_t lu_package_name_count(lu_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.names.entries().size());
}

uint32_t lu_package_import_count(lu_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.imports.entries().size());
}

uint32_t lu_package_export_count(lu_package* package) {
    return package == nullptr ? 0U
                              : static_cast<uint32_t>(package->package.exports.entries().size());
}

lu_status lu_package_get_name(lu_package* package, uint32_t name_index, lu_string* out_string,
                              lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_string == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output string must be non-NULL");
    }
    const libuasset::NameEntry* entry =
        package->package.names.get(static_cast<std::int32_t>(name_index));
    if (entry == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Name index is out of range");
    }
    const lu_status status = make_lu_string(entry->name.to_utf8(), out_string, error);
    return status;
}

lu_status lu_package_resolve_name(lu_package* package, lu_name_ref name, lu_string* out_string,
                                  lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_string == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output string must be non-NULL");
    }
    libuasset::NameRef reference;
    reference.index = name.index;
    reference.number = name.number;
    libuasset::ValueResult<std::string> resolved =
        libuasset::resolve_name_ref(package->package, reference);
    if (!resolved) {
        set_error(error, resolved.error());
        return status_from_category(resolved.error().category);
    }
    return make_lu_string(*resolved, out_string, error);
}

lu_status lu_package_get_import(lu_package* package, uint32_t import_index,
                                lu_import_info* out_info, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output info must be non-NULL");
    }
    if (import_index >= package->package.imports.entries().size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument, "Import index is out of range");
    }
    const libuasset::ImportEntry& entry = package->package.imports.entries()[import_index];
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->class_package = lu_name_ref{entry.class_package.index, entry.class_package.number};
    out_info->class_name = lu_name_ref{entry.class_name.index, entry.class_name.number};
    out_info->outer_index = entry.outer_index;
    out_info->object_name = lu_name_ref{entry.object_name.index, entry.object_name.number};
    out_info->package_name = lu_name_ref{entry.package_name.index, entry.package_name.number};
    out_info->has_package_name = entry.has_package_name ? 1U : 0U;
    out_info->import_optional = entry.import_optional ? 1U : 0U;
    return LU_OK;
}

lu_status lu_package_get_export(lu_package* package, uint32_t export_index,
                                lu_export_info* out_info, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output info must be non-NULL");
    }
    if (export_index >= package->package.exports.entries().size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument, "Export index is out of range");
    }
    const libuasset::ExportEntry& entry = package->package.exports.entries()[export_index];
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->class_index = entry.class_index;
    out_info->super_index = entry.super_index;
    out_info->template_index = entry.template_index;
    out_info->outer_index = entry.outer_index;
    out_info->object_name = lu_name_ref{entry.object_name.index, entry.object_name.number};
    out_info->object_flags = entry.object_flags;
    out_info->serial_size = entry.serial_size;
    out_info->serial_offset = entry.serial_offset;
    out_info->forced_export = entry.forced_export ? 1U : 0U;
    out_info->not_for_client = entry.not_for_client ? 1U : 0U;
    out_info->not_for_server = entry.not_for_server ? 1U : 0U;
    out_info->is_inherited_instance = entry.is_inherited_instance ? 1U : 0U;
    out_info->not_always_loaded_for_editor_game =
        entry.not_always_loaded_for_editor_game ? 1U : 0U;
    out_info->is_asset = entry.is_asset ? 1U : 0U;
    out_info->generate_public_hash = entry.generate_public_hash ? 1U : 0U;
    out_info->has_script_offsets = entry.has_script_offsets ? 1U : 0U;
    out_info->package_flags = entry.package_flags;
    out_info->first_export_dependency = entry.first_export_dependency;
    out_info->serialization_before_serialization_dependencies =
        entry.serialization_before_serialization_dependencies;
    out_info->create_before_serialization_dependencies =
        entry.create_before_serialization_dependencies;
    out_info->serialization_before_create_dependencies =
        entry.serialization_before_create_dependencies;
    out_info->create_before_create_dependencies = entry.create_before_create_dependencies;
    out_info->script_serialization_start_offset = entry.script_serialization_start_offset;
    out_info->script_serialization_end_offset = entry.script_serialization_end_offset;
    return LU_OK;
}

lu_status lu_package_get_export_payload(lu_package* package, uint32_t export_index,
                                        const uint8_t** out_data, size_t* out_size,
                                        lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_data == nullptr || out_size == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output pointers must be non-NULL");
    }
    std::span<const std::uint8_t> payload;
    if (!package->package.get_export_payload(export_index, payload)) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Export index is out of range or payload unavailable");
    }
    *out_data = payload.data();
    *out_size = payload.size();
    return LU_OK;
}

lu_status lu_package_classify_reference(lu_package* package, int32_t package_index,
                                        lu_reference_kind* out_kind,
                                        int32_t* out_resolved_index, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_kind == nullptr || out_resolved_index == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output pointers must be non-NULL");
    }
    const libuasset::PackageIndexClassification classification =
        libuasset::classify_package_index(
            package_index,
            static_cast<std::int32_t>(package->package.exports.entries().size()),
            static_cast<std::int32_t>(package->package.imports.entries().size()));
    *out_resolved_index = classification.resolved_index;
    switch (classification.kind) {
    case libuasset::PackageIndexKind::null_reference:
        *out_kind = LU_REFERENCE_NULL;
        break;
    case libuasset::PackageIndexKind::local_export:
        *out_kind = LU_REFERENCE_EXPORT;
        break;
    case libuasset::PackageIndexKind::imported_reference:
        *out_kind = LU_REFERENCE_IMPORT;
        break;
    case libuasset::PackageIndexKind::invalid:
        *out_kind = LU_REFERENCE_INVALID;
        break;
    }
    return LU_OK;
}

lu_status lu_package_resolve_reference(lu_package* package, int32_t package_index,
                                       lu_string* out_path, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_path == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output string must be non-NULL");
    }
    libuasset::ValueResult<std::string> path =
        libuasset::resolve_object_path(package->package, package_index);
    if (!path) {
        set_error(error, path.error());
        return status_from_category(path.error().category);
    }
    return make_lu_string(*path, out_path, error);
}

uint32_t lu_package_depends_export_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.depends_map.export_dependencies.size());
}

uint32_t lu_package_depends_count(lu_package* package, uint32_t export_index, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "Package must be non-NULL");
        return 0;
    }
    if (export_index >= package->package.depends_map.export_dependencies.size()) {
        make_error_status(error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                          "Export dependency index is out of range");
        return 0;
    }
    return static_cast<uint32_t>(
        package->package.depends_map.export_dependencies[export_index].size());
}

lu_status lu_package_get_depends(lu_package* package, uint32_t export_index,
                                 uint32_t dependency_index, int32_t* out_package_index,
                                 lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_package_index == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output pointer must be non-NULL");
    }
    if (export_index >= package->package.depends_map.export_dependencies.size() ||
        dependency_index >=
            package->package.depends_map.export_dependencies[export_index].size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Dependency index is out of range");
    }
    *out_package_index =
        package->package.depends_map.export_dependencies[export_index][dependency_index];
    return LU_OK;
}

uint32_t lu_package_soft_package_reference_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.soft_package_references.references.size());
}

lu_status lu_package_get_soft_package_reference(lu_package* package, uint32_t index,
                                                lu_name_ref* out_name, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_name == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output name must be non-NULL");
    }
    if (index >= package->package.soft_package_references.references.size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Soft package reference index is out of range");
    }
    const libuasset::NameRef reference =
        package->package.soft_package_references.references[index];
    *out_name = lu_name_ref{reference.index, reference.number};
    return LU_OK;
}

uint32_t lu_package_soft_object_path_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.soft_object_paths.entries.size());
}

lu_status lu_package_get_soft_object_path(lu_package* package, uint32_t index,
                                          lu_string* out_path, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_path == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output string must be non-NULL");
    }
    if (index >= package->package.soft_object_paths.entries.size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Soft object path index is out of range");
    }
    const std::string path = format_soft_object_path(
        package->package, package->package.soft_object_paths.entries[index]);
    return make_lu_string(path, out_path, error);
}

uint32_t lu_package_diagnostic_count(lu_package* package) {
    return package == nullptr
               ? 0U
               : static_cast<uint32_t>(package->package.diagnostics.items().size());
}

lu_status lu_package_get_diagnostic(lu_package* package, uint32_t index,
                                    lu_severity* out_severity, lu_string* out_message,
                                    lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_severity == nullptr || out_message == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output pointers must be non-NULL");
    }
    if (index >= package->package.diagnostics.items().size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Diagnostic index is out of range");
    }
    const libuasset::Diagnostic& diagnostic = package->package.diagnostics.items()[index];
    if (diagnostic.severity == libuasset::Severity::info) {
        *out_severity = LU_SEVERITY_INFO;
    } else if (diagnostic.severity == libuasset::Severity::warning) {
        *out_severity = LU_SEVERITY_WARNING;
    } else {
        *out_severity = LU_SEVERITY_ERROR;
    }
    return make_lu_string(diagnostic.message, out_message, error);
}

lu_status lu_package_validate(lu_package* package, uint8_t verify_saved_hash, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument, "Package must be non-NULL");
    }
    if (verify_saved_hash == 0U || !package->package.loaded_from_source ||
        package->package.modified) {
        if (verify_saved_hash == 0U) {
            return LU_OK;
        }
        libuasset::WriteOptions options;
        options.verify_after_write = true;
        options.verify_saved_hash = true;
        libuasset::ValueResult<libuasset::WriteResult> serialized =
            libuasset::serialize_package(package->package, options);
        if (!serialized) {
            set_error(error, serialized.error());
            return status_from_category(serialized.error().category);
        }
        return LU_OK;
    }
    const libuasset::Package& p = package->package;
    if (!p.summary.has_saved_hash) {
        return LU_OK;
    }
    const std::uint64_t file_size = static_cast<std::uint64_t>(p.original_bytes.size());
    const std::uint64_t hash_end = p.summary.payload_toc_offset > 0
                                       ? static_cast<std::uint64_t>(p.summary.payload_toc_offset)
                                       : file_size;
    if (hash_end > file_size || p.summary.saved_hash_offset + 20U > hash_end) {
        return make_error_status(error, LU_ERROR_HASH_MISMATCH, ErrorCategory::hash_mismatch,
                                 "SavedHash coverage range is invalid");
    }
    const std::array<std::uint8_t, 20> computed = libuasset::blake3_20_with_zeroed_range(
        std::span<const std::uint8_t>(p.original_bytes.data(),
                                      static_cast<std::size_t>(hash_end)),
        static_cast<std::size_t>(p.summary.saved_hash_offset), 20U);
    if (computed != p.summary.saved_hash) {
        return make_error_status(error, LU_ERROR_HASH_MISMATCH, ErrorCategory::hash_mismatch,
                                 "SavedHash mismatch: recomputed Blake3 digest does not match "
                                 "stored value");
    }
    return LU_OK;
}

lu_status lu_package_set_export_payload(lu_package* package, uint32_t export_index,
                                        const uint8_t* data, size_t size,
                                        int64_t script_start, int64_t script_end,
                                        lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || (data == nullptr && size != 0)) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package must be non-NULL and data must match size");
    }
    std::span<const std::uint8_t> bytes;
    if (size != 0) {
        bytes = std::span<const std::uint8_t>(data, size);
    }
    const libuasset::Status status =
        package->package.set_export_payload(export_index, bytes, script_start, script_end);
    if (!status) {
        set_error(error, status.error());
        return status_from_category(status.error().category);
    }
    return LU_OK;
}

lu_status lu_package_set_package_flags(lu_package* package, uint32_t flags, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument, "Package must be non-NULL");
    }
    const libuasset::Status status = package->package.set_package_flags(flags);
    if (!status) {
        set_error(error, status.error());
        return status_from_category(status.error().category);
    }
    return LU_OK;
}

lu_status lu_package_add_name(lu_package* package, const char* utf8_name,
                              uint32_t* out_name_index, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || utf8_name == nullptr || out_name_index == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package, name and output index must be non-NULL");
    }
    std::uint32_t index = 0;
    const libuasset::Status status =
        package->package.add_name(utf8_name, index);
    if (!status) {
        set_error(error, status.error());
        return status_from_category(status.error().category);
    }
    *out_name_index = index;
    return LU_OK;
}

lu_status lu_package_add_import(lu_package* package, const lu_import_info* info,
                                uint32_t* out_import_index, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || info == nullptr || out_import_index == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package, import info and output index must be non-NULL");
    }
    libuasset::ImportEntry entry;
    entry.class_package.index = info->class_package.index;
    entry.class_package.number = info->class_package.number;
    entry.class_name.index = info->class_name.index;
    entry.class_name.number = info->class_name.number;
    entry.outer_index = info->outer_index;
    entry.object_name.index = info->object_name.index;
    entry.object_name.number = info->object_name.number;
    entry.package_name.index = info->package_name.index;
    entry.package_name.number = info->package_name.number;
    entry.has_package_name = info->has_package_name != 0U;
    entry.import_optional = info->import_optional != 0U;
    std::uint32_t index = 0;
    const libuasset::Status status = package->package.add_import(entry, index);
    if (!status) {
        set_error(error, status.error());
        return status_from_category(status.error().category);
    }
    *out_import_index = index;
    return LU_OK;
}

lu_status lu_package_add_export(lu_package* package, const lu_export_info* info,
                                const uint8_t* payload, size_t payload_size,
                                uint32_t* out_export_index, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || info == nullptr || out_export_index == nullptr ||
        (payload == nullptr && payload_size != 0)) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package, export info, payload and output index are invalid");
    }
    libuasset::ExportEntry entry;
    entry.class_index = info->class_index;
    entry.super_index = info->super_index;
    entry.template_index = info->template_index;
    entry.outer_index = info->outer_index;
    entry.object_name.index = info->object_name.index;
    entry.object_name.number = info->object_name.number;
    entry.object_flags = info->object_flags;
    entry.forced_export = info->forced_export != 0U;
    entry.not_for_client = info->not_for_client != 0U;
    entry.not_for_server = info->not_for_server != 0U;
    entry.is_inherited_instance = info->is_inherited_instance != 0U;
    entry.not_always_loaded_for_editor_game =
        info->not_always_loaded_for_editor_game != 0U;
    entry.is_asset = info->is_asset != 0U;
    entry.generate_public_hash = info->generate_public_hash != 0U;
    entry.package_flags = info->package_flags;
    entry.first_export_dependency = info->first_export_dependency;
    entry.serialization_before_serialization_dependencies =
        info->serialization_before_serialization_dependencies;
    entry.create_before_serialization_dependencies =
        info->create_before_serialization_dependencies;
    entry.serialization_before_create_dependencies =
        info->serialization_before_create_dependencies;
    entry.create_before_create_dependencies = info->create_before_create_dependencies;
    entry.has_script_offsets =
        package->package.summary.versions.ue5 >= libuasset::ue5_version::kScriptSerializationOffset;
    entry.script_serialization_start_offset = info->script_serialization_start_offset;
    entry.script_serialization_end_offset = info->script_serialization_end_offset;
    std::span<const std::uint8_t> bytes;
    if (payload_size != 0) {
        bytes = std::span<const std::uint8_t>(payload, payload_size);
    }
    std::uint32_t index = 0;
    const libuasset::Status status = package->package.add_export(entry, bytes, index);
    if (!status) {
        set_error(error, status.error());
        return status_from_category(status.error().category);
    }
    *out_export_index = index;
    return LU_OK;
}

lu_status lu_package_write_memory(lu_package* package, const lu_write_options* options,
                                  uint8_t** out_data, size_t* out_size, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_data == nullptr || out_size == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and output pointers must be non-NULL");
    }
    libuasset::WriteOptions write_options;
    if (!parse_write_options(options, write_options)) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "lu_write_options.struct_size is too small");
    }
    libuasset::ValueResult<libuasset::WriteResult> result =
        libuasset::serialize_package(package->package, write_options);
    if (!result) {
        set_error(error, result.error());
        return status_from_category(result.error().category);
    }
    const size_t size = result->bytes.size();
    uint8_t* buffer = static_cast<uint8_t*>(std::malloc(size == 0 ? 1 : size));
    if (buffer == nullptr) {
        return make_error_status(error, LU_ERROR_INTERNAL, ErrorCategory::internal_error,
                                 "Failed to allocate output buffer");
    }
    if (size != 0) {
        std::memcpy(buffer, result->bytes.data(), size);
    }
    *out_data = buffer;
    *out_size = size;
    return LU_OK;
}

lu_status lu_package_write_file(lu_package* package, const char* path_utf8,
                                const lu_write_options* options, lu_error* error) {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument, "Package must be non-NULL");
    }
    libuasset::ValueResult<std::filesystem::path> target_path = path_from_utf8(path_utf8);
    if (!target_path) {
        set_error(error, target_path.error());
        return status_from_category(target_path.error().category);
    }
    libuasset::WriteOptions write_options;
    if (!parse_write_options(options, write_options)) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "lu_write_options.struct_size is too small");
    }
    libuasset::ValueResult<libuasset::WriteResult> result =
        libuasset::serialize_package(package->package, write_options);
    if (!result) {
        set_error(error, result.error());
        return status_from_category(result.error().category);
    }
    std::filesystem::path temp_path = *target_path;
    temp_path += ".libuasset-tmp";
    {
        std::ofstream stream(temp_path, std::ios::binary | std::ios::trunc);
        if (!stream) {
            return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                     "Unable to create temporary output file");
        }
        if (!result->bytes.empty()) {
            stream.write(reinterpret_cast<const char*>(result->bytes.data()),
                         static_cast<std::streamsize>(result->bytes.size()));
        }
        stream.flush();
        if (!stream) {
            stream.close();
            std::error_code remove_error;
            std::filesystem::remove(temp_path, remove_error);
            return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                     "Failed while writing temporary output file");
        }
    }
#if defined(_WIN32)
    if (MoveFileExW(temp_path.c_str(), target_path->c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
        std::error_code remove_error;
        std::filesystem::remove(temp_path, remove_error);
        return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                 "Failed to atomically replace destination file");
    }
#else
    std::error_code rename_error;
    std::filesystem::rename(temp_path, *target_path, rename_error);
    if (rename_error) {
        std::error_code remove_error;
        std::filesystem::remove(temp_path, remove_error);
        return make_error_status(error, LU_ERROR_IO, ErrorCategory::io_error,
                                 "Failed to atomically replace destination file: " +
                                     rename_error.message());
    }
#endif
    return LU_OK;
}

} // extern "C"
