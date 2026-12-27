// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/stream.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/property/tagged_reconstruction_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::uint32_t kUnknownFlagBit = 0x04000000U;
constexpr std::uint32_t kSentinelIndex = 0xDEADBEEFU;

void set_stale_error(uasset_error& error) {
    uasset_error_clear(&error);
    error.code = UASSET_ERROR_IO;
    error.severity = UASSET_SEVERITY_ERROR;
    std::strcpy(error.category, "stale-category");
    std::strcpy(error.message, "stale message");
    std::strcpy(error.section, "stale-section");
    error.no_output = 0U;
    error.has_offset = 1U;
    error.offset = 17U;
}

void check_error(const uasset_error& error, uasset_status expected) {
    CHECK(error.code == expected);
    CHECK(error.severity == UASSET_SEVERITY_ERROR);
    CHECK(error.category[0] != '\0');
    CHECK(error.message[0] != '\0');
    CHECK(error.no_output == 1U);
}

std::vector<std::uint8_t> write_bytes(uasset_package* package,
                                      const uasset_write_options* options = nullptr) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    const uasset_status status =
        uasset_package_write_memory(package, options, &data, &size, &error);
    if (status != UASSET_OK) {
        std::fprintf(stderr, "write_bytes failed: status=%d message=%s\n", static_cast<int>(status),
                     error.message);
    }
    CHECK(status == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    std::vector<std::uint8_t> bytes;
    if (status == UASSET_OK && data != nullptr) {
        bytes.assign(data, data + size);
    }
    uasset_buffer_release(data);
    return bytes;
}

std::string name_at(uasset_package* package, std::uint32_t index) {
    uasset_string value{};
    uasset_error error{};
    CHECK(uasset_package_get_name(package, index, &value, &error) == UASSET_OK);
    std::string result;
    if (value.data != nullptr) {
        result.assign(value.data, value.length);
    }
    uasset_string_release(&value);
    return result;
}

recon_bytes fixture_body(bool swapped, const char* text) {
    const recon_bytes value = re_nested_value(text, swapped ? 1 : 0);
    return re_export(&value, swapped ? 1 : 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
}

/** Builds a canonical single-export package and returns its serialized bytes. */
std::vector<std::uint8_t> build_canonical_package(bool swapped) {
    uasset_error error{};
    PackageOwner created(uasset_package_create(&error), uasset_package_release);
    CHECK(created != nullptr);
    if (created == nullptr) {
        return {};
    }
    created->package.byte_swapped = swapped;
    created->package.summary.byte_swapped = swapped;
    const recon_bytes body = fixture_body(swapped, "Asset");
    CHECK(re_add_exports(created.get(), &body, nullptr, 0U) == UASSET_OK);
    return write_bytes(created.get());
}

void test_loaded_table_appends(bool swapped, const char* label) {
    std::vector<std::uint8_t> bytes = build_canonical_package(swapped);
    if (bytes.empty()) {
        return;
    }
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::uint32_t names_before = uasset_package_name_count(package.get());
    const std::uint32_t imports_before = uasset_package_import_count(package.get());
    const std::uint32_t exports_before = uasset_package_export_count(package.get());
    const std::vector<std::uint8_t> baseline = write_bytes(package.get());

    /* Unsafe import references are refused atomically. */
    uasset_import_info bad_import{};
    bad_import.class_package.index = 0;
    bad_import.class_name.index = 0;
    bad_import.object_name.index = 999U;
    std::uint32_t index = kSentinelIndex;
    set_stale_error(error);
    CHECK(uasset_package_add_import(package.get(), &bad_import, &index, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    check_error(error, UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(index == kSentinelIndex);
    CHECK(uasset_package_import_count(package.get()) == imports_before);
    CHECK(write_bytes(package.get()) == baseline);

    /* Unproved opaque export bytes are refused atomically. */
    const std::uint8_t opaque[2] = {0x7FU, 0x11U};
    uasset_export_info unproved{};
    unproved.class_index = -2;
    unproved.object_name.index = 5;
    unproved.first_export_dependency = -1;
    set_stale_error(error);
    CHECK(uasset_package_add_export(package.get(), &unproved, opaque, sizeof(opaque), &index,
                                    &error) == UASSET_ERROR_PRESERVATION);
    check_error(error, UASSET_ERROR_PRESERVATION);
    CHECK(index == kSentinelIndex);
    CHECK(uasset_package_export_count(package.get()) == exports_before);
    CHECK(write_bytes(package.get()) == baseline);

    uasset_package_details details_before{};
    set_stale_error(error);
    CHECK(uasset_package_get_details(package.get(), &details_before, &error) == UASSET_OK);
    const char* const appended = "LoadedHeaderOnlyAppendName";
    std::uint32_t appended_index = kSentinelIndex;
    set_stale_error(error);
    CHECK(uasset_package_add_name(package.get(), appended, &appended_index, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(appended_index == names_before);
    CHECK(uasset_package_name_count(package.get()) == names_before + 1U);
    CHECK(name_at(package.get(), appended_index) == appended);

    std::uint32_t duplicate_index = kSentinelIndex;
    set_stale_error(error);
    CHECK(uasset_package_add_name(package.get(), appended, &duplicate_index, &error) == UASSET_OK);
    CHECK(duplicate_index == appended_index);
    CHECK(uasset_package_name_count(package.get()) == names_before + 1U);

    std::uint32_t invalid_index = kSentinelIndex;
    set_stale_error(error);
    CHECK(uasset_package_add_name(package.get(), "\xFF\xFE", &invalid_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(invalid_index == kSentinelIndex);
    CHECK(uasset_package_name_count(package.get()) == names_before + 1U);

    /* Safe canonical loaded import append. */
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 3;
    import.outer_index = -1;
    import.object_name.index = appended_index;
    std::uint32_t import_index = kSentinelIndex;
    set_stale_error(error);
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(import_index == imports_before);
    CHECK(uasset_package_import_count(package.get()) == imports_before + 1U);

    /* Canonical offset-independent UObject export append under proof. */
    const recon_bytes proved = fixture_body(swapped, "Appended");
    uasset_export_info export_info{};
    export_info.class_index = -2;
    export_info.object_name.index = appended_index;
    export_info.first_export_dependency = -1;
    export_info.script_serialization_end_offset = static_cast<std::int64_t>(proved.script_end);
    std::uint32_t export_index = kSentinelIndex;
    set_stale_error(error);
    CHECK(uasset_package_add_export(package.get(), &export_info, proved.data, proved.size,
                                    &export_index, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(export_index == exports_before);
    CHECK(uasset_package_export_count(package.get()) == exports_before + 1U);

    std::uint8_t* serialized = nullptr;
    std::size_t serialized_size = 0U;
    set_stale_error(error);
    CHECK(uasset_package_write_memory(package.get(), nullptr, &serialized, &serialized_size,
                                      &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(serialized != nullptr && serialized_size > 0U);
    if (serialized != nullptr && serialized_size > 0U) {
        PackageOwner reopened(
            uasset_package_open_memory(serialized, serialized_size, nullptr, &error),
            uasset_package_release);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            CHECK(uasset_package_name_count(reopened.get()) == names_before + 1U);
            CHECK(name_at(reopened.get(), appended_index) == appended);
            CHECK(uasset_package_import_count(reopened.get()) == imports_before + 1U);
            CHECK(uasset_package_export_count(reopened.get()) == exports_before + 1U);
            uasset_import_info reread_import{};
            CHECK(uasset_package_get_import(reopened.get(), import_index, &reread_import, &error) ==
                  UASSET_OK);
            CHECK(reread_import.outer_index == -1);
            uasset_export_info reread_export{};
            CHECK(uasset_package_get_export(reopened.get(), export_index, &reread_export, &error) ==
                  UASSET_OK);
            CHECK(reread_export.script_serialization_end_offset ==
                  static_cast<std::int64_t>(proved.script_end));
            const std::uint8_t* payload = nullptr;
            std::size_t payload_size = 0U;
            CHECK(uasset_package_get_export_payload(reopened.get(), export_index, &payload,
                                                    &payload_size, &error) == UASSET_OK);
            CHECK(payload_size == proved.size);
            CHECK(payload != nullptr && std::equal(payload, payload + payload_size, proved.data));
            uasset_package_details details_after{};
            CHECK(uasset_package_get_details(reopened.get(), &details_after, &error) == UASSET_OK);
            CHECK(details_after.names_referenced_from_export_data_count >= 0);
            const std::uint32_t referenced_after =
                static_cast<std::uint32_t>(details_after.names_referenced_from_export_data_count);
            const std::uint32_t referenced_before =
                static_cast<std::uint32_t>(details_before.names_referenced_from_export_data_count);
            CHECK(referenced_after >= static_cast<std::uint32_t>(appended_index + 1U));
            CHECK(referenced_after <= uasset_package_name_count(reopened.get()));
            CHECK(referenced_after >= referenced_before);
        }
    }
    uasset_buffer_release(serialized);
    (void)label;
}

void test_set_export_payload_contract(bool swapped, const char* label) {
    const recon_bytes original_body = fixture_body(swapped, "Asset");
    const recon_bytes replacement_body = fixture_body(swapped, "Other");
    if (original_body.size != replacement_body.size) {
        CHECK(false);
        return;
    }
    std::vector<std::uint8_t> bytes = build_canonical_package(swapped);
    if (bytes.empty()) {
        return;
    }
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr || uasset_package_export_count(package.get()) == 0U) {
        return;
    }
    uasset_export_info before{};
    CHECK(uasset_package_get_export(package.get(), 0U, &before, &error) == UASSET_OK);
    const std::vector<std::uint8_t> baseline = write_bytes(package.get());
    const std::uint8_t small[2] = {0x7FU, 0x11U};

    auto expect_unchanged = [&](uasset_status expected) {
        uasset_export_info after{};
        CHECK(uasset_package_get_export(package.get(), 0U, &after, nullptr) == UASSET_OK);
        CHECK(after.serial_size == before.serial_size);
        CHECK(write_bytes(package.get()) == baseline);
        CHECK(expected != UASSET_OK);
    };

    set_stale_error(error);
    CHECK(uasset_package_set_export_payload(package.get(), 0U, nullptr, 1U, 0, 0, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    expect_unchanged(UASSET_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(uasset_package_set_export_payload(package.get(), UINT32_MAX, small, sizeof(small), 0, 0,
                                            &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    expect_unchanged(UASSET_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(uasset_package_set_export_payload(package.get(), 0U, small, sizeof(small), 1, 0,
                                            &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    expect_unchanged(UASSET_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(uasset_package_set_export_payload(package.get(), 0U, small, sizeof(small), 0, 3,
                                            &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    expect_unchanged(UASSET_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(uasset_package_set_export_payload(
              package.get(), 0U, replacement_body.data, replacement_body.size, 0,
              static_cast<std::int64_t>(replacement_body.script_end), &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);

    std::uint8_t* serialized = nullptr;
    std::size_t serialized_size = 0U;
    set_stale_error(error);
    CHECK(uasset_package_write_memory(package.get(), nullptr, &serialized, &serialized_size,
                                      &error) == UASSET_OK);
    if (serialized != nullptr) {
        PackageOwner reopened(
            uasset_package_open_memory(serialized, serialized_size, nullptr, &error),
            uasset_package_release);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            const std::uint8_t* payload = nullptr;
            std::size_t payload_size = 0U;
            CHECK(uasset_package_get_export_payload(reopened.get(), 0U, &payload, &payload_size,
                                                    nullptr) == UASSET_OK);
            CHECK(payload_size == replacement_body.size);
            CHECK(payload != nullptr &&
                  std::equal(payload, payload + payload_size, replacement_body.data));
        }
    }
    uasset_buffer_release(serialized);

    const std::vector<std::uint8_t> after_success = write_bytes(package.get());
    set_stale_error(error);
    CHECK(uasset_package_set_export_payload(package.get(), 0U, nullptr, 0U, 1, 0, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(write_bytes(package.get()) == after_success);
    (void)label;
}

void test_package_flags_contract(bool swapped, const char* label) {
    std::vector<std::uint8_t> bytes = build_canonical_package(swapped);
    if (bytes.empty()) {
        return;
    }
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::vector<std::uint8_t> baseline = write_bytes(package.get());

    set_stale_error(error);
    CHECK(uasset_package_set_package_flags(package.get(), 0x00000200U, &error) ==
          UASSET_ERROR_UNSUPPORTED_COOKED);
    check_error(error, UASSET_ERROR_UNSUPPORTED_COOKED);
    CHECK(write_bytes(package.get()) == baseline);

    set_stale_error(error);
    CHECK(uasset_package_set_package_flags(package.get(), 0x00002000U, &error) ==
          UASSET_ERROR_UNSUPPORTED_UNVERSIONED);
    check_error(error, UASSET_ERROR_UNSUPPORTED_UNVERSIONED);
    CHECK(write_bytes(package.get()) == baseline);

    set_stale_error(error);
    CHECK(uasset_package_set_package_flags(package.get(), 0x00000000U, &error) == UASSET_OK);

    const std::uint32_t requested = 0x00004000U | 0x00000001U | 0x00008000U | kUnknownFlagBit;
    set_stale_error(error);
    CHECK(uasset_package_set_package_flags(package.get(), requested, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    uasset_package_info info{};
    CHECK(uasset_package_get_info(package.get(), &info, &error) == UASSET_OK);
    CHECK(info.package_flags == requested);
    CHECK(info.effective_package_flags == (requested & ~0x00008001U));

    std::uint8_t* serialized = nullptr;
    std::size_t serialized_size = 0U;
    CHECK(uasset_package_write_memory(package.get(), nullptr, &serialized, &serialized_size,
                                      &error) == UASSET_OK);
    if (serialized != nullptr) {
        PackageOwner reopened(
            uasset_package_open_memory(serialized, serialized_size, nullptr, &error),
            uasset_package_release);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            uasset_package_info reloaded{};
            CHECK(uasset_package_get_info(reopened.get(), &reloaded, &error) == UASSET_OK);
            CHECK(reloaded.package_flags == (requested & ~0x00008001U));
            CHECK(reloaded.effective_package_flags == reloaded.package_flags);
        }
    }
    uasset_buffer_release(serialized);
    (void)label;
}

void test_write_options_and_file_contract(bool swapped, const char* label) {
    std::vector<std::uint8_t> bytes = build_canonical_package(swapped);
    if (bytes.empty()) {
        return;
    }
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::uint8_t sentinel = 0x5AU;
    std::uint8_t* output = &sentinel;
    std::size_t output_size = 4321U;

    uasset_write_options options{};
    uasset_write_options_init(&options);
    options.struct_size = sizeof(uasset_write_options) - 1U;
    set_stale_error(error);
    CHECK(uasset_package_write_memory(package.get(), &options, &output, &output_size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(output == &sentinel && output_size == 4321U);

    options = uasset_write_options{};
    options.struct_size = sizeof(uasset_write_options);
    options.reserved[0] = 1U;
    output = &sentinel;
    output_size = 4321U;
    set_stale_error(error);
    CHECK(uasset_package_write_memory(package.get(), &options, &output, &output_size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(output == &sentinel && output_size == 4321U);

    struct StreamState {
        unsigned calls = 0U;
        std::size_t written = 0U;
    };
    StreamState state{};
    const uasset_write_callbacks callbacks{sizeof(uasset_write_callbacks), &state,
                                           [](void* user, const std::uint8_t*, std::size_t size) {
                                               StreamState* stream =
                                                   static_cast<StreamState*>(user);
                                               ++stream->calls;
                                               stream->written = size;
                                               return 0;
                                           }};
    set_stale_error(error);
    CHECK(uasset_package_write_stream(package.get(), &callbacks, &options, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(state.calls == 0U && state.written == 0U);

    options = uasset_write_options{};
    options.struct_size = 0U;
    set_stale_error(error);
    CHECK(uasset_package_write_memory(package.get(), &options, &output, &output_size, &error) ==
          UASSET_OK);
    CHECK(output != &sentinel && output_size > 0U);
    uasset_buffer_release(output);

    output = &sentinel;
    output_size = 4321U;
    set_stale_error(error);
    CHECK(uasset_package_write_stream(package.get(), &callbacks, nullptr, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(state.calls == 1U && state.written > 0U);

    output = &sentinel;
    output_size = 4321U;
    options = uasset_write_options{};
    uasset_write_options_init(&options);
    options.verify_after_write = 1U;
    options.verify_saved_hash = 1U;
    set_stale_error(error);
    CHECK(uasset_package_write_memory(package.get(), &options, &output, &output_size, &error) ==
          UASSET_OK);
    CHECK(output != &sentinel && output_size > 0U);
    uasset_buffer_release(output);

    set_stale_error(error);
    CHECK(uasset_package_write_file(package.get(), "", nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    (void)label;
}

void test_created_package_append_contract() {
    uasset_error error{};
    PackageOwner package(uasset_package_create(&error), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::uint32_t initial_names = uasset_package_name_count(package.get());
    std::uint32_t index = kSentinelIndex;
    set_stale_error(error);
    CHECK(uasset_package_add_name(package.get(), "Asset", &index, &error) == UASSET_OK);
    CHECK(index == initial_names);
    CHECK(uasset_package_name_count(package.get()) == initial_names + 1U);

    const std::uint32_t duplicate = index;
    set_stale_error(error);
    CHECK(uasset_package_add_name(package.get(), "Asset", &index, &error) == UASSET_OK);
    CHECK(index == duplicate);
    CHECK(uasset_package_name_count(package.get()) == initial_names + 1U);

    uasset_export_info export_info{};
    export_info.object_name.index = static_cast<std::int32_t>(duplicate);
    export_info.first_export_dependency = -1;
    export_info.template_index = 1;
    set_stale_error(error);
    CHECK(uasset_package_add_export(package.get(), &export_info, nullptr, 0U, &index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(index == duplicate);
    CHECK(uasset_package_export_count(package.get()) == 0U);
}

} // namespace

int main() {
    const bool swapped_values[] = {false, true};
    const char* const labels[] = {"little", "swapped"};
    for (std::size_t index = 0U; index < 2U; ++index) {
        test_loaded_table_appends(swapped_values[index], labels[index]);
        test_set_export_payload_contract(swapped_values[index], labels[index]);
        test_package_flags_contract(swapped_values[index], labels[index]);
        test_write_options_and_file_contract(swapped_values[index], labels[index]);
    }
    test_created_package_append_contract();
    if (GFailures == 0) {
        std::printf("[PASS] unit.c_api_loaded_mutation_contract\n");
        return 0;
    }
    std::fprintf(stderr, "%d loaded mutation contract check(s) failed\n", GFailures);
    return 1;
}
