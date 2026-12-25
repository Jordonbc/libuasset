#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/stream.h>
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

using PackageOwner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;

constexpr std::uint32_t kUnknownFlagBit = 0x04000000U;
constexpr std::uint32_t kSentinelIndex = 0xDEADBEEFU;

void set_stale_error(lu_error& error) {
    lu_error_clear(&error);
    error.code = LU_ERROR_IO;
    error.severity = LU_SEVERITY_ERROR;
    std::strcpy(error.category, "stale-category");
    std::strcpy(error.message, "stale message");
    std::strcpy(error.section, "stale-section");
    error.no_output = 0U;
    error.has_offset = 1U;
    error.offset = 17U;
}

void check_error(const lu_error& error, lu_status expected) {
    CHECK(error.code == expected);
    CHECK(error.severity == LU_SEVERITY_ERROR);
    CHECK(error.category[0] != '\0');
    CHECK(error.message[0] != '\0');
    CHECK(error.no_output == 1U);
}

std::vector<std::uint8_t> write_bytes(lu_package* package,
                                      const lu_write_options* options = nullptr) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    lu_error error{};
    const lu_status status = lu_package_write_memory(package, options, &data, &size, &error);
    if (status != LU_OK) {
        std::fprintf(stderr, "write_bytes failed: status=%d message=%s\n", static_cast<int>(status),
                     error.message);
    }
    CHECK(status == LU_OK);
    CHECK(error.code == LU_OK);
    std::vector<std::uint8_t> bytes;
    if (status == LU_OK && data != nullptr) {
        bytes.assign(data, data + size);
    }
    lu_buffer_release(data);
    return bytes;
}

std::string name_at(lu_package* package, std::uint32_t index) {
    lu_string value{};
    lu_error error{};
    CHECK(lu_package_get_name(package, index, &value, &error) == LU_OK);
    std::string result;
    if (value.data != nullptr) {
        result.assign(value.data, value.length);
    }
    lu_string_release(&value);
    return result;
}

recon_bytes fixture_body(bool swapped, const char* text) {
    const recon_bytes value = re_nested_value(text, swapped ? 1 : 0);
    return re_export(&value, swapped ? 1 : 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
}

/** Builds a canonical single-export package and returns its serialized bytes. */
std::vector<std::uint8_t> build_canonical_package(bool swapped) {
    lu_error error{};
    PackageOwner created(lu_package_create(&error), lu_package_release);
    CHECK(created != nullptr);
    if (created == nullptr) {
        return {};
    }
    created->package.byte_swapped = swapped;
    created->package.summary.byte_swapped = swapped;
    const recon_bytes body = fixture_body(swapped, "Asset");
    CHECK(re_add_exports(created.get(), &body, nullptr, 0U) == LU_OK);
    return write_bytes(created.get());
}

void test_loaded_table_appends(bool swapped, const char* label) {
    std::vector<std::uint8_t> bytes = build_canonical_package(swapped);
    if (bytes.empty()) {
        return;
    }
    lu_error error{};
    PackageOwner package(lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         lu_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::uint32_t names_before = lu_package_name_count(package.get());
    const std::uint32_t imports_before = lu_package_import_count(package.get());
    const std::uint32_t exports_before = lu_package_export_count(package.get());
    const std::vector<std::uint8_t> baseline = write_bytes(package.get());

    /* Unsafe import references are refused atomically. */
    lu_import_info bad_import{};
    bad_import.class_package.index = 0;
    bad_import.class_name.index = 0;
    bad_import.object_name.index = 999U;
    std::uint32_t index = kSentinelIndex;
    set_stale_error(error);
    CHECK(lu_package_add_import(package.get(), &bad_import, &index, &error) ==
          LU_ERROR_MALFORMED_STRUCTURE);
    check_error(error, LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(index == kSentinelIndex);
    CHECK(lu_package_import_count(package.get()) == imports_before);
    CHECK(write_bytes(package.get()) == baseline);

    /* Unproved opaque export bytes are refused atomically. */
    const std::uint8_t opaque[2] = {0x7FU, 0x11U};
    lu_export_info unproved{};
    unproved.class_index = -2;
    unproved.object_name.index = 5;
    unproved.first_export_dependency = -1;
    set_stale_error(error);
    CHECK(lu_package_add_export(package.get(), &unproved, opaque, sizeof(opaque), &index, &error) ==
          LU_ERROR_PRESERVATION);
    check_error(error, LU_ERROR_PRESERVATION);
    CHECK(index == kSentinelIndex);
    CHECK(lu_package_export_count(package.get()) == exports_before);
    CHECK(write_bytes(package.get()) == baseline);

    lu_package_details details_before{};
    set_stale_error(error);
    CHECK(lu_package_get_details(package.get(), &details_before, &error) == LU_OK);
    const char* const appended = "LoadedHeaderOnlyAppendName";
    std::uint32_t appended_index = kSentinelIndex;
    set_stale_error(error);
    CHECK(lu_package_add_name(package.get(), appended, &appended_index, &error) == LU_OK);
    CHECK(error.code == LU_OK);
    CHECK(appended_index == names_before);
    CHECK(lu_package_name_count(package.get()) == names_before + 1U);
    CHECK(name_at(package.get(), appended_index) == appended);

    std::uint32_t duplicate_index = kSentinelIndex;
    set_stale_error(error);
    CHECK(lu_package_add_name(package.get(), appended, &duplicate_index, &error) == LU_OK);
    CHECK(duplicate_index == appended_index);
    CHECK(lu_package_name_count(package.get()) == names_before + 1U);

    std::uint32_t invalid_index = kSentinelIndex;
    set_stale_error(error);
    CHECK(lu_package_add_name(package.get(), "\xFF\xFE", &invalid_index, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_error(error, LU_ERROR_INVALID_ARGUMENT);
    CHECK(invalid_index == kSentinelIndex);
    CHECK(lu_package_name_count(package.get()) == names_before + 1U);

    /* Safe canonical loaded import append. */
    lu_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 3;
    import.outer_index = -1;
    import.object_name.index = appended_index;
    std::uint32_t import_index = kSentinelIndex;
    set_stale_error(error);
    CHECK(lu_package_add_import(package.get(), &import, &import_index, &error) == LU_OK);
    CHECK(error.code == LU_OK);
    CHECK(import_index == imports_before);
    CHECK(lu_package_import_count(package.get()) == imports_before + 1U);

    /* Canonical offset-independent UObject export append under proof. */
    const recon_bytes proved = fixture_body(swapped, "Appended");
    lu_export_info export_info{};
    export_info.class_index = -2;
    export_info.object_name.index = appended_index;
    export_info.first_export_dependency = -1;
    export_info.script_serialization_end_offset = static_cast<std::int64_t>(proved.script_end);
    std::uint32_t export_index = kSentinelIndex;
    set_stale_error(error);
    CHECK(lu_package_add_export(package.get(), &export_info, proved.data, proved.size,
                                &export_index, &error) == LU_OK);
    CHECK(error.code == LU_OK);
    CHECK(export_index == exports_before);
    CHECK(lu_package_export_count(package.get()) == exports_before + 1U);

    std::uint8_t* serialized = nullptr;
    std::size_t serialized_size = 0U;
    set_stale_error(error);
    CHECK(lu_package_write_memory(package.get(), nullptr, &serialized, &serialized_size, &error) ==
          LU_OK);
    CHECK(error.code == LU_OK);
    CHECK(serialized != nullptr && serialized_size > 0U);
    if (serialized != nullptr && serialized_size > 0U) {
        PackageOwner reopened(lu_package_open_memory(serialized, serialized_size, nullptr, &error),
                              lu_package_release);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            CHECK(lu_package_name_count(reopened.get()) == names_before + 1U);
            CHECK(name_at(reopened.get(), appended_index) == appended);
            CHECK(lu_package_import_count(reopened.get()) == imports_before + 1U);
            CHECK(lu_package_export_count(reopened.get()) == exports_before + 1U);
            lu_import_info reread_import{};
            CHECK(lu_package_get_import(reopened.get(), import_index, &reread_import, &error) ==
                  LU_OK);
            CHECK(reread_import.outer_index == -1);
            lu_export_info reread_export{};
            CHECK(lu_package_get_export(reopened.get(), export_index, &reread_export, &error) ==
                  LU_OK);
            CHECK(reread_export.script_serialization_end_offset ==
                  static_cast<std::int64_t>(proved.script_end));
            const std::uint8_t* payload = nullptr;
            std::size_t payload_size = 0U;
            CHECK(lu_package_get_export_payload(reopened.get(), export_index, &payload,
                                                &payload_size, &error) == LU_OK);
            CHECK(payload_size == proved.size);
            CHECK(payload != nullptr && std::equal(payload, payload + payload_size, proved.data));
            lu_package_details details_after{};
            CHECK(lu_package_get_details(reopened.get(), &details_after, &error) == LU_OK);
            CHECK(details_after.names_referenced_from_export_data_count >= 0);
            const std::uint32_t referenced_after =
                static_cast<std::uint32_t>(details_after.names_referenced_from_export_data_count);
            const std::uint32_t referenced_before =
                static_cast<std::uint32_t>(details_before.names_referenced_from_export_data_count);
            CHECK(referenced_after >= static_cast<std::uint32_t>(appended_index + 1U));
            CHECK(referenced_after <= lu_package_name_count(reopened.get()));
            CHECK(referenced_after >= referenced_before);
        }
    }
    lu_buffer_release(serialized);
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
    lu_error error{};
    PackageOwner package(lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         lu_package_release);
    CHECK(package != nullptr);
    if (package == nullptr || lu_package_export_count(package.get()) == 0U) {
        return;
    }
    lu_export_info before{};
    CHECK(lu_package_get_export(package.get(), 0U, &before, &error) == LU_OK);
    const std::vector<std::uint8_t> baseline = write_bytes(package.get());
    const std::uint8_t small[2] = {0x7FU, 0x11U};

    auto expect_unchanged = [&](lu_status expected) {
        lu_export_info after{};
        CHECK(lu_package_get_export(package.get(), 0U, &after, nullptr) == LU_OK);
        CHECK(after.serial_size == before.serial_size);
        CHECK(write_bytes(package.get()) == baseline);
        CHECK(expected != LU_OK);
    };

    set_stale_error(error);
    CHECK(lu_package_set_export_payload(package.get(), 0U, nullptr, 1U, 0, 0, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_error(error, LU_ERROR_INVALID_ARGUMENT);
    expect_unchanged(LU_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(lu_package_set_export_payload(package.get(), UINT32_MAX, small, sizeof(small), 0, 0,
                                        &error) == LU_ERROR_INVALID_ARGUMENT);
    check_error(error, LU_ERROR_INVALID_ARGUMENT);
    expect_unchanged(LU_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(lu_package_set_export_payload(package.get(), 0U, small, sizeof(small), 1, 0, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_error(error, LU_ERROR_INVALID_ARGUMENT);
    expect_unchanged(LU_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(lu_package_set_export_payload(package.get(), 0U, small, sizeof(small), 0, 3, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_error(error, LU_ERROR_INVALID_ARGUMENT);
    expect_unchanged(LU_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(lu_package_set_export_payload(
              package.get(), 0U, replacement_body.data, replacement_body.size, 0,
              static_cast<std::int64_t>(replacement_body.script_end), &error) == LU_OK);
    CHECK(error.code == LU_OK);

    std::uint8_t* serialized = nullptr;
    std::size_t serialized_size = 0U;
    set_stale_error(error);
    CHECK(lu_package_write_memory(package.get(), nullptr, &serialized, &serialized_size, &error) ==
          LU_OK);
    if (serialized != nullptr) {
        PackageOwner reopened(lu_package_open_memory(serialized, serialized_size, nullptr, &error),
                              lu_package_release);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            const std::uint8_t* payload = nullptr;
            std::size_t payload_size = 0U;
            CHECK(lu_package_get_export_payload(reopened.get(), 0U, &payload, &payload_size,
                                                nullptr) == LU_OK);
            CHECK(payload_size == replacement_body.size);
            CHECK(payload != nullptr &&
                  std::equal(payload, payload + payload_size, replacement_body.data));
        }
    }
    lu_buffer_release(serialized);

    const std::vector<std::uint8_t> after_success = write_bytes(package.get());
    set_stale_error(error);
    CHECK(lu_package_set_export_payload(package.get(), 0U, nullptr, 0U, 1, 0, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_error(error, LU_ERROR_INVALID_ARGUMENT);
    CHECK(write_bytes(package.get()) == after_success);
    (void)label;
}

void test_package_flags_contract(bool swapped, const char* label) {
    std::vector<std::uint8_t> bytes = build_canonical_package(swapped);
    if (bytes.empty()) {
        return;
    }
    lu_error error{};
    PackageOwner package(lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         lu_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::vector<std::uint8_t> baseline = write_bytes(package.get());

    set_stale_error(error);
    CHECK(lu_package_set_package_flags(package.get(), 0x00000200U, &error) ==
          LU_ERROR_UNSUPPORTED_COOKED);
    check_error(error, LU_ERROR_UNSUPPORTED_COOKED);
    CHECK(write_bytes(package.get()) == baseline);

    set_stale_error(error);
    CHECK(lu_package_set_package_flags(package.get(), 0x00002000U, &error) ==
          LU_ERROR_UNSUPPORTED_UNVERSIONED);
    check_error(error, LU_ERROR_UNSUPPORTED_UNVERSIONED);
    CHECK(write_bytes(package.get()) == baseline);

    set_stale_error(error);
    CHECK(lu_package_set_package_flags(package.get(), 0x00000000U, &error) == LU_OK);

    const std::uint32_t requested = 0x00004000U | 0x00000001U | 0x00008000U | kUnknownFlagBit;
    set_stale_error(error);
    CHECK(lu_package_set_package_flags(package.get(), requested, &error) == LU_OK);
    CHECK(error.code == LU_OK);
    lu_package_info info{};
    CHECK(lu_package_get_info(package.get(), &info, &error) == LU_OK);
    CHECK(info.package_flags == requested);
    CHECK(info.effective_package_flags == (requested & ~0x00008001U));

    std::uint8_t* serialized = nullptr;
    std::size_t serialized_size = 0U;
    CHECK(lu_package_write_memory(package.get(), nullptr, &serialized, &serialized_size, &error) ==
          LU_OK);
    if (serialized != nullptr) {
        PackageOwner reopened(lu_package_open_memory(serialized, serialized_size, nullptr, &error),
                              lu_package_release);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            lu_package_info reloaded{};
            CHECK(lu_package_get_info(reopened.get(), &reloaded, &error) == LU_OK);
            CHECK(reloaded.package_flags == (requested & ~0x00008001U));
            CHECK(reloaded.effective_package_flags == reloaded.package_flags);
        }
    }
    lu_buffer_release(serialized);
    (void)label;
}

void test_write_options_and_file_contract(bool swapped, const char* label) {
    std::vector<std::uint8_t> bytes = build_canonical_package(swapped);
    if (bytes.empty()) {
        return;
    }
    lu_error error{};
    PackageOwner package(lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         lu_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::uint8_t sentinel = 0x5AU;
    std::uint8_t* output = &sentinel;
    std::size_t output_size = 4321U;

    lu_write_options options{};
    lu_write_options_init(&options);
    options.struct_size = sizeof(lu_write_options) - 1U;
    set_stale_error(error);
    CHECK(lu_package_write_memory(package.get(), &options, &output, &output_size, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_error(error, LU_ERROR_INVALID_ARGUMENT);
    CHECK(output == &sentinel && output_size == 4321U);

    options = lu_write_options{};
    options.struct_size = sizeof(lu_write_options);
    options.reserved[0] = 1U;
    output = &sentinel;
    output_size = 4321U;
    set_stale_error(error);
    CHECK(lu_package_write_memory(package.get(), &options, &output, &output_size, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_error(error, LU_ERROR_INVALID_ARGUMENT);
    CHECK(output == &sentinel && output_size == 4321U);

    struct StreamState {
        unsigned calls = 0U;
        std::size_t written = 0U;
    };
    StreamState state{};
    const lu_write_callbacks callbacks{sizeof(lu_write_callbacks), &state,
                                       [](void* user, const std::uint8_t*, std::size_t size) {
                                           StreamState* stream = static_cast<StreamState*>(user);
                                           ++stream->calls;
                                           stream->written = size;
                                           return 0;
                                       }};
    set_stale_error(error);
    CHECK(lu_package_write_stream(package.get(), &callbacks, &options, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_error(error, LU_ERROR_INVALID_ARGUMENT);
    CHECK(state.calls == 0U && state.written == 0U);

    options = lu_write_options{};
    options.struct_size = 0U;
    set_stale_error(error);
    CHECK(lu_package_write_memory(package.get(), &options, &output, &output_size, &error) == LU_OK);
    CHECK(output != &sentinel && output_size > 0U);
    lu_buffer_release(output);

    output = &sentinel;
    output_size = 4321U;
    set_stale_error(error);
    CHECK(lu_package_write_stream(package.get(), &callbacks, nullptr, &error) == LU_OK);
    CHECK(error.code == LU_OK);
    CHECK(state.calls == 1U && state.written > 0U);

    output = &sentinel;
    output_size = 4321U;
    options = lu_write_options{};
    lu_write_options_init(&options);
    options.verify_after_write = 1U;
    options.verify_saved_hash = 1U;
    set_stale_error(error);
    CHECK(lu_package_write_memory(package.get(), &options, &output, &output_size, &error) == LU_OK);
    CHECK(output != &sentinel && output_size > 0U);
    lu_buffer_release(output);

    set_stale_error(error);
    CHECK(lu_package_write_file(package.get(), "", nullptr, &error) == LU_ERROR_INVALID_ARGUMENT);
    check_error(error, LU_ERROR_INVALID_ARGUMENT);
    (void)label;
}

void test_created_package_append_contract() {
    lu_error error{};
    PackageOwner package(lu_package_create(&error), lu_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::uint32_t initial_names = lu_package_name_count(package.get());
    std::uint32_t index = kSentinelIndex;
    set_stale_error(error);
    CHECK(lu_package_add_name(package.get(), "Asset", &index, &error) == LU_OK);
    CHECK(index == initial_names);
    CHECK(lu_package_name_count(package.get()) == initial_names + 1U);

    const std::uint32_t duplicate = index;
    set_stale_error(error);
    CHECK(lu_package_add_name(package.get(), "Asset", &index, &error) == LU_OK);
    CHECK(index == duplicate);
    CHECK(lu_package_name_count(package.get()) == initial_names + 1U);

    lu_export_info export_info{};
    export_info.object_name.index = static_cast<std::int32_t>(duplicate);
    export_info.first_export_dependency = -1;
    export_info.template_index = 1;
    set_stale_error(error);
    CHECK(lu_package_add_export(package.get(), &export_info, nullptr, 0U, &index, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    check_error(error, LU_ERROR_INVALID_ARGUMENT);
    CHECK(index == duplicate);
    CHECK(lu_package_export_count(package.get()) == 0U);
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
