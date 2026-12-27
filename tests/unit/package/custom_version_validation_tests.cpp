// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

bool contains(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

constexpr std::int32_t kNegativeRevision = -1;

void test_builtin_custom_version_bounds() {
    const std::vector<libuasset::RegisteredCustomVersion>& registered =
        libuasset::registered_custom_versions();
    CHECK(!registered.empty());
    for (const libuasset::RegisteredCustomVersion& descriptor : registered) {
        if (descriptor.has_latest_supported) {
            libuasset::CustomVersionContainer negative;
            negative.set(descriptor.key, kNegativeRevision);
            libuasset::Diagnostics negative_diagnostics;
            const libuasset::Status negative_status =
                libuasset::validate_custom_version_container(negative, negative_diagnostics);
            CHECK(!negative_status.has_value());
            if (!negative_status) {
                CHECK(negative_status.error().category ==
                      libuasset::ErrorCategory::malformed_structure);
                CHECK(negative_status.error().limit == "minimum=0");
                CHECK(contains(negative_status.error().path, descriptor.name));
                const libuasset::CustomVersionContext& context =
                    negative_status.error().custom_version;
                CHECK(context.present);
                CHECK(context.key_words[0] == descriptor.key.a &&
                      context.key_words[1] == descriptor.key.b &&
                      context.key_words[2] == descriptor.key.c &&
                      context.key_words[3] == descriptor.key.d);
                CHECK(context.stored_version == kNegativeRevision);
                CHECK(context.has_allowed_bound && context.allowed_bound == 0);
            }

            libuasset::CustomVersionContainer latest;
            latest.set(descriptor.key, descriptor.latest_supported);
            libuasset::Diagnostics latest_diagnostics;
            CHECK(libuasset::validate_custom_version_container(latest, latest_diagnostics)
                      .has_value());
            CHECK(!latest_diagnostics.has_warnings());

            libuasset::CustomVersionContainer newer;
            newer.set(descriptor.key, descriptor.latest_supported + 1);
            libuasset::Diagnostics newer_diagnostics;
            const libuasset::Status newer_status =
                libuasset::validate_custom_version_container(newer, newer_diagnostics);
            CHECK(!newer_status.has_value());
            if (!newer_status) {
                CHECK(newer_status.error().category ==
                      libuasset::ErrorCategory::unsupported_version);
                CHECK(contains(newer_status.error().limit, "latest_supported="));
                const libuasset::CustomVersionContext& context =
                    newer_status.error().custom_version;
                CHECK(context.present);
                CHECK(context.key_words[0] == descriptor.key.a &&
                      context.key_words[1] == descriptor.key.b &&
                      context.key_words[2] == descriptor.key.c &&
                      context.key_words[3] == descriptor.key.d);
                CHECK(context.stored_version == descriptor.latest_supported + 1);
                CHECK(context.has_allowed_bound &&
                      context.allowed_bound == descriptor.latest_supported);
            }
        } else {
            libuasset::CustomVersionContainer signed_values;
            signed_values.set(descriptor.key, kNegativeRevision);
            libuasset::Diagnostics negative_diagnostics;
            CHECK(libuasset::validate_custom_version_container(signed_values, negative_diagnostics)
                      .has_value());
            CHECK(!negative_diagnostics.has_warnings());

            signed_values.set(descriptor.key, std::numeric_limits<std::int32_t>::max());
            libuasset::Diagnostics upper_diagnostics;
            CHECK(libuasset::validate_custom_version_container(signed_values, upper_diagnostics)
                      .has_value());
            CHECK(!upper_diagnostics.has_warnings());
        }
    }
}

void test_dynamic_registration_bounds() {
    const libuasset::Guid unbounded_key{0xC0DEC0DEU, 0x01020304U, 0x05060708U, 0x090A0B0CU};
    CHECK(libuasset::register_custom_version(unbounded_key, "SyntheticUnboundedPlugin", 0, false)
              .has_value());
    const std::optional<libuasset::RegisteredCustomVersion> unbounded =
        libuasset::find_registered_custom_version(unbounded_key);
    CHECK(unbounded.has_value());
    if (unbounded) {
        CHECK(!unbounded->has_latest_supported);
    }

    libuasset::CustomVersionContainer signed_values;
    signed_values.set(unbounded_key, std::numeric_limits<std::int32_t>::min());
    libuasset::Diagnostics diagnostics;
    CHECK(libuasset::validate_custom_version_container(signed_values, diagnostics).has_value());
    CHECK(!diagnostics.has_warnings());

    signed_values.set(unbounded_key, std::numeric_limits<std::int32_t>::max());
    libuasset::Diagnostics positive_diagnostics;
    CHECK(libuasset::validate_custom_version_container(signed_values, positive_diagnostics)
              .has_value());
    CHECK(!positive_diagnostics.has_warnings());

    const libuasset::Guid bounded_key{0x0BADF00DU, 0x11121314U, 0x15161718U, 0x191A1B1CU};
    CHECK(libuasset::register_custom_version(bounded_key, "SyntheticBoundedPlugin", 3, true)
              .has_value());
    libuasset::CustomVersionContainer bounded;
    bounded.set(bounded_key, 3);
    libuasset::Diagnostics bounded_diagnostics;
    CHECK(libuasset::validate_custom_version_container(bounded, bounded_diagnostics).has_value());
    CHECK(!bounded_diagnostics.has_warnings());

    bounded.set(bounded_key, -1);
    libuasset::Diagnostics negative_diagnostics;
    const libuasset::Status negative_status =
        libuasset::validate_custom_version_container(bounded, negative_diagnostics);
    CHECK(!negative_status.has_value());
    if (!negative_status) {
        CHECK(negative_status.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(negative_status.error().limit == "minimum=0");
        CHECK(negative_status.error().custom_version.present);
        CHECK(negative_status.error().custom_version.key_words[0] == bounded_key.a &&
              negative_status.error().custom_version.key_words[1] == bounded_key.b &&
              negative_status.error().custom_version.key_words[2] == bounded_key.c &&
              negative_status.error().custom_version.key_words[3] == bounded_key.d);
        CHECK(negative_status.error().custom_version.stored_version == -1);
        CHECK(negative_status.error().custom_version.has_allowed_bound &&
              negative_status.error().custom_version.allowed_bound == 0);
    }
}

void test_unknown_custom_version_negative_preserved() {
    const libuasset::Guid unknown{0x13572468U, 0x24681357U, 0x10203040U, 0x50607080U};
    libuasset::CustomVersionContainer container;
    container.set(unknown, -7);
    libuasset::Diagnostics diagnostics;
    CHECK(libuasset::validate_custom_version_container(container, diagnostics).has_value());
    CHECK(diagnostics.has_warnings());
    if (!diagnostics.items().empty()) {
        const libuasset::Diagnostic& diagnostic = diagnostics.items()[0];
        CHECK(diagnostic.severity == libuasset::Severity::warning);
        CHECK(contains(diagnostic.message, unknown.to_string().c_str()));
        CHECK(diagnostic.custom_version.present);
        CHECK(diagnostic.custom_version.key_words[0] == unknown.a &&
              diagnostic.custom_version.key_words[1] == unknown.b &&
              diagnostic.custom_version.key_words[2] == unknown.c &&
              diagnostic.custom_version.key_words[3] == unknown.d);
        CHECK(diagnostic.custom_version.stored_version == -7);
        CHECK(!diagnostic.custom_version.has_allowed_bound);
    }
}

void test_public_diagnostic_context_conversion() {
    const libuasset::Guid unknown{0x13572468U, 0x24681357U, 0x10203040U, 0x50607080U};
    libuasset::Diagnostics diagnostics;
    CHECK(libuasset::validate_custom_version(unknown, -7, &diagnostics).has_value());

    uasset_package handle{};
    handle.package.diagnostics = diagnostics;
    uasset_diagnostic_info info;
    std::memset(&info, 0x5A, sizeof(info));
    uasset_string category{};
    uasset_string section{};
    uasset_string message{};
    uasset_error error{};
    CHECK(uasset_package_get_diagnostic_detail(&handle, 0U, &info, &category, &section, &message,
                                               &error) == UASSET_OK);
    CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(uasset_diagnostic_info)));
    CHECK(info.severity == UASSET_SEVERITY_WARNING);
    CHECK(info.has_custom_version == 1U);
    CHECK(info.has_custom_version_bound == 0U);
    CHECK(info.custom_version_key_words[0] == unknown.a &&
          info.custom_version_key_words[1] == unknown.b &&
          info.custom_version_key_words[2] == unknown.c &&
          info.custom_version_key_words[3] == unknown.d);
    CHECK(info.custom_version_stored == -7);
    CHECK(info.custom_version_bound == 0);
    CHECK(info.custom_version_reserved[0] == 0U && info.custom_version_reserved[1] == 0U);
    uasset_string_release(&category);
    uasset_string_release(&section);
    uasset_string_release(&message);

    libuasset::Diagnostics unrelated;
    unrelated.warning(libuasset::ErrorCategory::malformed_structure, "unrelated warning",
                      "some-section");
    handle.package.diagnostics = unrelated;
    std::memset(&info, 0xA5, sizeof(info));
    category = {};
    section = {};
    message = {};
    CHECK(uasset_package_get_diagnostic_detail(&handle, 0U, &info, &category, &section, &message,
                                               &error) == UASSET_OK);
    CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(uasset_diagnostic_info)));
    CHECK(info.has_custom_version == 0U);
    CHECK(info.has_custom_version_bound == 0U);
    CHECK(info.custom_version_key_words[0] == 0U);
    CHECK(info.custom_version_key_words[1] == 0U);
    CHECK(info.custom_version_key_words[2] == 0U);
    CHECK(info.custom_version_key_words[3] == 0U);
    CHECK(info.custom_version_stored == 0);
    CHECK(info.custom_version_bound == 0);
    CHECK(info.custom_version_reserved[0] == 0U && info.custom_version_reserved[1] == 0U);
    uasset_string_release(&category);
    uasset_string_release(&section);
    uasset_string_release(&message);
}

void test_diagnostic_detail_failure_atomicity() {
    const libuasset::Guid unknown{0x13572468U, 0x24681357U, 0x10203040U, 0x50607080U};
    libuasset::Diagnostics diagnostics;
    CHECK(libuasset::validate_custom_version(unknown, -7, &diagnostics).has_value());

    uasset_package handle{};
    handle.package.diagnostics = diagnostics;
    uasset_diagnostic_info info;
    std::memset(&info, 0x5A, sizeof(info));
    const uasset_diagnostic_info before_info = info;
    char category_text[] = "category-sentinel";
    char section_text[] = "section-sentinel";
    char message_text[] = "message-sentinel";
    uasset_string category{category_text, sizeof(category_text) - 1U};
    uasset_string section{section_text, sizeof(section_text) - 1U};
    uasset_string message{message_text, sizeof(message_text) - 1U};
    const uasset_string before_category = category;
    const uasset_string before_section = section;
    const uasset_string before_message = message;
    uasset_error error{};

    CHECK(uasset_package_get_diagnostic_detail(&handle, 0U, &info, &category, &section, nullptr,
                                               &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &before_info, sizeof(info)) == 0);
    CHECK(category.data == before_category.data && category.length == before_category.length);
    CHECK(section.data == before_section.data && section.length == before_section.length);
    CHECK(message.data == before_message.data && message.length == before_message.length);

    CHECK(uasset_package_get_diagnostic_detail(&handle, 1U, &info, &category, &section, &message,
                                               &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &before_info, sizeof(info)) == 0);
    CHECK(category.data == before_category.data && category.length == before_category.length);
    CHECK(section.data == before_section.data && section.length == before_section.length);
    CHECK(message.data == before_message.data && message.length == before_message.length);

    CHECK(uasset_package_get_diagnostic_detail(nullptr, 0U, &info, &category, &section, &message,
                                               &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &before_info, sizeof(info)) == 0);
    CHECK(category.data == before_category.data && category.length == before_category.length);
    CHECK(section.data == before_section.data && section.length == before_section.length);
    CHECK(message.data == before_message.data && message.length == before_message.length);
}

} // namespace

int main() {
    test_builtin_custom_version_bounds();
    test_dynamic_registration_bounds();
    test_unknown_custom_version_negative_preserved();
    test_public_diagnostic_context_conversion();
    test_diagnostic_detail_failure_atomicity();
    if (GFailures == 0) {
        std::printf("[PASS] unit.custom_version_validation\n");
        return 0;
    }
    std::fprintf(stderr, "%d custom version validation check(s) failed\n", GFailures);
    return 1;
}
