// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_authoring.h>
#include <libuasset/advanced/package/transaction.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>

#include "support/property/property_mutation_fixture.h"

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

void test_transaction_null_arguments() {
    uasset_error error{};
    PackageOwner package(pm_package_create(&error), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_package_transaction* transaction = nullptr;
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    if (transaction == nullptr) {
        return;
    }
    std::uint32_t index = 77U;
    uasset_import_info import{};
    uasset_export_info export_info{};
    const std::uint8_t byte = 0U;
    uasset_transaction_soft_path_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.variant = UASSET_TRANSACTION_SOFT_PATH_MODERN;
    desc.package_name.index = PM_N_SOFT_PKG;
    desc.asset_name.index = PM_N_SOFT_ASSET;
    desc.sub_path = "Sub";

    CHECK(uasset_package_transaction_add_name(transaction, nullptr, &index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_add_name(transaction, "Name", nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_rename_name(transaction, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_add_import(transaction, nullptr, &index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_add_import(transaction, &import, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_add_or_reuse_import(transaction, nullptr, &index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_add_or_reuse_import(transaction, &import, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_modify_import(transaction, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_add_export(transaction, nullptr, &byte, 1U, &index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_add_export(transaction, &export_info, nullptr, 1U, &index,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_add_export(transaction, &export_info, &byte, 0U, nullptr,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_duplicate_export(transaction, 0U, nullptr, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_modify_export(transaction, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_set_export_payload(transaction, 0U, nullptr, 1U, 0, 0,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, nullptr, &index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(index == 77U);
    std::size_t size = 42U;
    CHECK(uasset_package_transaction_commit(transaction, nullptr, nullptr, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(size == 42U);
    CHECK(uasset_package_transaction_validate(transaction, &error) == UASSET_OK);
    uasset_package_transaction_rollback(transaction);
    uasset_package_transaction_release(transaction);
}

pm_wire build_script_wire(bool terminate) {
    pm_wire stream;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&value, 0, sizeof(value));
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    pm_u8(&stream, 0U);
    pm_i32(&value, 5, 0);
    pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, 0);
    if (terminate) {
        pm_terminator(&stream, 0);
    }
    return stream;
}

void test_object_authoring_null_and_malformed_bounds() {
    uasset_error error{};
    PackageOwner package(pm_package_create(&error), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const pm_wire script = build_script_wire(true);
    uasset_object_payload_authoring_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.script = script.bytes;
    desc.script_size = script.pos;
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_OK);
    CHECK(data != nullptr && size == script.pos + 4U);
    uasset_buffer_release(data);
    data = nullptr;
    size = 0U;

    CHECK(uasset_package_author_object_payload(nullptr, &desc, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_author_object_payload(package.get(), nullptr, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_author_object_payload(package.get(), &desc, nullptr, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == nullptr && size == 0U);

    desc.script = nullptr;
    desc.script_size = 1U;
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    desc.script = script.bytes;
    desc.script_size = 0U;
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    desc.reserved[0] = 1U;
    desc.script_size = script.pos;
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    desc.reserved[0] = 0U;

    /* A truncated script without its None terminator is malformed. */
    const pm_wire truncated = build_script_wire(false);
    desc.script = truncated.bytes;
    desc.script_size = truncated.pos;
    const uasset_status malformed =
        uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error);
    CHECK(malformed == UASSET_ERROR_MALFORMED_PROPERTY ||
          malformed == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(data == nullptr && size == 0U);
}

} // namespace

int main() {
    test_transaction_null_arguments();
    test_object_authoring_null_and_malformed_bounds();
    if (GFailures == 0) {
        std::printf("[PASS] unit.api.authoring_null_boundary\n");
        return 0;
    }
    std::fprintf(stderr, "%d authoring boundary check(s) failed\n", GFailures);
    return 1;
}
