// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/decode_context.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "api/common/c_api_internal.h"
#include "support/blueprint/blueprint_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr uasset_custom_version_key GBlueprintsKey = {0xB0D832E4U, 0x1F894F0DU, 0xACCF7EB7U,
                                                      0x36FD4AA2U};
constexpr uasset_custom_version_key GReleaseKey = {0x9C54D522U, 0xA8264FBEU, 0x94210746U,
                                                   0x61B482D0U};
constexpr uasset_custom_version_key GEditorKey = {0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU,
                                                  0x2E46BB41U};
constexpr uasset_custom_version_key GFortniteMainKey = {0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                        0x0DEAC7D6U};
constexpr uasset_custom_version_key GFortniteReleaseKey = {0xE7086368U, 0x6B234C58U, 0x84391B70U,
                                                           0x16265E91U};
constexpr uasset_custom_version_key GCoreKey = {0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
constexpr uasset_custom_version_key GWorldSettingKey = {0x1ED048F4U, 0x2F2E4C68U, 0x89D053A4U,
                                                        0xF18F102DU};

PackageOwner make_package() {
    return PackageOwner(uasset_package_create(nullptr), uasset_package_release);
}

void test_resolve_context_modern_package() {
    PackageOwner package = make_package();
    CHECK(package != nullptr);
    uasset_error error{};
    CHECK(uasset_package_declare_custom_version(package.get(), GBlueprintsKey, 10, &error) ==
          UASSET_OK);
    CHECK(uasset_package_declare_custom_version(package.get(), GReleaseKey, 32, &error) ==
          UASSET_OK);
    CHECK(uasset_package_declare_custom_version(package.get(), GEditorKey, 40, &error) ==
          UASSET_OK);
    CHECK(uasset_package_declare_custom_version(package.get(), GFortniteMainKey, 273, &error) ==
          UASSET_OK);
    CHECK(uasset_package_declare_custom_version(package.get(), GFortniteReleaseKey, 20, &error) ==
          UASSET_OK);
    CHECK(uasset_package_declare_custom_version(package.get(), GCoreKey, 4, &error) == UASSET_OK);
    CHECK(uasset_package_declare_custom_version(package.get(), GWorldSettingKey, 1, &error) ==
          UASSET_OK);

    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = 1018;
    package->package.summary.versions.ue5_field_present = true;
    package->package.summary.byte_swapped = false;
    package->package.byte_swapped = false;

    uasset_decode_context context{};
    uint8_t complete = 1U;
    CHECK(uasset_package_resolve_decode_context(package.get(), &context, &complete, &error) ==
          UASSET_OK);
    CHECK(context.struct_size == sizeof(context));
    CHECK(context.swapped == 0U);
    CHECK(context.file_version_ue4 == 522 && context.has_file_version_ue4 == 1U);
    CHECK(context.file_version_ue5 == 1018 && context.has_file_version_ue5 == 1U);
    CHECK(context.has_editor_only_data == 1U);
    CHECK(context.blueprints_object_version == 10 && context.has_blueprints_object_version == 1U);
    CHECK(context.release_object_version == 32 && context.has_release_object_version == 1U);
    CHECK(context.editor_object_version == 40 && context.has_editor_object_version == 1U);
    CHECK(context.fortnite_main_branch_version == 273 &&
          context.has_fortnite_main_branch_version == 1U);
    CHECK(context.fortnite_release_branch_version == 20 &&
          context.has_fortnite_release_branch_version == 1U);
    CHECK(context.core_object_version == 4 && context.has_core_object_version == 1U);
    CHECK(context.world_setting_version == 1 && context.has_world_setting_version == 1U);
    /* Non-authoritative GUID streams are never guessed. */
    CHECK(context.has_framework_object_version == 0U && context.framework_object_version == 0);
    CHECK(context.has_ue5_main_stream_version == 0U && context.ue5_main_stream_version == 0);
    CHECK(context.has_ue5_release_stream_version == 0U && context.ue5_release_stream_version == 0);
    CHECK(context.has_fortnite_season_branch_version == 0U);
    CHECK(context.has_ue5_special_project_version == 0U);
    CHECK(complete == 0U);

    uint32_t missing = 0U;
    CHECK(uasset_decode_context_find_missing(&context, &missing, &error) == UASSET_OK);
    CHECK(missing == static_cast<uint32_t>(UASSET_DECODE_CONTEXT_MISSING_FRAMEWORK_OBJECT_VERSION));

    /* Swapped byte order is reflected in the context. */
    package->package.summary.byte_swapped = true;
    package->package.byte_swapped = true;
    CHECK(uasset_package_resolve_decode_context(package.get(), &context, &complete, &error) ==
          UASSET_OK);
    CHECK(context.swapped == 1U);

    /* Fill the spec-blocked streams to make the context complete. */
    context.has_framework_object_version = 1U;
    context.framework_object_version = 37;
    context.has_ue5_main_stream_version = 1U;
    context.ue5_main_stream_version = 50;
    context.has_ue5_release_stream_version = 1U;
    context.ue5_release_stream_version = 36;
    context.has_fortnite_season_branch_version = 1U;
    context.fortnite_season_branch_version = 11;
    context.has_ue5_special_project_version = 1U;
    context.ue5_special_project_version = 5;
    CHECK(uasset_decode_context_find_missing(&context, &missing, &error) == UASSET_OK);
    CHECK(missing == static_cast<uint32_t>(UASSET_DECODE_CONTEXT_MISSING_NONE));
}

void test_resolve_context_missing_order_and_args() {
    PackageOwner package = make_package();
    CHECK(package != nullptr);
    uasset_error error{};
    uasset_decode_context context{};
    uint8_t complete = 1U;
    CHECK(uasset_package_resolve_decode_context(package.get(), &context, &complete, &error) ==
          UASSET_OK);
    /* Newly created package has defaults; no declared custom versions. */
    CHECK(context.has_blueprints_object_version == 0U);
    CHECK(context.has_editor_only_data == 1U);
    uint32_t missing = 0U;
    CHECK(uasset_decode_context_find_missing(&context, &missing, &error) == UASSET_OK);
    CHECK(missing ==
          static_cast<uint32_t>(UASSET_DECODE_CONTEXT_MISSING_BLUEPRINTS_OBJECT_VERSION));

    uasset_decode_context sentinel{};
    std::memset(&sentinel, 0x5A, sizeof(sentinel));
    const uasset_decode_context before = sentinel;
    CHECK(uasset_package_resolve_decode_context(nullptr, &sentinel, &complete, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    CHECK(uasset_package_resolve_decode_context(package.get(), nullptr, &complete, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_decode_context(package.get(), &sentinel, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_decode_context_find_missing(nullptr, &missing, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_decode_context_find_missing(&context, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    /* Filtered packages derive has_editor_only_data = 0 from flags. */
    package->package.summary.package_flags = (1U << 31);
    CHECK(uasset_package_resolve_decode_context(package.get(), &context, &complete, &error) ==
          UASSET_OK);
    CHECK(context.has_editor_only_data == 0U);
}

void test_derive_context_validation_and_ue5_presence() {
    PackageOwner package = make_package();
    CHECK(package != nullptr);
    uasset_error error{};
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = 0;
    package->package.summary.versions.ue5_field_present = false;
    uasset_decode_context context{};
    uint8_t complete = 1U;
    CHECK(uasset_package_resolve_decode_context(package.get(), &context, &complete, &error) ==
          UASSET_OK);
    CHECK(context.has_file_version_ue4 == 1U);
    CHECK(context.has_file_version_ue5 == 0U);

    /* Undersized struct_size and out-of-range flags are rejected, output unchanged. */
    uasset_decode_context bad = context;
    bad.struct_size = static_cast<uint32_t>(sizeof(bad) - 4U);
    bad.has_blueprints_object_version = 1U;
    uint32_t missing = 77U;
    CHECK(uasset_decode_context_find_missing(&bad, &missing, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(missing == 77U);
    bad = context;
    bad.has_blueprints_object_version = 2U;
    CHECK(uasset_decode_context_find_missing(&bad, &missing, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(missing == 77U);
    bad = context;
    bad.has_file_version_ue4 = 9U;
    CHECK(uasset_decode_context_find_missing(&bad, &missing, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(missing == 77U);
    bad = context;
    bad.struct_size = 0U;
    CHECK(uasset_decode_context_find_missing(&bad, &missing, &error) == UASSET_OK);
    CHECK(missing ==
          static_cast<uint32_t>(UASSET_DECODE_CONTEXT_MISSING_BLUEPRINTS_OBJECT_VERSION));

    /* A context missing has_file_version_ue4 fails conversion naming that stream. */
    uasset_blueprint_format out{};
    std::memset(&out, 0x5A, sizeof(out));
    const uasset_blueprint_format before = out;
    uasset_decode_context no_ue4 = context;
    no_ue4.has_file_version_ue4 = 0U;
    CHECK(uasset_decode_context_to_blueprint_format(&no_ue4, &out, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(std::memcmp(&out, &before, sizeof(out)) == 0);
    CHECK(std::string(error.message).find("file_version_ue4") != std::string::npos);
}

void test_context_to_blueprint_format_missing_stream() {
    PackageOwner package = make_package();
    CHECK(package != nullptr);
    uasset_error error{};
    CHECK(uasset_package_declare_custom_version(package.get(), GBlueprintsKey, 10, &error) ==
          UASSET_OK);
    CHECK(uasset_package_declare_custom_version(package.get(), GReleaseKey, 32, &error) ==
          UASSET_OK);

    uasset_decode_context context{};
    uint8_t complete = 0U;
    CHECK(uasset_package_resolve_decode_context(package.get(), &context, &complete, &error) ==
          UASSET_OK);
    uasset_blueprint_format out{};
    std::memset(&out, 0x5A, sizeof(out));
    uasset_blueprint_format before = out;
    /* First missing stream is framework_object_version; out stays unchanged. */
    CHECK(uasset_decode_context_to_blueprint_format(&context, &out, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(std::memcmp(&out, &before, sizeof(out)) == 0);
    CHECK(error.code == UASSET_ERROR_SCHEMA_UNRESOLVED &&
          std::string(error.message).find("framework_object_version") != std::string::npos);
    CHECK(error.no_output == 1U);

    /* Supply streams in missing-detection order. */
    context.has_framework_object_version = 1U;
    context.framework_object_version = 37;
    CHECK(uasset_decode_context_to_blueprint_format(&context, &out, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(std::string(error.message).find("ue5_main_stream_version") != std::string::npos);
    CHECK(std::memcmp(&out, &before, sizeof(out)) == 0);
    context.has_ue5_main_stream_version = 1U;
    context.ue5_main_stream_version = 50;
    CHECK(uasset_decode_context_to_blueprint_format(&context, &out, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(std::string(error.message).find("ue5_release_stream_version") != std::string::npos);
    context.has_ue5_release_stream_version = 1U;
    context.ue5_release_stream_version = 36;
    context.swapped = 1U;
    CHECK(uasset_decode_context_to_blueprint_format(&context, &out, &error) == UASSET_OK);
    CHECK(out.struct_size == sizeof(out));
    CHECK(out.swapped == 1U);
    CHECK(out.file_version_ue4 == context.file_version_ue4);
    CHECK(out.blueprints_object_version == 10);
    CHECK(out.framework_object_version == 37);
    CHECK(out.release_object_version == 32);
    CHECK(out.ue5_main_stream_version == 50);
    CHECK(out.ue5_release_stream_version == 36);
    CHECK(out.has_editor_only_data == 1U);

    /* Invalid context header and non-boolean flags are rejected. */
    std::memcpy(&before, &out, sizeof(out));
    uasset_decode_context bad = context;
    bad.struct_size = static_cast<uint32_t>(sizeof(bad) - 1U);
    CHECK(uasset_decode_context_to_blueprint_format(&bad, &out, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&out, &before, sizeof(out)) == 0);
    bad = context;
    bad.swapped = 2U;
    CHECK(uasset_decode_context_to_blueprint_format(&bad, &out, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    bad = context;
    bad.has_editor_only_data = 2U;
    CHECK(uasset_decode_context_to_blueprint_format(&bad, &out, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    bad = context;
    bad.has_ue5_main_stream_version = 2U;
    CHECK(uasset_decode_context_to_blueprint_format(&bad, &out, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&out, &before, sizeof(out)) == 0);
    bad = context;
    bad.struct_size = 0U;
    CHECK(uasset_decode_context_to_blueprint_format(&bad, &out, &error) == UASSET_OK);

    /* Package wrapper reports the first missing stream and leaves out unchanged. */
    uasset_blueprint_format missing_out{};
    std::memset(&missing_out, 0x5A, sizeof(missing_out));
    const uasset_blueprint_format missing_before = missing_out;
    CHECK(uasset_package_blueprint_format(package.get(), &missing_out, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(std::memcmp(&missing_out, &missing_before, sizeof(missing_out)) == 0);
    CHECK(std::string(error.message).find("framework_object_version") != std::string::npos);
    CHECK(error.no_output == 1U);
    CHECK(uasset_package_blueprint_format(nullptr, &missing_out, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_blueprint_format(package.get(), nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_derived_blueprint_format_decodes_fixture_pin_type() {
    blueprint_fixture_pkg fixture;
    CHECK(blueprint_fixture_setup_package(&fixture) != 0);
    fixture.package->package.summary.byte_swapped = false;
    fixture.package->package.byte_swapped = false;
    uasset_error error{};
    CHECK(uasset_package_declare_custom_version(fixture.package, GBlueprintsKey, 10, &error) ==
          UASSET_OK);
    CHECK(uasset_package_declare_custom_version(fixture.package, GReleaseKey, 32, &error) ==
          UASSET_OK);

    /* A package-derived format is unresolved (fail-closed) for this package. */
    uasset_blueprint_format format{};
    CHECK(uasset_package_blueprint_format(fixture.package, &format, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    /* The explicit format supplies the streams the package resolver cannot know. */
    format.struct_size = sizeof(format);
    format.file_version_ue4 = fixture.package->package.summary.versions.ue4;
    format.blueprints_object_version = 10;
    format.framework_object_version = 31;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    CHECK(format.struct_size == sizeof(format));
    CHECK(format.swapped == 0U);
    CHECK(format.file_version_ue4 == 522);
    CHECK(format.blueprints_object_version == 10);
    CHECK(format.framework_object_version == 31);
    CHECK(format.release_object_version == 32);
    CHECK(format.ue5_main_stream_version == 50);
    CHECK(format.ue5_release_stream_version == 36);
    CHECK(format.has_editor_only_data == 1U);

    /* A minimal FName-category pin type encodes and decodes with the explicit format. */
    uasset_blueprint_pin_type_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.pin_category.index = static_cast<int32_t>(fixture.n_interface);
    desc.pin_sub_category.index = static_cast<int32_t>(fixture.n_interface);
    uint8_t* encoded = nullptr;
    size_t encoded_size = 0U;
    CHECK(uasset_blueprint_encode_pin_type(fixture.package, &desc, &format, &encoded, &encoded_size,
                                           &error) == UASSET_OK);
    if (encoded != nullptr) {
        uasset_blueprint_pin_type pin_type{};
        size_t consumed = 0U;
        CHECK(uasset_blueprint_decode_pin_type(fixture.package, encoded, encoded_size, &format,
                                               &pin_type, &consumed, &error) == UASSET_OK);
        CHECK(consumed == encoded_size);
        uasset_blueprint_pin_type_release(&pin_type);
        uasset_buffer_release(encoded);
    }
    blueprint_fixture_release_package(&fixture);
}

} // namespace

int main() {
    test_resolve_context_modern_package();
    test_resolve_context_missing_order_and_args();
    test_derive_context_validation_and_ue5_presence();
    test_context_to_blueprint_format_missing_stream();
    test_derived_blueprint_format_decodes_fixture_pin_type();
    if (GFailures == 0) {
        std::printf("[PASS] unit.package.decode_context\n");
        return 0;
    }
    std::fprintf(stderr, "%d decode context check(s) failed\n", GFailures);
    return 1;
}
