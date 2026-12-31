// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/offset_table.h>
#include <libuasset/advanced/package/thumbnail.h>
#include <libuasset/advanced/package/trailer.h>
#include <libuasset/advanced/property/core_struct.h>
#include <libuasset/advanced/property/float_struct.h>
#include <libuasset/advanced/property/lwc.h>
#include <libuasset/advanced/property/native_geometry.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "api/common/c_api_hook_error.h"
#include "api/common/c_api_internal.h"
#include "core/error.h"
#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::uint64_t kSampleOffset = 42U;
constexpr std::uint64_t kFallbackOffset = 77U;
constexpr std::uint64_t kOtherOffset = 99U;
constexpr std::int32_t kUnknownStatus = 999;
constexpr std::int32_t kUnknownCategory = 999;
constexpr std::uint8_t kStaleByte = 0xAAU;
constexpr std::uint32_t kStaleCustomKey = 0xDEADBEEFU;
constexpr std::int32_t kStaleCustomStored = 123;
constexpr std::int32_t kStaleCustomBound = 456;
constexpr std::uint32_t kSampleCustomKeyA = 0x375EC13CU;
constexpr std::uint32_t kSampleCustomKeyB = 0x06E448FBU;
constexpr std::uint32_t kSampleCustomKeyC = 0xB50084F0U;
constexpr std::uint32_t kSampleCustomKeyD = 0x262A717EU;
constexpr std::int32_t kSampleCustomStored = 5;
constexpr std::int32_t kSampleCustomBound = 4;
constexpr std::int32_t kUe4Current = 522;
constexpr std::int32_t kUe5None = 0;
constexpr std::int32_t kUe5PreLwc = 1003;
constexpr std::size_t kCoreIntVectorWireSize = 12U;
constexpr std::size_t kVector3fWireSize = 12U;
constexpr std::size_t kNativeMatrix44fWireSize = 64U;
constexpr std::size_t kCoreIntVectorCoordinates = 3U;

struct StatusMapping {
    uasset_status status;
    libuasset::ErrorCategory category;
    const char* name;
};

const StatusMapping kStatusMappings[] = {
    {UASSET_OK, libuasset::ErrorCategory::none, "ok"},
    {UASSET_ERROR_INVALID_ARGUMENT, libuasset::ErrorCategory::invalid_argument, "invalid-argument"},
    {UASSET_ERROR_IO, libuasset::ErrorCategory::io_error, "io-error"},
    {UASSET_ERROR_UNSUPPORTED_VERSION, libuasset::ErrorCategory::unsupported_version,
     "unsupported-version"},
    {UASSET_ERROR_UNSUPPORTED_COOKED, libuasset::ErrorCategory::unsupported_cooked,
     "unsupported-cooked"},
    {UASSET_ERROR_UNSUPPORTED_SEGMENT, libuasset::ErrorCategory::unsupported_segment,
     "unsupported-segment"},
    {UASSET_ERROR_UNSUPPORTED_UNVERSIONED, libuasset::ErrorCategory::unsupported_unversioned,
     "unsupported-unversioned"},
    {UASSET_ERROR_UNSUPPORTED_CONTAINER, libuasset::ErrorCategory::unsupported_container,
     "unsupported-container"},
    {UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT, libuasset::ErrorCategory::unsupported_text_format,
     "unsupported-text-format"},
    {UASSET_ERROR_UNSUPPORTED_COMPRESSION, libuasset::ErrorCategory::unsupported_compression,
     "unsupported-compression"},
    {UASSET_ERROR_MALFORMED_STRUCTURE, libuasset::ErrorCategory::malformed_structure,
     "malformed-structure"},
    {UASSET_ERROR_MALFORMED_PROPERTY, libuasset::ErrorCategory::malformed_property,
     "malformed-property"},
    {UASSET_ERROR_SCHEMA_UNRESOLVED, libuasset::ErrorCategory::schema_unresolved,
     "schema-unresolved"},
    {UASSET_ERROR_HASH_MISMATCH, libuasset::ErrorCategory::hash_mismatch, "hash-mismatch"},
    {UASSET_ERROR_PRESERVATION, libuasset::ErrorCategory::preservation, "preservation-error"},
    {UASSET_ERROR_UNSUPPORTED_OPERATION, libuasset::ErrorCategory::unsupported_operation,
     "unsupported-operation"},
    {UASSET_ERROR_INTERNAL, libuasset::ErrorCategory::internal_error, "internal-error"},
};

void test_status_and_category_names() {
    for (const StatusMapping& mapping : kStatusMappings) {
        CHECK(std::string(uasset_status_name(mapping.status)) == mapping.name);
        CHECK(std::string(libuasset::error_category_name(mapping.category)) == mapping.name);
        CHECK(libuasset::c_api_detail::status_from_category(mapping.category) == mapping.status);
        CHECK(libuasset::c_api_detail::hook_error_category(mapping.status) == mapping.category);
    }
    CHECK(std::string(uasset_status_name(static_cast<uasset_status>(kUnknownStatus))) ==
          "internal-error");
    CHECK(std::string(libuasset::error_category_name(
              static_cast<libuasset::ErrorCategory>(kUnknownCategory))) == "internal-error");
    CHECK(libuasset::c_api_detail::hook_error_category(static_cast<uasset_status>(
              kUnknownStatus)) == libuasset::ErrorCategory::internal_error);
}

void test_structured_error_helpers() {
    const libuasset::Error error = libuasset::make_error(
        libuasset::ErrorCategory::malformed_structure, "bad structure", "asset-registry",
        kSampleOffset, "asset-registry.ObjectCount", "minimum=0", false);
    CHECK(error.category == libuasset::ErrorCategory::malformed_structure);
    CHECK(error.message == "bad structure");
    CHECK(error.section == "asset-registry");
    CHECK(error.has_offset);
    CHECK(error.offset == kSampleOffset);
    CHECK(error.path == "asset-registry.ObjectCount");
    CHECK(error.limit == "minimum=0");
    CHECK(!error.no_output);
    CHECK(!error.custom_version.present);

    const libuasset::Error defaulted =
        libuasset::make_error(libuasset::ErrorCategory::unsupported_cooked, "cooked", "summary",
                              kSampleOffset, "summary.PackageFlags", "unsupported-mask=0x1");
    CHECK(defaulted.no_output);
    CHECK(defaulted.has_offset && defaulted.offset == kSampleOffset);
}

void test_diagnostic_helpers() {
    libuasset::Diagnostics diagnostics;
    CHECK(diagnostics.items().empty());
    CHECK(!diagnostics.has_warnings());

    diagnostics.info("informational", "section-a");
    CHECK(diagnostics.items().size() == 1U);
    if (diagnostics.items().size() == 1U) {
        const libuasset::Diagnostic& item = diagnostics.items()[0];
        CHECK(item.severity == libuasset::Severity::info);
        CHECK(item.category == libuasset::ErrorCategory::none);
        CHECK(item.message == "informational");
        CHECK(item.section == "section-a");
        CHECK(!item.has_offset);
        CHECK(!item.no_output);
    }

    diagnostics.warning(libuasset::ErrorCategory::malformed_structure, "legacy warning",
                        "section-b", true, kSampleOffset);
    diagnostics.warning(libuasset::ErrorCategory::schema_unresolved, "structured warning",
                        "section-c", true, kSampleOffset, "path/c", "expected=value", true);
    CHECK(diagnostics.has_warnings());
    CHECK(diagnostics.items().size() == 3U);
    if (diagnostics.items().size() == 3U) {
        const libuasset::Diagnostic& legacy = diagnostics.items()[1];
        CHECK(legacy.severity == libuasset::Severity::warning);
        CHECK(legacy.path.empty());
        CHECK(legacy.limit.empty());
        CHECK(!legacy.no_output);
        CHECK(!legacy.custom_version.present);

        const libuasset::Diagnostic& structured = diagnostics.items()[2];
        CHECK(structured.severity == libuasset::Severity::warning);
        CHECK(structured.category == libuasset::ErrorCategory::schema_unresolved);
        CHECK(structured.has_offset && structured.offset == kSampleOffset);
        CHECK(structured.path == "path/c");
        CHECK(structured.limit == "expected=value");
        CHECK(structured.no_output);
        CHECK(!structured.custom_version.present);
    }

    libuasset::CustomVersionContext warning_context;
    warning_context.present = true;
    warning_context.key_words[0] = kSampleCustomKeyA;
    warning_context.key_words[1] = kSampleCustomKeyB;
    warning_context.key_words[2] = kSampleCustomKeyC;
    warning_context.key_words[3] = kSampleCustomKeyD;
    warning_context.stored_version = kSampleCustomStored;
    warning_context.allowed_bound = kSampleCustomBound;
    warning_context.has_allowed_bound = true;
    diagnostics.warning(libuasset::ErrorCategory::none, "custom warning", "custom-versions", false,
                        0U, {}, {}, false, warning_context);
    const libuasset::Diagnostic& custom_warning = diagnostics.items().back();
    CHECK(custom_warning.custom_version.present);
    CHECK(custom_warning.custom_version.key_words[0] == kSampleCustomKeyA &&
          custom_warning.custom_version.key_words[1] == kSampleCustomKeyB &&
          custom_warning.custom_version.key_words[2] == kSampleCustomKeyC &&
          custom_warning.custom_version.key_words[3] == kSampleCustomKeyD);
    CHECK(custom_warning.custom_version.stored_version == kSampleCustomStored);
    CHECK(custom_warning.custom_version.has_allowed_bound &&
          custom_warning.custom_version.allowed_bound == kSampleCustomBound);

    diagnostics.error(libuasset::ErrorCategory::hash_mismatch, "hash mismatch", "saved-hash", true,
                      kSampleOffset, "summary.SavedHash", "expected=stored");
    const libuasset::Diagnostic& failure = diagnostics.items().back();
    CHECK(failure.severity == libuasset::Severity::error);
    CHECK(failure.category == libuasset::ErrorCategory::hash_mismatch);
    CHECK(failure.path == "summary.SavedHash");
    CHECK(failure.limit == "expected=stored");
    CHECK(failure.no_output);

    diagnostics.clear();
    CHECK(diagnostics.items().empty());
    CHECK(!diagnostics.has_warnings());
}

void test_public_error_clearing_and_set_error() {
    uasset_error public_error;
    std::memset(&public_error, kStaleByte, sizeof(public_error));
    uasset_error_clear(&public_error);
    CHECK(public_error.struct_size == static_cast<std::uint32_t>(sizeof(uasset_error)));
    CHECK(public_error.code == UASSET_OK);
    CHECK(public_error.severity == UASSET_SEVERITY_INFO);
    CHECK(public_error.category[0] == '\0');
    CHECK(public_error.message[0] == '\0');
    CHECK(public_error.section[0] == '\0');
    CHECK(public_error.offset == 0U);
    CHECK(public_error.has_offset == 0U);
    CHECK(public_error.no_output == 0U);
    CHECK(public_error.path[0] == '\0');
    CHECK(public_error.limit[0] == '\0');
    CHECK(public_error.has_custom_version == 0U);
    CHECK(public_error.has_custom_version_bound == 0U);
    CHECK(public_error.custom_version_key_words[0] == 0U);
    CHECK(public_error.custom_version_key_words[1] == 0U);
    CHECK(public_error.custom_version_key_words[2] == 0U);
    CHECK(public_error.custom_version_key_words[3] == 0U);
    CHECK(public_error.custom_version_stored == 0);
    CHECK(public_error.custom_version_bound == 0);
    for (std::uint8_t reserved : public_error.custom_version_reserved) {
        CHECK(reserved == 0U);
    }
    for (std::uint8_t reserved : public_error.reserved) {
        CHECK(reserved == 0U);
    }
    uasset_error_clear(nullptr);

    const libuasset::Error source = libuasset::make_error(
        libuasset::ErrorCategory::malformed_structure, "failure message", "summary", kSampleOffset,
        "summary.PackageFlags", "unsupported-mask=0x1", false);
    std::memset(&public_error, kStaleByte, sizeof(public_error));
    const uasset_status status = libuasset::c_api_detail::set_error(&public_error, source);
    CHECK(status == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(public_error.struct_size == static_cast<std::uint32_t>(sizeof(uasset_error)));
    CHECK(public_error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(public_error.severity == UASSET_SEVERITY_ERROR);
    CHECK(std::string(public_error.category) == "malformed-structure");
    CHECK(std::string(public_error.message) == "failure message");
    CHECK(std::string(public_error.section) == "summary");
    CHECK(public_error.offset == kSampleOffset);
    CHECK(public_error.has_offset == 1U);
    CHECK(public_error.no_output == 0U);
    CHECK(std::string(public_error.path) == "summary.PackageFlags");
    CHECK(std::string(public_error.limit) == "unsupported-mask=0x1");
    CHECK(public_error.has_custom_version == 0U);
    CHECK(public_error.has_custom_version_bound == 0U);
    CHECK(public_error.custom_version_key_words[0] == 0U);
    CHECK(public_error.custom_version_stored == 0);
    CHECK(public_error.custom_version_bound == 0);
    for (std::uint8_t reserved : public_error.reserved) {
        CHECK(reserved == 0U);
    }
    for (std::uint8_t reserved : public_error.custom_version_reserved) {
        CHECK(reserved == 0U);
    }
    CHECK(libuasset::c_api_detail::set_error(nullptr, source) == UASSET_ERROR_MALFORMED_STRUCTURE);

    libuasset::Error custom_source = libuasset::make_error(
        libuasset::ErrorCategory::unsupported_version, "newer custom", "custom-versions");
    custom_source.custom_version.present = true;
    custom_source.custom_version.key_words[0] = kSampleCustomKeyA;
    custom_source.custom_version.key_words[1] = kSampleCustomKeyB;
    custom_source.custom_version.key_words[2] = kSampleCustomKeyC;
    custom_source.custom_version.key_words[3] = kSampleCustomKeyD;
    custom_source.custom_version.stored_version = kSampleCustomStored;
    custom_source.custom_version.allowed_bound = kSampleCustomBound;
    custom_source.custom_version.has_allowed_bound = true;
    std::memset(&public_error, kStaleByte, sizeof(public_error));
    CHECK(libuasset::c_api_detail::set_error(&public_error, custom_source) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(public_error.has_custom_version == 1U);
    CHECK(public_error.has_custom_version_bound == 1U);
    CHECK(public_error.custom_version_key_words[0] == kSampleCustomKeyA);
    CHECK(public_error.custom_version_key_words[1] == kSampleCustomKeyB);
    CHECK(public_error.custom_version_key_words[2] == kSampleCustomKeyC);
    CHECK(public_error.custom_version_key_words[3] == kSampleCustomKeyD);
    CHECK(public_error.custom_version_stored == kSampleCustomStored);
    CHECK(public_error.custom_version_bound == kSampleCustomBound);

    custom_source.category = libuasset::ErrorCategory::unsupported_version;
    custom_source.custom_version.has_allowed_bound = false;
    custom_source.custom_version.allowed_bound = 0;
    std::memset(&public_error, kStaleByte, sizeof(public_error));
    CHECK(libuasset::c_api_detail::set_error(&public_error, custom_source) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(public_error.has_custom_version == 1U);
    CHECK(public_error.has_custom_version_bound == 0U);
    CHECK(public_error.custom_version_bound == 0);

    std::memset(&public_error, kStaleByte, sizeof(public_error));
    const uasset_status simple = libuasset::c_api_detail::make_error_status(
        &public_error, UASSET_ERROR_HASH_MISMATCH, libuasset::ErrorCategory::hash_mismatch,
        "hash check failed", "saved-hash");
    CHECK(simple == UASSET_ERROR_HASH_MISMATCH);
    CHECK(public_error.severity == UASSET_SEVERITY_ERROR);
    CHECK(public_error.code == UASSET_ERROR_HASH_MISMATCH);
    CHECK(std::string(public_error.category) == "hash-mismatch");
    CHECK(public_error.no_output == 1U);
    CHECK(public_error.has_offset == 0U);
    CHECK(public_error.offset == 0U);
    CHECK(public_error.path[0] == '\0');
    CHECK(public_error.limit[0] == '\0');
    CHECK(public_error.has_custom_version == 0U);
    CHECK(public_error.has_custom_version_bound == 0U);
    CHECK(public_error.custom_version_key_words[0] == 0U);
    CHECK(public_error.custom_version_stored == 0);
    CHECK(public_error.custom_version_bound == 0);
}

void test_bounded_error_text() {
    CHECK(libuasset::c_api_detail::bounded_error_text(nullptr, 16U).empty());
    const char text[] = "short";
    CHECK(libuasset::c_api_detail::bounded_error_text(text, sizeof(text)) == "short");
    CHECK(libuasset::c_api_detail::bounded_error_text(text, 0U).empty());

    std::array<char, 8> unterminated{};
    unterminated.fill('X');
    CHECK(libuasset::c_api_detail::bounded_error_text(unterminated.data(), unterminated.size()) ==
          std::string(unterminated.size(), 'X'));
}

void test_hook_error_mapping() {
    for (const StatusMapping& mapping : kStatusMappings) {
        uasset_error callback_error{};
        const libuasset::Error converted = libuasset::c_api_detail::hook_error_from_status(
            mapping.status, callback_error, "fallback-section", 0U);
        CHECK(converted.category == mapping.category);
        CHECK(converted.message == "External callback failed");
        CHECK(converted.section == "fallback-section");
        CHECK(converted.path.empty());
        CHECK(converted.limit.empty());
        CHECK(!converted.has_offset);
        CHECK(converted.offset == 0U);
        CHECK(converted.no_output);
    }

    uasset_error callback_error{};
    std::strcpy(callback_error.message, "callback message");
    std::strcpy(callback_error.path, "callback/path");
    std::strcpy(callback_error.limit, "limit=value");
    callback_error.has_offset = 1U;
    callback_error.offset = kSampleOffset;
    callback_error.no_output = 1U;
    const libuasset::Error explicit_context = libuasset::c_api_detail::hook_error_from_status(
        UASSET_ERROR_SCHEMA_UNRESOLVED, callback_error, "fallback-section", kFallbackOffset);
    CHECK(explicit_context.category == libuasset::ErrorCategory::schema_unresolved);
    CHECK(explicit_context.message == "callback message");
    CHECK(explicit_context.section == "fallback-section");
    CHECK(explicit_context.path == "callback/path");
    CHECK(explicit_context.limit == "limit=value");
    CHECK(explicit_context.has_offset);
    CHECK(explicit_context.offset == kSampleOffset);
    CHECK(explicit_context.no_output);

    uasset_error fallback_error{};
    std::strcpy(fallback_error.section, "callback-section");
    const libuasset::Error fallback_offset = libuasset::c_api_detail::hook_error_from_status(
        UASSET_ERROR_MALFORMED_STRUCTURE, fallback_error, "fallback-section", kFallbackOffset);
    CHECK(fallback_offset.section == "callback-section");
    CHECK(fallback_offset.has_offset);
    CHECK(fallback_offset.offset == kFallbackOffset);
    CHECK(fallback_offset.no_output);

    uasset_error no_offset_error{};
    no_offset_error.has_offset = 1U;
    no_offset_error.offset = 0U;
    const libuasset::Error explicit_zero_offset = libuasset::c_api_detail::hook_error_from_status(
        UASSET_ERROR_IO, no_offset_error, "fallback-section", kOtherOffset);
    CHECK(explicit_zero_offset.has_offset);
    CHECK(explicit_zero_offset.offset == 0U);

    uasset_error long_error{};
    std::memset(long_error.path, 'P', sizeof(long_error.path));
    std::fill_n(long_error.limit, sizeof(long_error.limit), 'L');
    const libuasset::Error bounded = libuasset::c_api_detail::hook_error_from_status(
        UASSET_ERROR_MALFORMED_PROPERTY, long_error, "fallback-section", 0U);
    CHECK(bounded.path == std::string(sizeof(long_error.path), 'P'));
    CHECK(bounded.limit == std::string(sizeof(long_error.limit), 'L'));

    uasset_error roundtrip_public;
    std::memset(&roundtrip_public, kStaleByte, sizeof(roundtrip_public));
    const libuasset::Error converted = libuasset::c_api_detail::hook_error_from_status(
        UASSET_ERROR_HASH_MISMATCH, callback_error, "fallback-section", kFallbackOffset);
    CHECK(libuasset::c_api_detail::set_error(&roundtrip_public, converted) ==
          UASSET_ERROR_HASH_MISMATCH);
    CHECK(std::string(roundtrip_public.category) == "hash-mismatch");
    CHECK(roundtrip_public.severity == UASSET_SEVERITY_ERROR);
    CHECK(roundtrip_public.has_offset == 1U);
    CHECK(roundtrip_public.offset == kSampleOffset);
    CHECK(std::string(roundtrip_public.path) == "callback/path");
    CHECK(std::string(roundtrip_public.limit) == "limit=value");
    CHECK(roundtrip_public.no_output == 1U);
}

void seed_stale_error(uasset_error& error) {
    std::memset(&error, kStaleByte, sizeof(error));
    error.struct_size = 1U;
    error.code = UASSET_ERROR_INTERNAL;
    error.severity = UASSET_SEVERITY_WARNING;
    std::strcpy(error.category, "stale-category");
    std::strcpy(error.message, "stale-message");
    std::strcpy(error.section, "stale-section");
    error.offset = kFallbackOffset;
    error.has_offset = 1U;
    error.no_output = 0U;
    std::strcpy(error.path, "stale/path");
    std::strcpy(error.limit, "stale-limit");
    error.has_custom_version = 1U;
    error.has_custom_version_bound = 1U;
    error.custom_version_key_words[0] = kStaleCustomKey;
    error.custom_version_key_words[1] = kStaleCustomKey;
    error.custom_version_key_words[2] = kStaleCustomKey;
    error.custom_version_key_words[3] = kStaleCustomKey;
    error.custom_version_stored = kStaleCustomStored;
    error.custom_version_bound = kStaleCustomBound;
    error.custom_version_reserved[0] = 1U;
}

void check_failure_error(const uasset_error& error, uasset_status code, const char* section,
                         const char* message) {
    CHECK(error.struct_size == static_cast<std::uint32_t>(sizeof(uasset_error)));
    CHECK(error.code == code);
    CHECK(error.severity == UASSET_SEVERITY_ERROR);
    CHECK(std::string(error.category) == uasset_status_name(code));
    CHECK(std::string(error.message) == message);
    CHECK(std::string(error.section) == section);
    CHECK(error.offset == 0U);
    CHECK(error.has_offset == 0U);
    CHECK(error.no_output == 1U);
    CHECK(error.path[0] == '\0');
    CHECK(error.limit[0] == '\0');
    CHECK(error.has_custom_version == 0U);
    CHECK(error.has_custom_version_bound == 0U);
    CHECK(error.custom_version_key_words[0] == 0U);
    CHECK(error.custom_version_key_words[1] == 0U);
    CHECK(error.custom_version_key_words[2] == 0U);
    CHECK(error.custom_version_key_words[3] == 0U);
    CHECK(error.custom_version_stored == 0);
    CHECK(error.custom_version_bound == 0);
    for (std::uint8_t reserved : error.custom_version_reserved) {
        CHECK(reserved == 0U);
    }
    for (std::uint8_t reserved : error.reserved) {
        CHECK(reserved == 0U);
    }
}

void check_cleared_error(const uasset_error& error) {
    CHECK(error.struct_size == static_cast<std::uint32_t>(sizeof(uasset_error)));
    CHECK(error.code == UASSET_OK);
    CHECK(error.severity == UASSET_SEVERITY_INFO);
    CHECK(error.category[0] == '\0');
    CHECK(error.message[0] == '\0');
    CHECK(error.section[0] == '\0');
    CHECK(error.offset == 0U);
    CHECK(error.has_offset == 0U);
    CHECK(error.no_output == 0U);
    CHECK(error.path[0] == '\0');
    CHECK(error.limit[0] == '\0');
    CHECK(error.has_custom_version == 0U);
    CHECK(error.has_custom_version_bound == 0U);
    CHECK(error.custom_version_key_words[0] == 0U);
    CHECK(error.custom_version_stored == 0);
    CHECK(error.custom_version_bound == 0);
    for (std::uint8_t reserved : error.custom_version_reserved) {
        CHECK(reserved == 0U);
    }
    for (std::uint8_t reserved : error.reserved) {
        CHECK(reserved == 0U);
    }
}

void test_bounded_error_utility() {
    uasset_error error;
    seed_stale_error(error);
    CHECK(libuasset::c_api_detail::set_bounded_error(&error, UASSET_ERROR_MALFORMED_PROPERTY,
                                                     "bounded failure", "bounded-section") ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    check_failure_error(error, UASSET_ERROR_MALFORMED_PROPERTY, "bounded-section",
                        "bounded failure");
    CHECK(libuasset::c_api_detail::set_bounded_error(nullptr, UASSET_ERROR_IO, "ignored",
                                                     "ignored") == UASSET_ERROR_IO);
}

void test_manual_error_helpers() {
    uasset_error error;

    seed_stale_error(error);
    CHECK(uasset_core_struct_decode(0U, 0U, nullptr, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure_error(error, UASSET_ERROR_INVALID_ARGUMENT, "core-struct",
                        "Unknown kind or invalid decode argument");
    std::array<std::uint8_t, kCoreIntVectorWireSize> core_wire{};
    uasset_core_struct_value core_value{};
    seed_stale_error(error);
    CHECK(uasset_core_struct_decode(UASSET_CORE_INT_VECTOR, 0U, core_wire.data(), core_wire.size(),
                                    &core_value, &error) == UASSET_OK);
    check_cleared_error(error);
    CHECK(core_value.kind == UASSET_CORE_INT_VECTOR);
    for (std::size_t index = 0U; index < kCoreIntVectorCoordinates; ++index) {
        CHECK(core_value.value.coordinates[index] == 0);
    }

    seed_stale_error(error);
    CHECK(uasset_float_struct_decode(nullptr, nullptr, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure_error(error, UASSET_ERROR_INVALID_ARGUMENT, "float-struct",
                        "Missing input bytes or value output");
    const uasset_float_struct_format float_format{UASSET_FLOAT_STRUCT_VECTOR3F, kUe4Current,
                                                  kUe5None, 0U};
    std::size_t float_size = 0U;
    seed_stale_error(error);
    CHECK(uasset_float_struct_wire_size(&float_format, &float_size, &error) == UASSET_OK);
    check_cleared_error(error);
    CHECK(float_size == kVector3fWireSize);

    seed_stale_error(error);
    CHECK(uasset_lwc_promote_float_struct(nullptr, nullptr, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure_error(error, UASSET_ERROR_INVALID_ARGUMENT, "lwc-promotion",
                        "Promotion requires matching binary32 float-struct input");
    const uasset_float_struct_format lwc_format{UASSET_FLOAT_STRUCT_VECTOR, kUe4Current, kUe5PreLwc,
                                                0U};
    uasset_float_struct_value lwc_input{};
    lwc_input.kind = UASSET_FLOAT_STRUCT_VECTOR;
    lwc_input.component_width = UASSET_FLOAT_STRUCT_BINARY32;
    uasset_float_struct_value lwc_output{};
    seed_stale_error(error);
    CHECK(uasset_lwc_promote_float_struct(&lwc_format, &lwc_input, &lwc_output, &error) ==
          UASSET_OK);
    check_cleared_error(error);
    CHECK(lwc_output.kind == UASSET_FLOAT_STRUCT_VECTOR);
    CHECK(lwc_output.component_width == UASSET_FLOAT_STRUCT_BINARY64);

    seed_stale_error(error);
    CHECK(uasset_native_geometry_decode(nullptr, nullptr, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure_error(error, UASSET_ERROR_INVALID_ARGUMENT, "native-geometry",
                        "Missing geometry input or output");
    const uasset_native_geometry_format geometry_format{UASSET_NATIVE_MATRIX44F, kUe4Current,
                                                        kUe5None, 0U};
    std::size_t geometry_size = 0U;
    seed_stale_error(error);
    CHECK(uasset_native_geometry_wire_size(&geometry_format, &geometry_size, &error) == UASSET_OK);
    check_cleared_error(error);
    CHECK(geometry_size == kNativeMatrix44fWireSize);

    seed_stale_error(error);
    CHECK(uasset_package_read_tagged_properties(nullptr, nullptr, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure_error(error, UASSET_ERROR_INVALID_ARGUMENT, "tagged-property",
                        "Missing package, range or output");

    const std::uint8_t* thumbnail_data = reinterpret_cast<const std::uint8_t*>(1);
    std::size_t thumbnail_size = 99U;
    seed_stale_error(error);
    CHECK(uasset_package_get_thumbnail_payload(nullptr, 0U, &thumbnail_data, &thumbnail_size,
                                               &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_failure_error(error, UASSET_ERROR_INVALID_ARGUMENT, "thumbnails",
                        "Package and thumbnail payload outputs must be non-NULL");
    CHECK(thumbnail_data == nullptr);
    CHECK(thumbnail_size == 0U);

    const std::uint8_t* trailer_data = reinterpret_cast<const std::uint8_t*>(1);
    std::size_t trailer_size = 99U;
    seed_stale_error(error);
    CHECK(uasset_package_get_trailer_local_payload(nullptr, 0U, &trailer_data, &trailer_size,
                                                   &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_failure_error(error, UASSET_ERROR_INVALID_ARGUMENT, "trailer-payload",
                        "Package and payload output pointers must be non-NULL");
    CHECK(trailer_data == nullptr);
    CHECK(trailer_size == 0U);

    uasset_package* package = uasset_package_create(&error);
    CHECK(package != nullptr);
    if (package != nullptr) {
        seed_stale_error(error);
        CHECK(uasset_package_set_primary_offset_table(nullptr, 0U, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        check_failure_error(error, UASSET_ERROR_INVALID_ARGUMENT, "offset-table",
                            "A package and a 0/1 primary offset table setting are required");
        seed_stale_error(error);
        CHECK(uasset_package_set_primary_offset_table(package, 0U, &error) == UASSET_OK);
        check_cleared_error(error);

        const uasset_custom_version_key key{0U, 0U, 0U, 0U};
        std::uint8_t found = 1U;
        std::int32_t version = 7;
        seed_stale_error(error);
        CHECK(uasset_package_find_custom_version(package, key, &found, &version, &error) ==
              UASSET_OK);
        check_cleared_error(error);
        CHECK(found == 0U);
        CHECK(version == 0);

        std::uint8_t at_least = 1U;
        seed_stale_error(error);
        CHECK(uasset_package_custom_version_at_least(package, key, 1, &at_least, &error) ==
              UASSET_OK);
        check_cleared_error(error);
        CHECK(at_least == 0U);
        uasset_package_release(package);
    }

    const std::vector<std::uint8_t> rich_fixture = test_fixtures::build_metadata_rich_package();
    seed_stale_error(error);
    uasset_package* rich =
        uasset_package_open_memory(rich_fixture.data(), rich_fixture.size(), nullptr, &error);
    CHECK(rich != nullptr);
    if (rich != nullptr) {
        seed_stale_error(error);
        const std::uint8_t* rich_data = nullptr;
        std::size_t rich_size = 0U;
        CHECK(uasset_package_get_thumbnail_payload(rich, 0U, &rich_data, &rich_size, &error) ==
              UASSET_OK);
        check_cleared_error(error);
        uasset_package_release(rich);
    }
}

} // namespace

int main() {
    test_status_and_category_names();
    test_structured_error_helpers();
    test_diagnostic_helpers();
    test_public_error_clearing_and_set_error();
    test_bounded_error_text();
    test_hook_error_mapping();
    test_bounded_error_utility();
    test_manual_error_helpers();
    if (GFailures == 0) {
        std::printf("[PASS] unit.error_reporting\n");
        return 0;
    }
    std::fprintf(stderr, "%d error reporting check(s) failed\n", GFailures);
    return 1;
}
