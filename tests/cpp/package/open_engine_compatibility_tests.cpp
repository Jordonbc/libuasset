// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/limits.h>
#include <libuasset/advanced/package/stream.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint16_t kFixtureMajor = 5U;
constexpr std::uint16_t kFixtureMinor = 8U;
constexpr std::uint16_t kFixturePatch = 1U;
constexpr std::uint32_t kFixtureChangelist = 360000U;
constexpr const char* kFixtureBranch = "+++UE5+Release-5.8";
constexpr std::uint32_t kLicenseeFlag = 0x80000000U;

struct StreamState {
    const std::uint8_t* bytes;
    std::size_t size;
    std::size_t offset;
    std::size_t chunk;
};

int stream_read(void* user, std::uint8_t* destination, std::size_t capacity,
                std::size_t* out_read) {
    StreamState* state = static_cast<StreamState*>(user);
    std::size_t remaining = state->size - state->offset;
    std::size_t count = capacity;
    if (count > remaining) {
        count = remaining;
    }
    if (count > state->chunk) {
        count = state->chunk;
    }
    if (count > 0U) {
        std::memcpy(destination, state->bytes + state->offset, count);
        state->offset += count;
    }
    *out_read = count;
    return 0;
}

void set_target(uasset_open_options& options, std::uint16_t major, std::uint16_t minor,
                std::uint16_t patch, std::uint32_t changelist, const char* branch) {
    options.require_compatible_engine = 1U;
    options.target_engine_major = major;
    options.target_engine_minor = minor;
    options.target_engine_patch = patch;
    options.target_engine_changelist = changelist;
    options.target_engine_branch = branch;
}

uasset_package* open_memory(const std::vector<std::uint8_t>& bytes,
                            const uasset_open_options* options, uasset_error& error) {
    uasset_error_clear(&error);
    return uasset_package_open_memory(bytes.data(), bytes.size(), options, &error);
}

uasset_package* open_stream(const std::vector<std::uint8_t>& bytes,
                            const uasset_open_options* options, uasset_error& error) {
    StreamState state{bytes.data(), bytes.size(), 0U, 4096U};
    uasset_read_callbacks callbacks{};
    callbacks.struct_size = static_cast<std::uint32_t>(sizeof(callbacks));
    callbacks.user = &state;
    callbacks.read = stream_read;
    uasset_error_clear(&error);
    return uasset_package_open_stream(&callbacks, options, &error);
}

void test_layout_and_option_validation(const std::vector<std::uint8_t>& fixture) {
    uasset_open_options options;
    std::memset(&options, 0xA5, sizeof(options));
    uasset_open_options_init(&options);
    CHECK(options.struct_size == static_cast<std::uint32_t>(sizeof(uasset_open_options)));
    CHECK(options.verify_saved_hash == 0U);
    CHECK(options.require_compatible_engine == 0U);
    CHECK(options.reserved[0] == 0U && options.reserved[1] == 0U);
    CHECK(options.target_engine_major == 0U);
    CHECK(options.target_engine_minor == 0U);
    CHECK(options.target_engine_patch == 0U);
    CHECK(options.reserved2 == 0U);
    CHECK(options.target_engine_changelist == 0U);
    CHECK(options.target_engine_branch == nullptr);

    uasset_error error;
    uasset_package* package = open_memory(fixture, nullptr, error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    /* Target fields and reserved padding are ignored while the gate is off. */
    uasset_open_options disabled;
    uasset_open_options_init(&disabled);
    disabled.require_compatible_engine = 0U;
    disabled.reserved[0] = 1U;
    disabled.reserved2 = 1U;
    disabled.target_engine_major = 99U;
    disabled.target_engine_branch = "\xFF";
    package = open_memory(fixture, &disabled, error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    uasset_open_options enabled;
    uasset_open_options_init(&enabled);
    set_target(enabled, kFixtureMajor, kFixtureMinor, kFixturePatch, kFixtureChangelist,
               kFixtureBranch);
    package = open_memory(fixture, &enabled, error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    /* A zero struct_size accepts the fields as laid out. */
    enabled.struct_size = 0U;
    package = open_memory(fixture, &enabled, error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    enabled.struct_size = static_cast<std::uint32_t>(sizeof(uasset_open_options));
    enabled.reserved[0] = 1U;
    package = open_memory(fixture, &enabled, error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    enabled.reserved[0] = 0U;

    enabled.reserved2 = 1U;
    package = open_memory(fixture, &enabled, error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    enabled.reserved2 = 0U;

    enabled.target_engine_branch = "\xFF";
    package = open_memory(fixture, &enabled, error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::strstr(error.message, "UTF-8") != nullptr);
    enabled.target_engine_branch = kFixtureBranch;

    enabled.struct_size = 1U;
    package = open_memory(fixture, &enabled, error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
}

void test_memory_compatibility_predicate(const std::vector<std::uint8_t>& fixture) {
    uasset_error error;

    uasset_open_options options;
    uasset_open_options_init(&options);
    set_target(options, kFixtureMajor, kFixtureMinor, kFixturePatch, kFixtureChangelist,
               kFixtureBranch);
    uasset_package* package = open_memory(fixture, &options, error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    set_target(options, kFixtureMajor, kFixtureMinor, kFixturePatch, kFixtureChangelist + 1U,
               kFixtureBranch);
    package = open_memory(fixture, &options, error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    /* Branch metadata is not part of the compatibility predicate. */
    set_target(options, kFixtureMajor, kFixtureMinor, kFixturePatch, kFixtureChangelist,
               "+++UE5+Release-5.9");
    package = open_memory(fixture, &options, error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    set_target(options, kFixtureMajor, kFixtureMinor, kFixturePatch, kFixtureChangelist - 1U,
               kFixtureBranch);
    package = open_memory(fixture, &options, error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(std::strstr(error.message, "CompatibleWithEngineVersion") != nullptr);

    set_target(options, kFixtureMajor, kFixtureMinor,
               static_cast<std::uint16_t>(kFixturePatch + 1U), kFixtureChangelist, kFixtureBranch);
    package = open_memory(fixture, &options, error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION);

    set_target(options, kFixtureMajor, static_cast<std::uint16_t>(kFixtureMinor + 1U),
               kFixturePatch, kFixtureChangelist, kFixtureBranch);
    package = open_memory(fixture, &options, error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION);

    set_target(options, 0U, 0U, 0U, 0U, nullptr);
    package = open_memory(fixture, &options, error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION);

    /* Licensee high bit is preserved and not truncated from the changelist. */
    set_target(options, kFixtureMajor, kFixtureMinor, kFixturePatch,
               kLicenseeFlag | (kFixtureChangelist - 1U), kFixtureBranch);
    package = open_memory(fixture, &options, error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    set_target(options, kFixtureMajor, kFixtureMinor, kFixturePatch,
               kLicenseeFlag | kFixtureChangelist, kFixtureBranch);
    package = open_memory(fixture, &options, error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    /* Same numbers through the limits-aware entry point. */
    set_target(options, kFixtureMajor, kFixtureMinor, kFixturePatch, kFixtureChangelist,
               kFixtureBranch);
    uasset_error_clear(&error);
    package = uasset_package_open_memory_with_limits(fixture.data(), fixture.size(), &options,
                                                     nullptr, &error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    set_target(options, kFixtureMajor, kFixtureMinor, kFixturePatch, kFixtureChangelist - 1U,
               kFixtureBranch);
    uasset_error_clear(&error);
    package = uasset_package_open_memory_with_limits(fixture.data(), fixture.size(), &options,
                                                     nullptr, &error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION);
}

void test_empty_versions_and_licensee_changelist(const std::vector<std::uint8_t>& fixture) {
    uasset_error error;
    uasset_package* created = uasset_package_create(&error);
    CHECK(created != nullptr);
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_write_memory(created, nullptr, &bytes, &size, &error) == UASSET_OK);
    uasset_package_release(created);
    CHECK(bytes != nullptr && size > 0U);
    std::vector<std::uint8_t> empty_compatible(bytes, bytes + size);
    uasset_buffer_release(bytes);

    uasset_open_options options;
    uasset_open_options_init(&options);
    set_target(options, 0U, 0U, 0U, 0U, nullptr);
    uasset_package* package = open_memory(empty_compatible, &options, error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    set_target(options, kFixtureMajor, kFixtureMinor, kFixturePatch, kFixtureChangelist,
               kFixtureBranch);
    package = open_memory(empty_compatible, &options, error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION);

    /* Mutating the compatible version changelist to a licensee build. */
    const std::uint8_t pattern[10] = {0x05U, 0x00U, 0x08U, 0x00U, 0x01U,
                                      0x00U, 0x40U, 0x7EU, 0x05U, 0x00U};
    std::vector<std::uint8_t> licensee = fixture;
    std::size_t match = std::string::npos;
    for (std::size_t index = 0U; index + sizeof(pattern) <= licensee.size(); ++index) {
        if (std::memcmp(licensee.data() + index, pattern, sizeof(pattern)) == 0) {
            CHECK(match == std::string::npos);
            match = index;
        }
    }
    CHECK(match != std::string::npos);
    if (match == std::string::npos) {
        return;
    }
    licensee[match + 9U] = static_cast<std::uint8_t>(licensee[match + 9U] | 0x80U);

    set_target(options, kFixtureMajor, kFixtureMinor, kFixturePatch,
               kLicenseeFlag | kFixtureChangelist, kFixtureBranch);
    package = open_memory(licensee, &options, error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    set_target(options, kFixtureMajor, kFixtureMinor, kFixturePatch, kFixtureChangelist,
               kFixtureBranch);
    package = open_memory(licensee, &options, error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION);
}

void test_file_and_stream_paths(const std::vector<std::uint8_t>& fixture, const char* output_path) {
    const std::string path = std::string(output_path) + ".engine_gate.uasset";
    {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        CHECK(stream.good());
        stream.write(reinterpret_cast<const char*>(fixture.data()),
                     static_cast<std::streamsize>(fixture.size()));
        CHECK(stream.good());
    }

    uasset_error error;
    uasset_open_options options;
    uasset_open_options_init(&options);
    set_target(options, kFixtureMajor, kFixtureMinor, kFixturePatch, kFixtureChangelist,
               kFixtureBranch);

    uasset_error_clear(&error);
    uasset_package* package = uasset_package_open_file(path.c_str(), &options, &error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    uasset_error_clear(&error);
    package = uasset_package_open_file_mapped(path.c_str(), &options, &error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    uasset_error_clear(&error);
    package = uasset_package_open_file_with_limits(path.c_str(), &options, nullptr, &error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    package = open_stream(fixture, &options, error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    set_target(options, kFixtureMajor, kFixtureMinor, kFixturePatch, kFixtureChangelist - 1U,
               kFixtureBranch);
    uasset_error_clear(&error);
    package = uasset_package_open_file(path.c_str(), &options, &error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION);

    uasset_error_clear(&error);
    package = uasset_package_open_file_mapped(path.c_str(), &options, &error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION);

    uasset_error_clear(&error);
    package = uasset_package_open_file_with_limits(path.c_str(), &options, nullptr, &error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION);

    package = open_stream(fixture, &options, error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION);

    std::error_code remove_error;
    std::filesystem::remove(path, remove_error);
    CHECK(!remove_error);
}

} // namespace

int main(int argc, char** argv) {
    const std::vector<std::uint8_t> fixture = test_fixtures::build_metadata_rich_package();
    const char* output_path = argc > 1 ? argv[1] : "open_engine_compatibility_test";

    test_layout_and_option_validation(fixture);
    test_memory_compatibility_predicate(fixture);
    test_empty_versions_and_licensee_changelist(fixture);
    test_file_and_stream_paths(fixture, output_path);

    if (GFailures != 0) {
        std::cerr << GFailures << " failure(s)\n";
        return 1;
    }
    std::cout << "[PASS] integration.cpp.open_engine_compatibility\n";
    return 0;
}
