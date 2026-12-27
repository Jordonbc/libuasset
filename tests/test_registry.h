// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_TEST_REGISTRY_H
#define LIBUASSET_TESTS_TEST_REGISTRY_H

#include <cstddef>

namespace libuasset_tests {

/** Distinguishes compiled source tests from CMake script tests. */
enum class TestKind { Source, Script };

/** One registered test executable invocation or CMake script test. */
struct TestEntry {
    /** Registered CTest test name. */
    const char* name;
    /** CTest label. */
    const char* label;
    /** Source or script test kind. */
    TestKind kind;
    /** Source-test adapter, or nullptr for script tests. */
    int (*invoke)(int argc, char** argv);
    /** Absolute CMake script path, or nullptr for source tests. */
    const char* script_path;
    /** True when this test provides a CTest fixture. */
    bool fixture_setup;
    /** Fixture name this test requires, or nullptr. */
    const char* fixture_required;
    /** Fixture environment variable name, or nullptr. */
    const char* environment_name;
    /** Fixture environment path relative to the output directory, or nullptr. */
    const char* environment_relative_path;
};

/** Authoritative inventory generated at configure time for the test runner. */
extern const TestEntry GLibuassetTestEntries[];
/** Number of entries in GLibuassetTestEntries. */
extern const std::size_t GLibuassetTestEntryCount;

} // namespace libuasset_tests

#endif // LIBUASSET_TESTS_TEST_REGISTRY_H
