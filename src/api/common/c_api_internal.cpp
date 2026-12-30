// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"
#include "property/fstring_value_internal.h"
#include <libuasset/version.h>

namespace libuasset::c_api_detail {

namespace {

/** Number of fixed-size staging slots kept on the stack before heap fallback. */
constexpr std::size_t GStagedStringStackCapacity = 16U;

/**
 * Owns staged string allocations until make_uasset_strings commits them.
 *
 * Heap mode allocates the staging vector before any string buffer, preserving
 * the established allocation-failure surface for general callers. Stack mode
 * keeps fixed-arity slots on the stack so no heap container allocation occurs
 * before individual C-string buffers, preserving the C ABI per-string OOM
 * behavior for adapter callers. The destructor releases every still-owned
 * buffer.
 */
class StagedUassetStrings {
  public:
    /** Selects heap or stack staging storage before any string buffer is allocated. */
    explicit StagedUassetStrings(std::size_t count, bool stack_fast_path)
        : count_(count), heap_staging_(uses_heap_staging(stack_fast_path)) {
        if (heap_staging_) {
            overflow_.emplace(count);
        }
    }
    StagedUassetStrings(const StagedUassetStrings&) = delete;
    StagedUassetStrings& operator=(const StagedUassetStrings&) = delete;

    /** Releases all uncommitted string buffers. */
    ~StagedUassetStrings() {
        for (std::size_t index = 0U; index < count_; ++index) {
            uasset_string_release(slot(index));
        }
    }

    /** Returns the staging slot for one output. */
    uasset_string* slot(std::size_t index) noexcept {
        if (uses_heap_staging()) {
            return &(*overflow_)[index];
        }
        return &stack_[index];
    }

    /** Transfers ownership of one staged buffer to the caller. */
    uasset_string take(std::size_t index) noexcept {
        uasset_string* value = slot(index);
        uasset_string released = *value;
        *value = uasset_string{};
        return released;
    }

  private:
    /** Reports whether the staged output count exceeds stack capacity. */
    bool uses_heap_staging() const noexcept {
        return heap_staging_;
    }

    /** Chooses heap staging for general callers or overflow beyond stack capacity. */
    bool uses_heap_staging(bool stack_fast_path) const noexcept {
        return !stack_fast_path || count_ > GStagedStringStackCapacity;
    }

    std::size_t count_;
    bool heap_staging_;
    std::array<uasset_string, GStagedStringStackCapacity> stack_{};
    std::optional<std::vector<uasset_string>> overflow_;
};

} // namespace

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

void fill_import_info(const ImportEntry& entry, uasset_import_info& out_info) noexcept {
    std::memset(&out_info, 0, sizeof(out_info));
    out_info.class_package = uasset_name_ref{entry.class_package.index, entry.class_package.number};
    out_info.class_name = uasset_name_ref{entry.class_name.index, entry.class_name.number};
    out_info.outer_index = entry.outer_index;
    out_info.object_name = uasset_name_ref{entry.object_name.index, entry.object_name.number};
    out_info.package_name = uasset_name_ref{entry.package_name.index, entry.package_name.number};
    out_info.has_package_name = entry.has_package_name ? 1U : 0U;
    out_info.import_optional = entry.import_optional ? 1U : 0U;
}

uasset_status import_entry_from_info(const uasset_import_info& info, ImportEntry& out,
                                     const char* section, uasset_error* error) {
    for (const std::uint8_t byte : info.reserved) {
        if (byte != 0U) {
            return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                     ErrorCategory::invalid_argument,
                                     "Import info reserved padding must be zero", section);
        }
    }
    ImportEntry entry;
    entry.class_package = {info.class_package.index, info.class_package.number};
    entry.class_name = {info.class_name.index, info.class_name.number};
    entry.outer_index = info.outer_index;
    entry.object_name = {info.object_name.index, info.object_name.number};
    entry.package_name = {info.package_name.index, info.package_name.number};
    entry.has_package_name = info.has_package_name != 0U;
    entry.import_optional = info.import_optional != 0U;
    out = entry;
    return UASSET_OK;
}

uasset_status export_entry_from_info(const uasset_export_info& info, bool stores_offsets,
                                     ExportEntry& out, const char* section, uasset_error* error) {
    for (const std::uint8_t byte : info.reserved) {
        if (byte != 0U) {
            return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                     ErrorCategory::invalid_argument,
                                     "Export info reserved padding must be zero", section);
        }
    }
    ExportEntry entry;
    entry.class_index = info.class_index;
    entry.super_index = info.super_index;
    entry.template_index = info.template_index;
    entry.outer_index = info.outer_index;
    entry.object_name = {info.object_name.index, info.object_name.number};
    entry.object_flags = info.object_flags;
    entry.forced_export = info.forced_export != 0U;
    entry.not_for_client = info.not_for_client != 0U;
    entry.not_for_server = info.not_for_server != 0U;
    entry.is_inherited_instance = info.is_inherited_instance != 0U;
    entry.not_always_loaded_for_editor_game = info.not_always_loaded_for_editor_game != 0U;
    entry.is_asset = info.is_asset != 0U;
    entry.generate_public_hash = info.generate_public_hash != 0U;
    entry.package_flags = info.package_flags;
    entry.first_export_dependency = info.first_export_dependency;
    entry.serialization_before_serialization_dependencies =
        info.serialization_before_serialization_dependencies;
    entry.create_before_serialization_dependencies = info.create_before_serialization_dependencies;
    entry.serialization_before_create_dependencies = info.serialization_before_create_dependencies;
    entry.create_before_create_dependencies = info.create_before_create_dependencies;
    entry.has_script_offsets = stores_offsets;
    entry.script_serialization_start_offset = info.script_serialization_start_offset;
    entry.script_serialization_end_offset = info.script_serialization_end_offset;
    out = entry;
    return UASSET_OK;
}

void fill_export_info(const ExportEntry& entry, uasset_export_info& out_info) noexcept {
    std::memset(&out_info, 0, sizeof(out_info));
    out_info.class_index = entry.class_index;
    out_info.super_index = entry.super_index;
    out_info.template_index = entry.template_index;
    out_info.outer_index = entry.outer_index;
    out_info.object_name = uasset_name_ref{entry.object_name.index, entry.object_name.number};
    out_info.object_flags = entry.object_flags;
    out_info.serial_size = entry.serial_size;
    out_info.serial_offset = entry.serial_offset;
    out_info.forced_export = entry.forced_export ? 1U : 0U;
    out_info.not_for_client = entry.not_for_client ? 1U : 0U;
    out_info.not_for_server = entry.not_for_server ? 1U : 0U;
    out_info.is_inherited_instance = entry.is_inherited_instance ? 1U : 0U;
    out_info.not_always_loaded_for_editor_game = entry.not_always_loaded_for_editor_game ? 1U : 0U;
    out_info.is_asset = entry.is_asset ? 1U : 0U;
    out_info.generate_public_hash = entry.generate_public_hash ? 1U : 0U;
    out_info.has_script_offsets = entry.has_script_offsets ? 1U : 0U;
    out_info.package_flags = entry.package_flags;
    out_info.first_export_dependency = entry.first_export_dependency;
    out_info.serialization_before_serialization_dependencies =
        entry.serialization_before_serialization_dependencies;
    out_info.create_before_serialization_dependencies =
        entry.create_before_serialization_dependencies;
    out_info.serialization_before_create_dependencies =
        entry.serialization_before_create_dependencies;
    out_info.create_before_create_dependencies = entry.create_before_create_dependencies;
    out_info.script_serialization_start_offset = entry.script_serialization_start_offset;
    out_info.script_serialization_end_offset = entry.script_serialization_end_offset;
    out_info.package_guid_words[0] = entry.package_guid.a;
    out_info.package_guid_words[1] = entry.package_guid.b;
    out_info.package_guid_words[2] = entry.package_guid.c;
    out_info.package_guid_words[3] = entry.package_guid.d;
    out_info.has_package_guid = entry.has_package_guid ? 1U : 0U;
}

uasset_status status_from_category(ErrorCategory category) {
    switch (category) {
    case ErrorCategory::none:
        return UASSET_OK;
    case ErrorCategory::invalid_argument:
        return UASSET_ERROR_INVALID_ARGUMENT;
    case ErrorCategory::io_error:
        return UASSET_ERROR_IO;
    case ErrorCategory::unsupported_version:
        return UASSET_ERROR_UNSUPPORTED_VERSION;
    case ErrorCategory::unsupported_cooked:
        return UASSET_ERROR_UNSUPPORTED_COOKED;
    case ErrorCategory::unsupported_segment:
        return UASSET_ERROR_UNSUPPORTED_SEGMENT;
    case ErrorCategory::unsupported_unversioned:
        return UASSET_ERROR_UNSUPPORTED_UNVERSIONED;
    case ErrorCategory::unsupported_container:
        return UASSET_ERROR_UNSUPPORTED_CONTAINER;
    case ErrorCategory::unsupported_text_format:
        return UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT;
    case ErrorCategory::unsupported_compression:
        return UASSET_ERROR_UNSUPPORTED_COMPRESSION;
    case ErrorCategory::malformed_structure:
        return UASSET_ERROR_MALFORMED_STRUCTURE;
    case ErrorCategory::malformed_property:
        return UASSET_ERROR_MALFORMED_PROPERTY;
    case ErrorCategory::schema_unresolved:
        return UASSET_ERROR_SCHEMA_UNRESOLVED;
    case ErrorCategory::hash_mismatch:
        return UASSET_ERROR_HASH_MISMATCH;
    case ErrorCategory::preservation:
        return UASSET_ERROR_PRESERVATION;
    case ErrorCategory::unsupported_operation:
        return UASSET_ERROR_UNSUPPORTED_OPERATION;
    case ErrorCategory::internal_error:
        return UASSET_ERROR_INTERNAL;
    }
    return UASSET_ERROR_INTERNAL;
}

uasset_status set_error(uasset_error* error, const Error& source) {
    if (error == nullptr) {
        return status_from_category(source.category);
    }
    uasset_error_clear(error);
    error->code = status_from_category(source.category);
    error->severity = UASSET_SEVERITY_ERROR;
    error->struct_size = static_cast<std::uint32_t>(sizeof(uasset_error));
    copy_c_string(error->category, sizeof(error->category),
                  libuasset::error_category_name(source.category));
    copy_c_string(error->message, sizeof(error->message), source.message);
    copy_c_string(error->section, sizeof(error->section), source.section);
    error->offset = source.offset;
    error->has_offset = source.has_offset ? 1U : 0U;
    error->no_output = source.no_output ? 1U : 0U;
    copy_c_string(error->path, sizeof(error->path), source.path);
    copy_c_string(error->limit, sizeof(error->limit), source.limit);
    if (source.custom_version.present) {
        error->has_custom_version = 1U;
        for (std::size_t index = 0U; index < 4U; ++index) {
            error->custom_version_key_words[index] = source.custom_version.key_words[index];
        }
        error->custom_version_stored = source.custom_version.stored_version;
        if (source.custom_version.has_allowed_bound) {
            error->has_custom_version_bound = 1U;
            error->custom_version_bound = source.custom_version.allowed_bound;
        }
    }
    return error->code;
}

uasset_status make_error_status(uasset_error* error, uasset_status status, ErrorCategory category,
                                std::string message, std::string section) {
    Error source;
    source.category = category;
    source.message = std::move(message);
    source.section = std::move(section);
    const uasset_status result = status;
    if (error != nullptr) {
        set_error(error, source);
        error->code = result;
        error->severity = UASSET_SEVERITY_ERROR;
        return result;
    }
    return result;
}

bool parse_validation_mode_value(std::uint8_t raw, ValidationMode& out) noexcept {
    switch (raw) {
    case static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_LENIENT):
        out = ValidationMode::lenient;
        return true;
    case static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_STRICT):
        out = ValidationMode::strict;
        return true;
    case static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_SUPPRESS_WARNINGS):
        out = ValidationMode::suppress_warnings;
        return true;
    default:
        return false;
    }
}

Status resolve_name_ref_text(const Package& package, const NameRef& reference, std::string& out) {
    ValueResult<std::string> resolved = resolve_name_ref(package, reference);
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    out = std::move(*resolved);
    return {};
}

std::string resolve_name_text_or_empty(const Package& package, const NameRef& reference) {
    const ValueResult<std::string> resolved = resolve_name_ref(package, reference);
    return resolved ? *resolved : std::string();
}

uasset_status make_uasset_string(const std::string& text, uasset_string* out, uasset_error* error) {
    if (out == nullptr) {
        return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 "Output uasset_string is NULL");
    }
    char* buffer = static_cast<char*>(std::malloc(text.size() + 1U));
    if (buffer == nullptr) {
        return set_bounded_error(error, UASSET_ERROR_INTERNAL, "Failed to allocate string result");
    }
    if (!text.empty()) {
        std::memcpy(buffer, text.data(), text.size());
    }
    buffer[text.size()] = '\0';
    out->data = buffer;
    out->length = text.size();
    return UASSET_OK;
}

uasset_status publish_uasset_bytes(std::span<const std::uint8_t> bytes, std::uint8_t** out_data,
                                   std::size_t* out_size, const char* message, const char* section,
                                   uasset_error* error) {
    std::uint8_t* buffer =
        static_cast<std::uint8_t*>(std::malloc(bytes.empty() ? 1U : bytes.size()));
    if (buffer == nullptr) {
        return set_bounded_error(error, UASSET_ERROR_INTERNAL, message, section);
    }
    if (!bytes.empty()) {
        std::memcpy(buffer, bytes.data(), bytes.size());
    }
    *out_data = buffer;
    *out_size = bytes.size();
    return UASSET_OK;
}

std::unique_ptr<uasset_fstring_value> make_public_fstring(const FString& value) {
    std::unique_ptr<uasset_fstring_value> result = std::make_unique<uasset_fstring_value>();
    if (!value.encoded_as_zero_length) {
        if (value.is_wide()) {
            result->form = UASSET_FSTRING_UTF16;
            if (!value.utf16.empty())
                result->utf16.assign(value.utf16.begin(), value.utf16.end());
        } else {
            result->form = UASSET_FSTRING_ANSI;
            result->ansi.resize(value.ansi.size());
            if (!value.ansi.empty())
                std::memcpy(result->ansi.data(), value.ansi.data(), value.ansi.size());
        }
    }
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_public_fstring_wire(const uasset_fstring_value& value,
                                                                  bool byte_swapped) {
    FString input;
    input.encoded_as_zero_length = value.form == UASSET_FSTRING_EMPTY;
    if (value.form == UASSET_FSTRING_UTF16) {
        input.encoding = FString::Encoding::utf16;
        if (!value.utf16.empty())
            input.utf16.assign(value.utf16.begin(), value.utf16.end());
    } else if (!value.ansi.empty()) {
        input.ansi.assign(reinterpret_cast<const char*>(value.ansi.data()), value.ansi.size());
    }
    return fstring_detail::encode_fstring_wire(input, byte_swapped);
}

uasset_status decode_fstring_value_with_limits(bool byte_swapped, const std::uint8_t* data,
                                               std::size_t size, const ParseLimits& limits,
                                               uasset_fstring_value** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (data == nullptr || out == nullptr)
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Invalid FString byte order, input or output",
                                         "fstring-property");
            const ValueResult<FString> parsed = fstring_detail::decode_fstring_wire(
                byte_swapped, std::span<const std::uint8_t>(data, size), limits);
            if (!parsed)
                return set_error(error, parsed.error());
            *out = make_public_fstring(*parsed).release();
            return UASSET_OK;
        },
        "fstring-property", "Unexpected FString value decode failure");
}

uasset_status copy_public_fstring(const uasset_fstring_value* value, FString& out,
                                  const char* section, uasset_error* error) {
    if (value == nullptr) {
        out = FString::empty();
        return UASSET_OK;
    }
    uasset_fstring_view view{};
    const uasset_status status = uasset_fstring_get_view(value, &view, error);
    if (status != UASSET_OK) {
        return status;
    }
    if (view.form > UASSET_FSTRING_UTF16 ||
        (view.form == UASSET_FSTRING_EMPTY && view.units != 0U) ||
        (view.form == UASSET_FSTRING_UTF16 ? view.utf16 == nullptr && view.units != 0U
                                           : view.ansi == nullptr && view.units != 0U)) {
        return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Malformed FString view",
                                 section);
    }
    FString converted;
    if (view.form == UASSET_FSTRING_EMPTY) {
        converted = FString::empty();
    } else {
        converted.encoding =
            view.form == UASSET_FSTRING_UTF16 ? FString::Encoding::utf16 : FString::Encoding::ansi;
        converted.encoded_as_zero_length = false;
        if (view.units != 0U) {
            if (converted.encoding == FString::Encoding::utf16) {
                converted.utf16.assign(view.utf16, view.utf16 + view.units);
            } else {
                converted.ansi.assign(reinterpret_cast<const char*>(view.ansi), view.units);
            }
        }
    }
    out = std::move(converted);
    return UASSET_OK;
}

namespace {

uasset_status make_uasset_strings_impl(
    std::initializer_list<std::pair<const std::string*, uasset_string*>> outputs,
    uasset_error* error, bool stack_fast_path) {
    for (const std::pair<const std::string*, uasset_string*>& entry : outputs) {
        if (entry.second == nullptr) {
            return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                     "Output uasset_string is NULL");
        }
    }
    std::size_t current_index = 0U;
    for (const std::pair<const std::string*, uasset_string*>& entry : outputs) {
        std::size_t prior_index = 0U;
        for (const std::pair<const std::string*, uasset_string*>& prior : outputs) {
            if (prior_index == current_index) {
                break;
            }
            if (prior.second == entry.second) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Output uasset_string destinations must be distinct");
            }
            ++prior_index;
        }
        ++current_index;
    }
    StagedUassetStrings staged(outputs.size(), stack_fast_path);
    std::size_t index = 0U;
    for (const std::pair<const std::string*, uasset_string*>& entry : outputs) {
        const uasset_status status = make_uasset_string(*entry.first, staged.slot(index), error);
        if (status != UASSET_OK) {
            return status;
        }
        ++index;
    }
    index = 0U;
    for (const std::pair<const std::string*, uasset_string*>& entry : outputs) {
        *entry.second = staged.take(index);
        ++index;
    }
    return UASSET_OK;
}

} // namespace

uasset_status
make_uasset_strings(std::initializer_list<std::pair<const std::string*, uasset_string*>> outputs,
                    uasset_error* error) {
    return make_uasset_strings_impl(outputs, error, false);
}

uasset_status make_uasset_strings_stack(
    std::initializer_list<std::pair<const std::string*, uasset_string*>> outputs,
    uasset_error* error) {
    return make_uasset_strings_impl(outputs, error, true);
}

} // namespace libuasset::c_api_detail
