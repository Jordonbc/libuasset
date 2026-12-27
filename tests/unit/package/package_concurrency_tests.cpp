// SPDX-License-Identifier: MPL-2.0

#include <atomic>
#include <cstdint>
#include <iostream>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <string>
#include <thread>
#include <vector>

#include "support/package/golden_packages.h"
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/libuasset.h>

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void test_concurrent_independent_package_operations() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    constexpr int kThreadCount = 4;
    constexpr int kIterations = 8;
    std::atomic<int> failures{0};
    std::vector<std::thread> threads;
    threads.reserve(kThreadCount);
    for (int thread_index = 0; thread_index < kThreadCount; ++thread_index) {
        threads.emplace_back([&bytes, &failures]() {
            for (int iteration = 0; iteration < kIterations; ++iteration) {
                uasset_error error{};
                uasset_open_options open_options{};
                uasset_open_options_init(&open_options);
                open_options.verify_saved_hash = 0U;
                uasset_package* package =
                    uasset_package_open_memory(bytes.data(), bytes.size(), &open_options, &error);
                if (package == nullptr) {
                    failures.fetch_add(1);
                    continue;
                }
                uasset_package_info info{};
                if (uasset_package_get_info(package, &info, &error) != UASSET_OK ||
                    info.export_count != 1U || info.saved_hash_verified != 0U) {
                    failures.fetch_add(1);
                }
                uasset_package_details details{};
                if (uasset_package_get_details(package, &details, &error) != UASSET_OK ||
                    details.struct_size != sizeof(uasset_package_details)) {
                    failures.fetch_add(1);
                }
                uint8_t* output = nullptr;
                size_t output_size = 0;
                uasset_write_options write_options{};
                uasset_write_options_init(&write_options);
                if (uasset_package_write_memory(package, &write_options, &output, &output_size,
                                                &error) != UASSET_OK ||
                    output_size != bytes.size()) {
                    failures.fetch_add(1);
                }
                if (output != nullptr) {
                    uasset_buffer_release(output);
                }
                uasset_package_release(package);
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    CHECK(failures.load() == 0);
}

void test_concurrent_read_only_queries_on_same_handle() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::atomic<int> failures{0};
    std::vector<std::thread> threads;
    for (int thread_index = 0; thread_index < 4; ++thread_index) {
        threads.emplace_back([package, &failures]() {
            uasset_error local_error{};
            for (int iteration = 0; iteration < 64; ++iteration) {
                uasset_package_info info{};
                if (uasset_package_get_info(package, &info, &local_error) != UASSET_OK ||
                    info.name_count == 0U) {
                    failures.fetch_add(1);
                }
                uasset_string name{};
                if (uasset_package_get_name(package, 0, &name, &local_error) != UASSET_OK) {
                    failures.fetch_add(1);
                }
                uasset_string_release(&name);
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    CHECK(failures.load() == 0);
    uasset_package_release(package);
}

} // namespace

int main() {
    test_concurrent_independent_package_operations();
    test_concurrent_read_only_queries_on_same_handle();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package_concurrency\n";
        return 0;
    }
    std::cerr << GFailures << " package concurrency check(s) failed\n";
    return 1;
}
