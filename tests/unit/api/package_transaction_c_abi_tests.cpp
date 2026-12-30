// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_authoring.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/references.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/advanced/package/transaction.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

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

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_EXPORT_A,
    N_ASSET,
    N_HEALTH,
    N_INT_PROPERTY,
    N_EXPORT_B,
    N_COUNT
};

const char* const GNames[N_COUNT] = {
    "None",   "/Script/CoreUObject", "Package", "Class", "Object", "ExportA", "Asset",
    "Health", "IntProperty",         "ExportB"};

void set_stale_error(uasset_error& error) {
    std::memset(&error, 0x5A, sizeof(error));
    error.code = UASSET_ERROR_IO;
    error.severity = UASSET_SEVERITY_ERROR;
    error.struct_size = static_cast<std::uint32_t>(sizeof(error));
    std::strcpy(error.category, "stale-category");
    std::strcpy(error.message, "stale message");
    std::strcpy(error.section, "stale-section");
}

void check_error(const uasset_error& error, uasset_status expected) {
    CHECK(error.code == expected);
    CHECK(error.severity == UASSET_SEVERITY_ERROR);
    CHECK(error.category[0] != '\0');
    CHECK(error.message[0] != '\0');
    CHECK(error.section[0] != '\0');
    CHECK(error.no_output == 1U);
}

void put_u32(std::uint8_t* out, std::size_t& pos, std::uint32_t value) {
    for (unsigned index = 0U; index < 4U; ++index) {
        out[pos++] = static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU);
    }
}

void put_u32_swapped(std::uint8_t* out, std::size_t& pos, std::uint32_t value) {
    for (unsigned index = 0U; index < 4U; ++index) {
        out[pos++] = static_cast<std::uint8_t>((value >> (8U * (3U - index))) & 0xFFU);
    }
}

void put_name_order(std::uint8_t* out, std::size_t& pos, std::uint32_t index, bool swapped) {
    if (swapped) {
        put_u32_swapped(out, pos, index);
        put_u32_swapped(out, pos, 0U);
    } else {
        put_u32(out, pos, index);
        put_u32(out, pos, 0U);
    }
}

std::size_t build_script_order(std::uint8_t* script, std::uint32_t health_name,
                               std::uint32_t int_prop, std::int32_t value, bool swapped) {
    std::size_t pos = 0U;
    script[pos++] = 0U;
    put_name_order(script, pos, health_name, swapped);
    put_name_order(script, pos, int_prop, swapped);
    if (swapped) {
        put_u32_swapped(script, pos, 0U);
        put_u32_swapped(script, pos, 4U);
        script[pos++] = 0U;
        put_u32_swapped(script, pos, static_cast<std::uint32_t>(value));
        put_name_order(script, pos, N_NONE, swapped);
    } else {
        put_u32(script, pos, 0U);
        put_u32(script, pos, 4U);
        script[pos++] = 0U;
        put_u32(script, pos, static_cast<std::uint32_t>(value));
        put_name_order(script, pos, N_NONE, swapped);
    }
    return pos;
}

std::size_t build_script(std::uint8_t* script, std::uint32_t health_name, std::uint32_t int_prop,
                         std::int32_t value) {
    return build_script_order(script, health_name, int_prop, value, false);
}

std::size_t build_payload(std::uint8_t* payload, std::uint32_t health_name, std::uint32_t int_prop,
                          std::int32_t value) {
    const std::size_t script_size = build_script(payload, health_name, int_prop, value);
    std::size_t pos = script_size;
    put_u32(payload, pos, 0U);
    return pos;
}

PackageOwner make_package(int export_count) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return package;
    }
    std::uint32_t indices[N_COUNT]{};
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        if (uasset_package_add_name(package.get(), GNames[index], &indices[index], nullptr) !=
                UASSET_OK ||
            indices[index] != index) {
            CHECK(false);
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info import{};
    import.class_package.index = static_cast<std::int32_t>(indices[N_CORE]);
    import.class_name.index = static_cast<std::int32_t>(indices[N_PACKAGE]);
    import.object_name.index = static_cast<std::int32_t>(indices[N_CORE]);
    std::uint32_t import_index = 0U;
    if (uasset_package_add_import(package.get(), &import, &import_index, nullptr) != UASSET_OK) {
        CHECK(false);
        return PackageOwner(nullptr, uasset_package_release);
    }
    import.class_name.index = static_cast<std::int32_t>(indices[N_CLASS]);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(indices[N_OBJECT]);
    if (uasset_package_add_import(package.get(), &import, &import_index, nullptr) != UASSET_OK) {
        CHECK(false);
        return PackageOwner(nullptr, uasset_package_release);
    }
    for (int export_index = 0; export_index < export_count; ++export_index) {
        std::uint8_t payload[256]{};
        const std::size_t payload_size =
            build_payload(payload, indices[N_HEALTH], indices[N_INT_PROPERTY], 7 + export_index);
        uasset_export_info info{};
        info.class_index = -2;
        info.first_export_dependency = -1;
        info.object_name.index = static_cast<std::int32_t>(export_index == 0 ? indices[N_EXPORT_A]
                                                                             : indices[N_EXPORT_B]);
        info.script_serialization_start_offset = 0;
        info.script_serialization_end_offset = static_cast<std::int64_t>(payload_size - 4U);
        std::uint32_t out_export = 0U;
        if (uasset_package_add_export(package.get(), &info, payload, payload_size, &out_export,
                                      nullptr) != UASSET_OK ||
            out_export != static_cast<std::uint32_t>(export_index)) {
            CHECK(false);
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    return package;
}

std::vector<std::uint8_t> write_memory(uasset_package* package) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    const uasset_status status =
        uasset_package_write_memory(package, nullptr, &data, &size, &error);
    CHECK(status == UASSET_OK);
    std::vector<std::uint8_t> bytes;
    if (status == UASSET_OK && data != nullptr) {
        bytes.assign(data, data + size);
    }
    uasset_buffer_release(data);
    return bytes;
}

PackageOwner open_loaded(const std::vector<std::uint8_t>& bytes) {
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    return package;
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

void test_loaded_transaction_operations() {
    PackageOwner base = make_package(2);
    CHECK(base != nullptr);
    if (base == nullptr) {
        return;
    }
    const std::vector<std::uint8_t> loaded_bytes = write_memory(base.get());
    CHECK(!loaded_bytes.empty());

    /* remove_export commit + write/reopen */
    {
        PackageOwner package = open_loaded(loaded_bytes);
        if (package == nullptr) {
            return;
        }
        uasset_package_transaction* transaction = nullptr;
        uasset_error error{};
        CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
        CHECK(uasset_package_transaction_remove_export(transaction, 0U, nullptr, &error) ==
              UASSET_OK);
        std::uint8_t* bytes = nullptr;
        std::size_t size = 0U;
        CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
              UASSET_OK);
        CHECK(bytes != nullptr && size > 0U);
        CHECK(uasset_package_export_count(package.get()) == 1U);
        const std::vector<std::uint8_t> live_bytes = write_memory(package.get());
        PackageOwner reopened = open_loaded(live_bytes);
        if (reopened != nullptr) {
            CHECK(uasset_package_export_count(reopened.get()) == 1U);
            uasset_export_info export_info{};
            CHECK(uasset_package_get_export(reopened.get(), 0U, &export_info, &error) == UASSET_OK);
            CHECK(name_at(reopened.get(),
                          static_cast<std::uint32_t>(export_info.object_name.index)) == "ExportB");
        }
        uasset_buffer_release(bytes);
        uasset_package_transaction_release(transaction);
    }

    /* duplicate_export commit + write/reopen */
    {
        PackageOwner package = open_loaded(loaded_bytes);
        if (package == nullptr) {
            return;
        }
        uasset_package_transaction* transaction = nullptr;
        uasset_error error{};
        CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
        uasset_transaction_duplicate_options options{};
        options.struct_size = sizeof(options);
        options.flags = UASSET_TRANSACTION_DUPLICATE_HAS_OBJECT_NAME |
                        UASSET_TRANSACTION_DUPLICATE_HAS_OUTER_INDEX |
                        UASSET_TRANSACTION_DUPLICATE_REMAP_SOURCE_REFERENCES;
        options.object_name_text = "LoadedCopy";
        options.outer_index = 0;
        std::uint32_t duplicate = 0U;
        CHECK(uasset_package_transaction_duplicate_export(transaction, 0U, &options, &duplicate,
                                                          &error) == UASSET_OK);
        CHECK(duplicate == 2U);
        std::uint8_t* bytes = nullptr;
        std::size_t size = 0U;
        CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
              UASSET_OK);
        CHECK(uasset_package_export_count(package.get()) == 3U);
        const std::vector<std::uint8_t> live_bytes = write_memory(package.get());
        PackageOwner reopened = open_loaded(live_bytes);
        if (reopened != nullptr) {
            CHECK(uasset_package_export_count(reopened.get()) == 3U);
            uasset_export_info export_info{};
            CHECK(uasset_package_get_export(reopened.get(), 2U, &export_info, &error) == UASSET_OK);
            CHECK(name_at(reopened.get(), static_cast<std::uint32_t>(
                                              export_info.object_name.index)) == "LoadedCopy");
        }
        uasset_buffer_release(bytes);
        uasset_package_transaction_release(transaction);
    }

    /* add_import commit + write/reopen */
    {
        PackageOwner package = open_loaded(loaded_bytes);
        if (package == nullptr) {
            return;
        }
        uasset_package_transaction* transaction = nullptr;
        uasset_error error{};
        CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
        std::uint32_t imported_name = 0U;
        CHECK(uasset_package_transaction_add_name(transaction, "LoadedImport", &imported_name,
                                                  &error) == UASSET_OK);
        uasset_import_info info{};
        info.class_package.index = static_cast<std::int32_t>(N_CORE);
        info.class_name.index = static_cast<std::int32_t>(N_CLASS);
        info.outer_index = -1;
        info.object_name.index = static_cast<std::int32_t>(imported_name);
        std::uint32_t import_index = 0U;
        CHECK(uasset_package_transaction_add_import(transaction, &info, &import_index, &error) ==
              UASSET_OK);
        std::uint8_t* bytes = nullptr;
        std::size_t size = 0U;
        CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
              UASSET_OK);
        CHECK(uasset_package_import_count(package.get()) == 3U);
        const std::vector<std::uint8_t> live_bytes = write_memory(package.get());
        PackageOwner reopened = open_loaded(live_bytes);
        if (reopened != nullptr) {
            CHECK(uasset_package_import_count(reopened.get()) == 3U);
        }
        uasset_buffer_release(bytes);
        uasset_package_transaction_release(transaction);
    }

    /* set_package_flags commit + write/reopen */
    {
        PackageOwner package = open_loaded(loaded_bytes);
        if (package == nullptr) {
            return;
        }
        uasset_package_transaction* transaction = nullptr;
        uasset_error error{};
        CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
        const std::uint32_t flags = 0x00010000U;
        CHECK(uasset_package_transaction_set_package_flags(transaction, flags, &error) ==
              UASSET_OK);
        std::uint8_t* bytes = nullptr;
        std::size_t size = 0U;
        CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
              UASSET_OK);
        const std::vector<std::uint8_t> live_bytes = write_memory(package.get());
        PackageOwner reopened = open_loaded(live_bytes);
        if (reopened != nullptr) {
            uasset_package_info info{};
            CHECK(uasset_package_get_info(reopened.get(), &info, &error) == UASSET_OK);
            CHECK(info.package_flags == flags);
        }
        uasset_buffer_release(bytes);
        uasset_package_transaction_release(transaction);
    }
}

void test_commit_failure_begin_failure_and_live_conflict() {
    PackageOwner package = make_package(1);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_package_transaction* sentinel = reinterpret_cast<uasset_package_transaction*>(0x1);
    uasset_package_transaction* out = sentinel;
    uasset_error error{};
    set_stale_error(error);
    CHECK(uasset_package_transaction_begin(nullptr, &out, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(out == sentinel);

    uasset_package_transaction* transaction = nullptr;
    set_stale_error(error);
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    out = sentinel;
    set_stale_error(error);
    CHECK(uasset_package_transaction_begin(package.get(), &out, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    check_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(out == sentinel);

    std::uint32_t ignored = 0U;
    CHECK(uasset_package_transaction_add_name(transaction, "StagedName", &ignored, &error) ==
          UASSET_OK);

    /* Invalid write options fail commit while leaving outputs and transaction open. */
    std::uint8_t sentinel_byte = 0xAAU;
    std::uint8_t* out_data = &sentinel_byte;
    std::size_t out_size = 777U;
    uasset_write_options bad_options{};
    bad_options.struct_size = 1U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_commit(transaction, &bad_options, &out_data, &out_size,
                                            &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(out_data == &sentinel_byte && out_size == 777U);
    CHECK(uasset_package_transaction_package(transaction) != nullptr);

    /* Concurrent live mutation causes commit conflict with strong failure guarantees. */
    CHECK(uasset_package_set_package_flags(package.get(), 0x00010000U, &error) == UASSET_OK);
    set_stale_error(error);
    CHECK(uasset_package_transaction_commit(transaction, nullptr, &out_data, &out_size, &error) ==
          UASSET_ERROR_PRESERVATION);
    check_error(error, UASSET_ERROR_PRESERVATION);
    CHECK(out_data == &sentinel_byte && out_size == 777U);
    CHECK(uasset_package_transaction_package(transaction) != nullptr);
    uasset_package_info info{};
    CHECK(uasset_package_get_info(package.get(), &info, &error) == UASSET_OK);
    CHECK(info.package_flags == 0x00010000U);

    /* Transaction remains closeable and repeated close/commit calls are safe. */
    uasset_package_transaction_rollback(transaction);
    CHECK(uasset_package_transaction_package(transaction) == nullptr);
    uasset_package_transaction_rollback(transaction);
    set_stale_error(error);
    CHECK(uasset_package_transaction_commit(transaction, nullptr, &out_data, &out_size, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    check_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(out_data == &sentinel_byte && out_size == 777U);
    CHECK(uasset_package_transaction_commit(transaction, nullptr, &out_data, &out_size, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_package_transaction_release(transaction);
}

void test_borrowed_handle_safety_and_snapshot_rotation() {
    PackageOwner package = make_package(1);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_package_transaction* transaction = nullptr;
    uasset_error error{};
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    uasset_package* borrowed = uasset_package_transaction_package(transaction);
    CHECK(borrowed != nullptr);
    if (borrowed == nullptr) {
        uasset_package_transaction_release(transaction);
        return;
    }
    uasset_package_transaction* nested = reinterpret_cast<uasset_package_transaction*>(0x1);
    set_stale_error(error);
    CHECK(uasset_package_transaction_begin(borrowed, &nested, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    check_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(nested == reinterpret_cast<uasset_package_transaction*>(0x1));

    /* Releasing the borrowed handle is a safe no-op. */
    uasset_package_release(borrowed);
    CHECK(uasset_package_export_count(borrowed) == 1U);
    std::uint32_t name_index = 0U;
    CHECK(uasset_package_transaction_add_name(transaction, "AfterBorrowRelease", &name_index,
                                              &error) == UASSET_OK);

    /* Snapshot captured from borrowed handle is invalidated by commit. */
    uasset_property_snapshot* snapshot = nullptr;
    const uasset_status read = uasset_package_read_properties(borrowed, 0U, &snapshot, &error);
    CHECK(read == UASSET_OK);
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
          UASSET_OK);
    if (snapshot != nullptr) {
        uasset_property_edit edit{};
        edit.struct_size = sizeof(edit);
        edit.kind = UASSET_PROPERTY_EDIT_INT64;
        edit.integer = 12;
        set_stale_error(error);
        CHECK(uasset_property_snapshot_apply_edit(borrowed, snapshot, 0U, &edit, &error) ==
              UASSET_ERROR_PRESERVATION);
        check_error(error, UASSET_ERROR_PRESERVATION);
        uasset_property_snapshot_release(snapshot);
    }
    uasset_buffer_release(bytes);
    /* Releasing borrowed after commit is still a safe no-op. */
    uasset_package_release(borrowed);
    uasset_package_transaction_release(transaction);

    /* Rollback invalidates borrowed snapshots but leaves live owner snapshots valid. */
    uasset_property_snapshot* live_snapshot = nullptr;
    CHECK(uasset_package_read_properties(package.get(), 0U, &live_snapshot, &error) == UASSET_OK);
    uasset_package_transaction* second = nullptr;
    CHECK(uasset_package_transaction_begin(package.get(), &second, &error) == UASSET_OK);
    uasset_package* second_borrowed = uasset_package_transaction_package(second);
    CHECK(second_borrowed != nullptr);
    if (second_borrowed != nullptr) {
        uasset_property_snapshot* rollback_snapshot = nullptr;
        CHECK(uasset_package_read_properties(second_borrowed, 0U, &rollback_snapshot, &error) ==
              UASSET_OK);
        uasset_package_transaction_rollback(second);
        if (rollback_snapshot != nullptr) {
            uasset_property_edit edit{};
            edit.struct_size = sizeof(edit);
            edit.kind = UASSET_PROPERTY_EDIT_INT64;
            edit.integer = 13;
            set_stale_error(error);
            CHECK(uasset_property_snapshot_apply_edit(second_borrowed, rollback_snapshot, 0U, &edit,
                                                      &error) == UASSET_ERROR_PRESERVATION);
            check_error(error, UASSET_ERROR_PRESERVATION);
            uasset_property_snapshot_release(rollback_snapshot);
        }
    }
    if (live_snapshot != nullptr) {
        uasset_property_edit edit{};
        edit.struct_size = sizeof(edit);
        edit.kind = UASSET_PROPERTY_EDIT_INT64;
        edit.integer = 12;
        CHECK(uasset_property_snapshot_apply_edit(package.get(), live_snapshot, 0U, &edit,
                                                  &error) == UASSET_OK);
        uasset_property_snapshot_release(live_snapshot);
    }
    uasset_package_transaction_release(second);
}

void test_closed_error_null_and_ordering() {
    PackageOwner package = make_package(1);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_package_transaction* transaction = nullptr;
    uasset_error error{};
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    uasset_package_transaction_rollback(transaction);

    std::uint32_t index = 0U;
    uasset_import_info import{};
    uasset_transaction_export_patch patch{};
    uasset_transaction_duplicate_options duplicate{};
    uasset_transaction_remove_import_options remove_import{};
    uasset_transaction_remove_export_options remove_export{};
    uasset_transaction_soft_path_desc soft_path{};
    uasset_write_options write_options{};
    std::uint8_t* out_data = nullptr;
    std::size_t out_size = 0U;
    const std::uint8_t byte = 0U;

    CHECK(uasset_package_transaction_add_name(transaction, nullptr, nullptr, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_rename_name(transaction, 0U, nullptr, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_remove_name(transaction, 0U, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_add_import(transaction, nullptr, nullptr, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_add_or_reuse_import(transaction, &import, &index, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_modify_import(transaction, 0U, nullptr, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_remove_import(transaction, 0U, &remove_import, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    check_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_add_export(transaction, nullptr, &byte, 1U, nullptr,
                                                nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_duplicate_export(
              transaction, 0U, &duplicate, nullptr, nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_modify_export(transaction, 0U, &patch, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_set_export_payload(
              transaction, 0U, &byte, 1U, 0, 0, nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_remove_export(transaction, 0U, &remove_export, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_add_soft_object_path(
              transaction, &soft_path, nullptr, nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_remove_soft_object_path(transaction, 0U, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_refresh_dependencies(transaction, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_set_package_flags(transaction, 0U, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_set_package_flags(transaction, 0xFFFFFFFFU, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_validate(transaction, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_commit(transaction, nullptr, &out_data, &out_size, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_commit(transaction, &write_options, nullptr, nullptr,
                                            nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_transaction_package(transaction) == nullptr);
    CHECK(uasset_package_transaction_package(nullptr) == nullptr);
    uasset_package_transaction_rollback(nullptr);
    uasset_package_transaction_release(nullptr);
    uasset_package_transaction_release(transaction);
}

void test_reserved_fields_flags_and_size_bounds() {
    PackageOwner package = make_package(1);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::uint32_t import_count = uasset_package_import_count(package.get());
    const std::uint32_t export_count = uasset_package_export_count(package.get());
    uasset_error error{};

    uasset_import_info import{};
    uasset_import_info bad_import{};
    bad_import.class_package.index = static_cast<std::int32_t>(N_CORE);
    bad_import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    bad_import.object_name.index = static_cast<std::int32_t>(N_ASSET);
    bad_import.reserved[1] = 1U;
    std::uint32_t out_index = 99U;
    set_stale_error(error);
    CHECK(uasset_package_add_import(package.get(), &bad_import, &out_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(out_index == 99U && uasset_package_import_count(package.get()) == import_count);

    uasset_export_info bad_export{};
    bad_export.class_index = -2;
    bad_export.object_name.index = static_cast<std::int32_t>(N_EXPORT_A);
    bad_export.first_export_dependency = -1;
    bad_export.reserved[2] = 1U;
    const std::uint8_t byte = 0U;
    set_stale_error(error);
    CHECK(uasset_package_add_export(package.get(), &bad_export, &byte, 1U, &out_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(out_index == 99U && uasset_package_export_count(package.get()) == export_count);

    /* Oversized live payload sizes are rejected before span construction. */
    const std::size_t huge = std::numeric_limits<std::size_t>::max();
    set_stale_error(error);
    CHECK(uasset_package_add_export(package.get(), &bad_export, &byte, huge, &out_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    set_stale_error(error);
    CHECK(uasset_package_set_export_payload(package.get(), 0U, &byte, huge, 0, 0, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);

    uasset_package_transaction* transaction = nullptr;
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);

    uasset_import_info tx_import{};
    tx_import.class_package.index = static_cast<std::int32_t>(N_CORE);
    tx_import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    tx_import.object_name.index = static_cast<std::int32_t>(N_ASSET);
    tx_import.reserved[0] = 2U;
    out_index = 88U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_add_import(transaction, &tx_import, &out_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(out_index == 88U);

    tx_import.reserved[0] = 2U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_add_or_reuse_import(transaction, &tx_import, &out_index,
                                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(out_index == 88U);
    tx_import.reserved[0] = 0U;
    import = {};
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.object_name.index = static_cast<std::int32_t>(N_ASSET);
    import.reserved[1] = 1U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_modify_import(transaction, 0U, &import, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);

    /* add_or_reuse conversion test above used valid reserved; ensure out_index changed only next.
     */
    uasset_export_info tx_export{};
    tx_export.class_index = -2;
    tx_export.object_name.index = static_cast<std::int32_t>(N_EXPORT_A);
    tx_export.first_export_dependency = -1;
    tx_export.reserved[0] = 1U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_add_export(transaction, &tx_export, &byte, 1U, &out_index,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    tx_export.reserved[0] = 0U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_add_export(transaction, &tx_export, &byte, huge, &out_index,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    set_stale_error(error);
    CHECK(uasset_package_transaction_set_export_payload(transaction, 0U, &byte, huge, 0, 0,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);

    uasset_transaction_export_patch patch{};
    patch.struct_size = sizeof(patch);
    patch.reserved = 1U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_modify_export(transaction, 0U, &patch, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    patch.reserved = 0U;
    patch.struct_size = sizeof(patch) - 1U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_modify_export(transaction, 0U, &patch, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);

    uasset_transaction_duplicate_options duplicate{};
    duplicate.struct_size = sizeof(duplicate);
    duplicate.reserved = 3U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_duplicate_export(transaction, 0U, &duplicate, &out_index,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    duplicate.reserved = 0U;
    duplicate.flags = UASSET_TRANSACTION_DUPLICATE_INCLUDE_DESCENDANTS;
    out_index = 88U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_duplicate_export(transaction, 0U, &duplicate, &out_index,
                                                      &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(out_index == 1U);
    uasset_package* staged = uasset_package_transaction_package(transaction);
    CHECK(staged != nullptr && uasset_package_export_count(staged) == 2U);
    if (staged != nullptr) {
        uasset_export_info source_export{};
        uasset_export_info duplicate_export{};
        CHECK(uasset_package_get_export(staged, 0U, &source_export, &error) == UASSET_OK);
        CHECK(uasset_package_get_export(staged, out_index, &duplicate_export, &error) == UASSET_OK);
        CHECK(source_export.object_name.index != duplicate_export.object_name.index);
    }

    uasset_transaction_remove_import_options remove_import{};
    remove_import.struct_size = sizeof(remove_import);
    remove_import.flags = UASSET_TRANSACTION_REMOVE_DESCENDANTS;
    set_stale_error(error);
    CHECK(uasset_package_transaction_remove_import(transaction, 0U, &remove_import, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    remove_import.struct_size = 1U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_remove_import(transaction, 0U, &remove_import, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);

    uasset_transaction_remove_export_options remove_export{};
    remove_export.struct_size = 1U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_remove_export(transaction, 0U, &remove_export, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);

    uasset_package_transaction_rollback(transaction);
    uasset_package_transaction_release(transaction);
}

void test_soft_path_variants_utf8_and_transitions() {
    PackageOwner package = make_package(0);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_package_transaction* transaction = nullptr;
    uasset_error error{};
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);

    uasset_transaction_soft_path_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.variant = UASSET_TRANSACTION_SOFT_PATH_MODERN;
    desc.package_name.index = static_cast<std::int32_t>(N_PACKAGE);
    desc.asset_name.index = static_cast<std::int32_t>(N_ASSET);
    desc.sub_path = "Sub";
    std::uint32_t index = 0U;
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
          UASSET_OK);
    CHECK(index == 0U);

    /* Invalid UTF-8 modern sub-path is rejected. */
    desc.sub_path = "\xFF\xFE";
    index = 77U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(index == 77U);

    /* Unknown variant and invalid name references are rejected. */
    desc.sub_path = "Sub";
    desc.variant = 99U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    desc.variant = UASSET_TRANSACTION_SOFT_PATH_MODERN;
    desc.package_name.index = 999;
    set_stale_error(error);
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    desc.package_name.index = static_cast<std::int32_t>(N_PACKAGE);

    /* Legacy variants are rejected on modern gate package. */
    desc.variant = UASSET_TRANSACTION_SOFT_PATH_LEGACY_FNAME_FSTRING;
    desc.legacy_asset_path.index = static_cast<std::int32_t>(N_ASSET);
    desc.legacy_sub_path = "LegacySub";
    set_stale_error(error);
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    desc.variant = UASSET_TRANSACTION_SOFT_PATH_LEGACY_FSTRING_ONLY;
    desc.legacy_full_path = "/Game/Test/Asset";
    set_stale_error(error);
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);

    /* Evidence: invalid descriptor struct_size and null arguments. */
    desc.struct_size = 1U;
    set_stale_error(error);
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    desc.struct_size = sizeof(desc);

    /* Empty->nonempty commit, then remove->empty transition. */
    desc.variant = UASSET_TRANSACTION_SOFT_PATH_MODERN;
    desc.sub_path = nullptr;
    desc.package_name.index = static_cast<std::int32_t>(N_PACKAGE);
    desc.asset_name.index = static_cast<std::int32_t>(N_ASSET);
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
          UASSET_OK);
    CHECK(index == 1U);
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
          UASSET_OK);
    CHECK(uasset_package_soft_object_path_count(package.get()) == 2U);
    const std::vector<std::uint8_t> live_bytes = write_memory(package.get());
    PackageOwner reopened = open_loaded(live_bytes);
    if (reopened != nullptr) {
        CHECK(uasset_package_soft_object_path_count(reopened.get()) == 2U);
    }
    uasset_buffer_release(bytes);
    uasset_package_transaction_release(transaction);

    transaction = nullptr;
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    CHECK(uasset_package_transaction_remove_soft_object_path(transaction, 0U, &error) == UASSET_OK);
    CHECK(uasset_package_transaction_remove_soft_object_path(transaction, 0U, &error) == UASSET_OK);
    bytes = nullptr;
    size = 0U;
    CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
          UASSET_OK);
    CHECK(uasset_package_soft_object_path_count(package.get()) == 0U);
    uasset_buffer_release(bytes);
    uasset_package_transaction_release(transaction);

    /* Version gate: table is unavailable before UE5 1008. */
    transaction = nullptr;
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    uasset_package* staged = uasset_package_transaction_package(transaction);
    CHECK(staged != nullptr);
    if (staged != nullptr) {
        staged->package.summary.versions.ue5 = 1006;
    }
    desc.variant = UASSET_TRANSACTION_SOFT_PATH_MODERN;
    desc.sub_path = "Old";
    set_stale_error(error);
    CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    check_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_package_transaction_rollback(transaction);
    uasset_package_transaction_release(transaction);

    /* Legacy packages lack the soft-path table for every variant. */
    transaction = nullptr;
    CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) == UASSET_OK);
    staged = uasset_package_transaction_package(transaction);
    CHECK(staged != nullptr);
    if (staged != nullptr) {
        staged->package.summary.versions.ue5 = 0;
        staged->package.summary.versions.ue4 = 514;
    }
    for (std::uint32_t variant = UASSET_TRANSACTION_SOFT_PATH_MODERN;
         variant <= UASSET_TRANSACTION_SOFT_PATH_LEGACY_FSTRING_ONLY; ++variant) {
        desc.variant = variant;
        desc.sub_path = "Sub";
        desc.legacy_asset_path.index = static_cast<std::int32_t>(N_ASSET);
        desc.legacy_sub_path = "LegacySub";
        desc.legacy_full_path = "/Game/Test/Asset";
        set_stale_error(error);
        CHECK(uasset_package_transaction_add_soft_object_path(transaction, &desc, &index, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        check_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
    uasset_package_transaction_rollback(transaction);
    uasset_package_transaction_release(transaction);
    /* Legacy variants are rejected on every package that has the table: the
     * table gate requires UE5 >= 1008 while legacy variants require < 1007. */
}

void test_name_import_modify_remove_and_payload_replace() {
    uasset_error error{};
    {
        PackageOwner package = make_package(0);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_package_transaction* transaction = nullptr;
            CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) ==
                  UASSET_OK);
            CHECK(uasset_package_transaction_rename_name(transaction, N_HEALTH, "RenamedHealth",
                                                         &error) == UASSET_OK);
            std::uint8_t* bytes = nullptr;
            std::size_t size = 0U;
            CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
                  UASSET_OK);
            CHECK(name_at(package.get(), N_HEALTH) == "RenamedHealth");
            const std::vector<std::uint8_t> rename_bytes = write_memory(package.get());
            PackageOwner reopened = open_loaded(rename_bytes);
            if (reopened != nullptr) {
                CHECK(name_at(reopened.get(), N_HEALTH) == "RenamedHealth");
            }
            uasset_buffer_release(bytes);
            uasset_package_transaction_release(transaction);

            transaction = nullptr;
            CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) ==
                  UASSET_OK);
            CHECK(uasset_package_transaction_remove_name(transaction, N_HEALTH, &error) ==
                  UASSET_OK);
            bytes = nullptr;
            size = 0U;
            CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
                  UASSET_OK);
            CHECK(uasset_package_name_count(package.get()) == N_COUNT - 1U);
            const std::vector<std::uint8_t> remove_bytes = write_memory(package.get());
            PackageOwner remove_reopened = open_loaded(remove_bytes);
            if (remove_reopened != nullptr) {
                CHECK(uasset_package_name_count(remove_reopened.get()) == N_COUNT - 1U);
            }
            uasset_buffer_release(bytes);
            uasset_package_transaction_release(transaction);
        }
    }
    {
        PackageOwner package = make_package(1);
        CHECK(package != nullptr);
        if (package != nullptr) {
            const std::uint8_t* before_data = nullptr;
            std::size_t before_size = 0U;
            CHECK(uasset_package_get_export_payload(package.get(), 0U, &before_data, &before_size,
                                                    &error) == UASSET_OK);
            const std::vector<std::uint8_t> before_payload(before_data, before_data + before_size);

            std::uint8_t replacement[256]{};
            const std::size_t replacement_size =
                build_payload(replacement, N_HEALTH, N_INT_PROPERTY, 55);
            uasset_package_transaction* transaction = nullptr;
            CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) ==
                  UASSET_OK);
            CHECK(uasset_package_transaction_set_export_payload(
                      transaction, 0U, replacement, replacement_size, 0,
                      static_cast<std::int64_t>(replacement_size - 4U), &error) == UASSET_OK);
            std::uint8_t* bytes = nullptr;
            std::size_t size = 0U;
            CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
                  UASSET_OK);
            const std::uint8_t* after_data = nullptr;
            std::size_t after_size = 0U;
            CHECK(uasset_package_get_export_payload(package.get(), 0U, &after_data, &after_size,
                                                    &error) == UASSET_OK);
            CHECK(after_size == before_payload.size());
            CHECK(std::memcmp(after_data, before_payload.data(), after_size) != 0);
            uasset_buffer_release(bytes);
            uasset_package_transaction_release(transaction);
        }
    }
    {
        PackageOwner package = make_package(1);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_error error{};
            /* modify_import, add_import and remove_import round-trip through write/reopen. */
            uasset_package_transaction* transaction = nullptr;
            CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) ==
                  UASSET_OK);
            std::uint32_t third_import = 0U;
            uasset_import_info extra_import{};
            extra_import.class_package.index = static_cast<std::int32_t>(N_CORE);
            extra_import.class_name.index = static_cast<std::int32_t>(N_CLASS);
            extra_import.object_name.index = static_cast<std::int32_t>(N_EXPORT_B);
            CHECK(uasset_package_transaction_add_import(transaction, &extra_import, &third_import,
                                                        &error) == UASSET_OK);
            CHECK(third_import == 2U);
            extra_import.import_optional = 1U;
            CHECK(uasset_package_transaction_modify_import(transaction, third_import, &extra_import,
                                                           &error) == UASSET_OK);
            std::uint8_t* bytes = nullptr;
            std::size_t size = 0U;
            CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
                  UASSET_OK);
            CHECK(uasset_package_import_count(package.get()) == 3U);
            uasset_import_info reread{};
            CHECK(uasset_package_get_import(package.get(), 2U, &reread, &error) == UASSET_OK);
            CHECK(reread.import_optional == 1U);
            const std::vector<std::uint8_t> import_bytes = write_memory(package.get());
            PackageOwner import_reopened = open_loaded(import_bytes);
            if (import_reopened != nullptr) {
                CHECK(uasset_package_import_count(import_reopened.get()) == 3U);
                uasset_import_info reopened_import{};
                CHECK(uasset_package_get_import(import_reopened.get(), 2U, &reopened_import,
                                                &error) == UASSET_OK);
                CHECK(reopened_import.import_optional == 1U);
            }
            uasset_buffer_release(bytes);
            uasset_package_transaction_release(transaction);

            transaction = nullptr;
            CHECK(uasset_package_transaction_begin(package.get(), &transaction, &error) ==
                  UASSET_OK);
            CHECK(uasset_package_transaction_remove_import(transaction, 2U, nullptr, &error) ==
                  UASSET_OK);
            bytes = nullptr;
            size = 0U;
            CHECK(uasset_package_transaction_commit(transaction, nullptr, &bytes, &size, &error) ==
                  UASSET_OK);
            CHECK(uasset_package_import_count(package.get()) == 2U);
            const std::vector<std::uint8_t> removed_bytes = write_memory(package.get());
            PackageOwner removed_reopened = open_loaded(removed_bytes);
            if (removed_reopened != nullptr) {
                CHECK(uasset_package_import_count(removed_reopened.get()) == 2U);
            }
            uasset_buffer_release(bytes);
            uasset_package_transaction_release(transaction);
        }
    }
}

void test_object_authoring_c_abi_contract() {
    PackageOwner package = make_package(1);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::uint8_t script[128]{};
    const std::size_t script_size = build_script(script, N_HEALTH, N_INT_PROPERTY, 9);
    uasset_object_payload_authoring_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.script = script;
    desc.script_size = script_size;
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_OK);
    CHECK(data != nullptr && size == script_size + 4U);
    uasset_buffer_release(data);
    data = nullptr;
    size = 0U;

    /* CDO payload omits the lazy marker and is shorter by four bytes. */
    desc.class_default_object = 1U;
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_OK);
    CHECK(data != nullptr && size == script_size);
    uasset_buffer_release(data);
    data = nullptr;
    size = 0U;

    /* Nonzero lazy GUID annotation on non-CDO succeeds and CDO+lazy is invalid. */
    desc.class_default_object = 0U;
    desc.has_lazy_guid = 1U;
    desc.lazy_guid_words[0] = 1U;
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_OK);
    CHECK(data != nullptr && size == script_size + 20U);
    uasset_buffer_release(data);
    data = nullptr;
    size = 0U;

    desc.class_default_object = 1U;
    set_stale_error(error);
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == nullptr && size == 0U);

    /* Zero lazy GUID, reserved bytes, malformed/opaque and oversized scripts. */
    desc.class_default_object = 0U;
    desc.lazy_guid_words[0] = 0U;
    set_stale_error(error);
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    desc.has_lazy_guid = 0U;
    desc.reserved[1] = 1U;
    set_stale_error(error);
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    desc.reserved[1] = 0U;

    desc.struct_size = 1U;
    set_stale_error(error);
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    desc.struct_size = sizeof(desc);

    const std::uint8_t opaque[2] = {0x7FU, 0x11U};
    desc.script = opaque;
    desc.script_size = sizeof(opaque);
    set_stale_error(error);
    const uasset_status malformed =
        uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error);
    CHECK(malformed == UASSET_ERROR_MALFORMED_PROPERTY ||
          malformed == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(data == nullptr && size == 0U);
    desc.script = nullptr;
    desc.script_size = 0U;
    set_stale_error(error);
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);

    desc.script = script;
    desc.script_size = std::numeric_limits<std::size_t>::max();
    set_stale_error(error);
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_error(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == nullptr && size == 0U);

    /* Byte-swapped package authoring honors package byte order. */
    package->package.byte_swapped = true;
    package->package.summary.byte_swapped = true;
    std::uint8_t swapped_script[128]{};
    const std::size_t swapped_size =
        build_script_order(swapped_script, N_HEALTH, N_INT_PROPERTY, 17, true);
    desc.script = swapped_script;
    desc.script_size = swapped_size;
    data = nullptr;
    size = 0U;
    set_stale_error(error);
    CHECK(uasset_package_author_object_payload(package.get(), &desc, &data, &size, &error) ==
          UASSET_OK);
    CHECK(data != nullptr && size == swapped_size + 4U);
    uasset_buffer_release(data);
}

} // namespace

int main() {
    test_loaded_transaction_operations();
    test_commit_failure_begin_failure_and_live_conflict();
    test_borrowed_handle_safety_and_snapshot_rotation();
    test_closed_error_null_and_ordering();
    test_reserved_fields_flags_and_size_bounds();
    test_soft_path_variants_utf8_and_transitions();
    test_name_import_modify_remove_and_payload_replace();
    test_object_authoring_c_abi_contract();
    if (GFailures == 0) {
        std::printf("[PASS] unit.api.package_transaction_c_abi\n");
        return 0;
    }
    std::fprintf(stderr, "%d transaction C ABI check(s) failed\n", GFailures);
    return 1;
}
