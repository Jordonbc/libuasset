// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/schema/external_schema.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/schema/external_schema_fixture.h"

namespace {

using external_schema_fixture::ContextOwner;
using external_schema_fixture::create_package;
using external_schema_fixture::NameMap;
using external_schema_fixture::PackageOwner;

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

PackageOwner make_package() {
    NameMap names;
    const std::vector<std::string> ordered{"None", "Package", "Class"};
    return create_package(ordered, false, names);
}

void test_create_and_limits() {
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(nullptr, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT && error.no_output == 1U);

    uasset_external_schema_context* out = nullptr;
    CHECK(uasset_external_schema_context_create(nullptr, &out, &error) == UASSET_OK);
    CHECK(out != nullptr && uasset_external_schema_context_package_count(out) == 0U);
    uasset_external_schema_context_release(out);

    out = reinterpret_cast<uasset_external_schema_context*>(static_cast<std::uintptr_t>(1U));
    uasset_external_schema_context_limits limits;
    std::memset(&limits, 0, sizeof(limits));
    limits.struct_size = sizeof(limits) - 1U;
    CHECK(uasset_external_schema_context_create(&limits, &out, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(out ==
          reinterpret_cast<uasset_external_schema_context*>(static_cast<std::uintptr_t>(1U)));

    std::memset(&limits, 0, sizeof(limits));
    limits.struct_size = sizeof(limits);
    limits.reserved = 1U;
    CHECK(uasset_external_schema_context_create(&limits, &out, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(out ==
          reinterpret_cast<uasset_external_schema_context*>(static_cast<std::uintptr_t>(1U)));

    std::memset(&limits, 0, sizeof(limits));
    limits.struct_size = sizeof(limits);
    limits.max_packages = 1U;
    CHECK(uasset_external_schema_context_create(&limits, &out, &error) == UASSET_OK);
    CHECK(out != nullptr);
    CHECK(uasset_external_schema_context_package_count(out) == 0U);
    CHECK(uasset_external_schema_context_package_count(nullptr) == 0U);
    uasset_external_schema_context_release(out);
    uasset_external_schema_context_release(nullptr);
}

void test_registration_rules() {
    PackageOwner first = make_package();
    PackageOwner second = make_package();
    CHECK(first != nullptr && second != nullptr);
    if (!first || !second) {
        return;
    }

    uasset_external_schema_context_limits limits;
    std::memset(&limits, 0, sizeof(limits));
    limits.struct_size = sizeof(limits);
    limits.max_packages = 1U;
    ContextOwner owner;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_external_schema_context_create(&limits, &owner.context, &error) == UASSET_OK);
    CHECK(owner.context != nullptr);
    if (!owner.context) {
        return;
    }

    CHECK(uasset_external_schema_context_add_package(nullptr, "/Game/Foo", first.get(), &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_external_schema_context_add_package(owner.context, nullptr, first.get(), &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_external_schema_context_add_package(owner.context, "", first.get(), &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/Foo", nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/Foo", first.get(),
                                                     &error) == UASSET_OK);
    CHECK(uasset_external_schema_context_package_count(owner.context) == 1U);

    CHECK(uasset_external_schema_context_add_package(owner.context, "/game/foo", first.get(),
                                                     &error) == UASSET_OK);
    CHECK(uasset_external_schema_context_package_count(owner.context) == 1U);

    CHECK(uasset_external_schema_context_add_package(owner.context, "/GAME/FOO", second.get(),
                                                     &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT && error.no_output == 1U);
    CHECK(std::strstr(error.path, "/GAME/FOO") != nullptr);

    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/Bar", second.get(),
                                                     &error) == UASSET_ERROR_SCHEMA_UNRESOLVED);
    CHECK(error.code == UASSET_ERROR_SCHEMA_UNRESOLVED && error.no_output == 1U);
    CHECK(std::strcmp(error.limit, "1") == 0);
    CHECK(std::strstr(error.path, "/Game/Bar") != nullptr);
    CHECK(uasset_external_schema_context_package_count(owner.context) == 1U);

    CHECK(uasset_external_schema_context_remove_package(nullptr, "/Game/Foo", &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_external_schema_context_remove_package(owner.context, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_external_schema_context_remove_package(owner.context, "", &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_external_schema_context_remove_package(owner.context, "/Game/Missing", &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_external_schema_context_remove_package(owner.context, "/game/foo", &error) ==
          UASSET_OK);
    CHECK(uasset_external_schema_context_package_count(owner.context) == 0U);

    CHECK(uasset_external_schema_context_clear(nullptr, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_external_schema_context_add_package(owner.context, "/Game/Foo", first.get(),
                                                     &error) == UASSET_OK);
    CHECK(uasset_external_schema_context_clear(owner.context, &error) == UASSET_OK);
    CHECK(uasset_external_schema_context_package_count(owner.context) == 0U);
}

} // namespace

int main() {
    test_create_and_limits();
    test_registration_rules();
    return GFailures == 0 ? 0 : 1;
}
