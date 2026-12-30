// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_authoring.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/references.h>
#include <libuasset/advanced/package/transaction.h>
#include <libuasset/libuasset.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"

using namespace allocation_test;

namespace {

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_INT_PROPERTY,
    N_COUNT_PROP,
    N_ADDED,
    N_COPIED,
    N_COUNT
};

const char* const GNames[N_COUNT] = {"None",  "/Script/CoreUObject", "Package", "Class", "Object",
                                     "Asset", "IntProperty",         "Count",   "Added", "Copied"};

void put_u32(std::uint8_t* out, std::size_t& pos, std::uint32_t value) {
    for (unsigned index = 0U; index < 4U; ++index) {
        out[pos++] = static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU);
    }
}

void put_name(std::uint8_t* out, std::size_t& pos, std::uint32_t index) {
    put_u32(out, pos, index);
    put_u32(out, pos, 0U);
}

void build_payload(std::uint8_t* payload, std::size_t& payload_size, std::size_t& script_end,
                   std::uint32_t object_name, int value) {
    std::memset(payload, 0, 256U);
    std::size_t at = 0U;
    payload[at++] = 0U;
    put_name(payload, at, N_COUNT_PROP);
    put_name(payload, at, N_INT_PROPERTY);
    put_u32(payload, at, 0U);
    put_u32(payload, at, 4U);
    payload[at++] = 0U;
    put_u32(payload, at, static_cast<std::uint32_t>(value));
    put_name(payload, at, N_NONE);
    script_end = at;
    put_u32(payload, at, 0U);
    payload_size = at;
    (void)object_name;
}

uasset_package* make_sweep_package(int export_count) {
    uasset_package* package = uasset_package_create(nullptr);
    if (package == nullptr) {
        return nullptr;
    }
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < static_cast<std::uint32_t>(N_COUNT); ++name) {
        if (uasset_package_add_name(package, GNames[name], &index, nullptr) != UASSET_OK ||
            index != name) {
            uasset_package_release(package);
            return nullptr;
        }
    }
    uasset_import_info import{};
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    if (uasset_package_add_import(package, &import, &index, nullptr) != UASSET_OK) {
        uasset_package_release(package);
        return nullptr;
    }
    import = {};
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    if (uasset_package_add_import(package, &import, &index, nullptr) != UASSET_OK) {
        uasset_package_release(package);
        return nullptr;
    }
    for (int export_index = 0; export_index < export_count; ++export_index) {
        std::uint8_t payload[256]{};
        std::size_t payload_size = 0U;
        std::size_t script_end = 0U;
        const std::uint32_t object_name =
            static_cast<std::uint32_t>(export_index == 0 ? N_ASSET : N_ADDED);
        build_payload(payload, payload_size, script_end, object_name, 3 + export_index);
        uasset_export_info entry{};
        entry.class_index = -2;
        entry.object_name.index = static_cast<std::int32_t>(object_name);
        entry.first_export_dependency = -1;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
        std::uint32_t out_index = 0U;
        if (uasset_package_add_export(package, &entry, payload, payload_size, &out_index,
                                      nullptr) != UASSET_OK ||
            out_index != static_cast<std::uint32_t>(export_index)) {
            uasset_package_release(package);
            return nullptr;
        }
    }
    return package;
}

bool begin_prepared(int export_count, uasset_package*& package,
                    uasset_package_transaction*& transaction) {
    package = make_sweep_package(export_count);
    if (package == nullptr) {
        return false;
    }
    uasset_error error{};
    if (uasset_package_transaction_begin(package, &transaction, &error) != UASSET_OK) {
        uasset_package_release(package);
        package = nullptr;
        return false;
    }
    return true;
}

std::vector<std::uint8_t> write_memory(uasset_package* package) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    if (uasset_package_write_memory(package, nullptr, &data, &size, &error) != UASSET_OK) {
        uasset_buffer_release(data);
        return {};
    }
    std::vector<std::uint8_t> bytes;
    if (data != nullptr) {
        bytes.assign(data, data + size);
    }
    uasset_buffer_release(data);
    return bytes;
}

template <typename Context, typename Prepare, typename Operation, typename Verify, typename Cleanup>
void sweep_transaction_case(const char* label, Prepare prepare, Operation operation, Verify verify,
                            Cleanup cleanup) {
    const long baseline = live_allocations();
    sweep_allocation_failures(label, [&](long failure_index) {
        Context context{};
        uasset_package* package = nullptr;
        uasset_package_transaction* transaction = nullptr;
        const bool prepared = prepare(package, transaction, context);
        check(prepared, "prepared", __LINE__);
        if (!prepared) {
            if (transaction != nullptr) {
                uasset_package_transaction_release(transaction);
            }
            if (package != nullptr) {
                uasset_package_release(package);
            }
            return SweepResult{};
        }
        std::size_t staged_before_size = 0U;
        std::uint64_t staged_before_hash = 0U;
        {
            const std::vector<std::uint8_t> staged_before =
                transaction != nullptr
                    ? write_memory(uasset_package_transaction_package(transaction))
                    : std::vector<std::uint8_t>{};
            staged_before_size = staged_before.size();
            for (const std::uint8_t byte : staged_before) {
                staged_before_hash = (staged_before_hash * 1099511628211ULL) ^ byte;
            }
        }
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return operation(package, transaction, context, &error);
        });
        if (result.status == UASSET_OK) {
            check(error.code == UASSET_OK, "error.code == UASSET_OK", __LINE__);
        } else if (!result.escaped_exception) {
            check_structured_internal(error);
            if (staged_before_size != 0U && transaction != nullptr &&
                uasset_package_transaction_package(transaction) != nullptr) {
                const std::vector<std::uint8_t> staged_after =
                    write_memory(uasset_package_transaction_package(transaction));
                std::uint64_t staged_after_hash = 0U;
                for (const std::uint8_t byte : staged_after) {
                    staged_after_hash = (staged_after_hash * 1099511628211ULL) ^ byte;
                }
                check(staged_after.size() == staged_before_size &&
                          staged_after_hash == staged_before_hash,
                      "staged unchanged on failure", __LINE__);
            }
        }
        verify(context, result);
        cleanup(context);
        uasset_package_transaction_release(transaction);
        uasset_package_release(package);
        if (live_allocations() != baseline) {
            std::fprintf(stderr, "allocation imbalance for %s at failure index %ld: %ld vs %ld\n",
                         label, failure_index, live_allocations(), baseline);
        }
        check(live_allocations() == baseline, "live_allocations() == baseline", __LINE__);
        return result;
    });
}

struct IndexContext {
    std::uint32_t index = 77U;
};

void sweep_transaction_operations() {
    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_add_name",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            return begin_prepared(1, package, tx);
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext& context,
           uasset_error* error) {
            return uasset_package_transaction_add_name(tx, "SweptName", &context.index, error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_rename_name",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext& context) {
            package = make_sweep_package(0);
            if (package == nullptr) {
                return false;
            }
            uasset_error error{};
            if (uasset_package_add_name(package, "RenameMe", &context.index, &error) != UASSET_OK) {
                return false;
            }
            return uasset_package_transaction_begin(package, &tx, &error) == UASSET_OK;
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext& context,
           uasset_error* error) {
            return uasset_package_transaction_rename_name(tx, context.index, "Renamed", error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_remove_name",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext& context) {
            package = make_sweep_package(0);
            if (package == nullptr) {
                return false;
            }
            uasset_error error{};
            if (uasset_package_add_name(package, "RemovableName", &context.index, &error) !=
                UASSET_OK) {
                return false;
            }
            return uasset_package_transaction_begin(package, &tx, &error) == UASSET_OK;
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext& context,
           uasset_error* error) {
            return uasset_package_transaction_remove_name(tx, context.index, error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_add_import",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            return begin_prepared(1, package, tx);
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext& context,
           uasset_error* error) {
            uasset_import_info info{};
            info.class_package.index = static_cast<std::int32_t>(N_CORE);
            info.class_name.index = static_cast<std::int32_t>(N_CLASS);
            info.outer_index = -1;
            info.object_name.index = static_cast<std::int32_t>(N_COUNT_PROP);
            return uasset_package_transaction_add_import(tx, &info, &context.index, error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_add_or_reuse_import",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            return begin_prepared(1, package, tx);
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext& context,
           uasset_error* error) {
            uasset_import_info info{};
            info.class_package.index = static_cast<std::int32_t>(N_CORE);
            info.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
            info.object_name.index = static_cast<std::int32_t>(N_CORE);
            return uasset_package_transaction_add_or_reuse_import(tx, &info, &context.index, error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_modify_import",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            return begin_prepared(1, package, tx);
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext&, uasset_error* error) {
            uasset_import_info info{};
            info.class_package.index = static_cast<std::int32_t>(N_CORE);
            info.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
            info.object_name.index = static_cast<std::int32_t>(N_CORE);
            return uasset_package_transaction_modify_import(tx, 0U, &info, error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_remove_import",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext& context) {
            package = make_sweep_package(1);
            if (package == nullptr) {
                return false;
            }
            uasset_import_info info{};
            info.class_package.index = static_cast<std::int32_t>(N_CORE);
            info.class_name.index = static_cast<std::int32_t>(N_CLASS);
            info.object_name.index = static_cast<std::int32_t>(N_COUNT_PROP);
            uasset_error error{};
            if (uasset_package_add_import(package, &info, &context.index, &error) != UASSET_OK) {
                return false;
            }
            return uasset_package_transaction_begin(package, &tx, &error) == UASSET_OK;
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext& context,
           uasset_error* error) {
            return uasset_package_transaction_remove_import(tx, context.index, nullptr, error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_add_export",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            return begin_prepared(1, package, tx);
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext& context,
           uasset_error* error) {
            std::uint8_t payload[256]{};
            std::size_t payload_size = 0U;
            std::size_t script_end = 0U;
            build_payload(payload, payload_size, script_end, N_COPIED, 21);
            uasset_export_info info{};
            info.class_index = -2;
            info.object_name.index = static_cast<std::int32_t>(N_COPIED);
            info.first_export_dependency = -1;
            info.script_serialization_start_offset = 0;
            info.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
            return uasset_package_transaction_add_export(tx, &info, payload, payload_size,
                                                         &context.index, error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_duplicate_export",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            return begin_prepared(1, package, tx);
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext& context,
           uasset_error* error) {
            uasset_transaction_duplicate_options options{};
            options.struct_size = sizeof(options);
            options.flags = UASSET_TRANSACTION_DUPLICATE_HAS_OBJECT_NAME;
            options.object_name_text = "CopiedExport";
            return uasset_package_transaction_duplicate_export(tx, 0U, &options, &context.index,
                                                               error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_modify_export",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            return begin_prepared(1, package, tx);
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext&, uasset_error* error) {
            uasset_transaction_export_patch patch{};
            patch.struct_size = sizeof(patch);
            patch.field_flags = UASSET_TRANSACTION_PATCH_IS_ASSET;
            patch.is_asset = 1U;
            return uasset_package_transaction_modify_export(tx, 0U, &patch, error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_set_export_payload",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            return begin_prepared(1, package, tx);
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext&, uasset_error* error) {
            std::uint8_t payload[256]{};
            std::size_t payload_size = 0U;
            std::size_t script_end = 0U;
            build_payload(payload, payload_size, script_end, N_ASSET, 9);
            return uasset_package_transaction_set_export_payload(
                tx, 0U, payload, payload_size, 0, static_cast<std::int64_t>(script_end), error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_remove_export",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            return begin_prepared(2, package, tx);
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext&, uasset_error* error) {
            return uasset_package_transaction_remove_export(tx, 0U, nullptr, error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_add_soft_object_path",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            return begin_prepared(0, package, tx);
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext& context,
           uasset_error* error) {
            uasset_transaction_soft_path_desc desc{};
            desc.struct_size = sizeof(desc);
            desc.variant = UASSET_TRANSACTION_SOFT_PATH_MODERN;
            desc.package_name.index = static_cast<std::int32_t>(N_PACKAGE);
            desc.asset_name.index = static_cast<std::int32_t>(N_ASSET);
            desc.sub_path = "Sub";
            return uasset_package_transaction_add_soft_object_path(tx, &desc, &context.index,
                                                                   error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_remove_soft_object_path",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            if (!begin_prepared(0, package, tx)) {
                return false;
            }
            uasset_transaction_soft_path_desc desc{};
            desc.struct_size = sizeof(desc);
            desc.variant = UASSET_TRANSACTION_SOFT_PATH_MODERN;
            desc.package_name.index = static_cast<std::int32_t>(N_PACKAGE);
            desc.asset_name.index = static_cast<std::int32_t>(N_ASSET);
            desc.sub_path = "Sub";
            uasset_error error{};
            std::uint32_t index = 0U;
            return uasset_package_transaction_add_soft_object_path(tx, &desc, &index, &error) ==
                   UASSET_OK;
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext&, uasset_error* error) {
            return uasset_package_transaction_remove_soft_object_path(tx, 0U, error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_refresh_dependencies",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            return begin_prepared(1, package, tx);
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext&, uasset_error* error) {
            return uasset_package_transaction_refresh_dependencies(tx, error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_set_package_flags",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            return begin_prepared(1, package, tx);
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext&, uasset_error* error) {
            return uasset_package_transaction_set_package_flags(tx, 0U, error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    sweep_transaction_case<IndexContext>(
        "uasset_package_transaction_validate",
        [](uasset_package*& package, uasset_package_transaction*& tx, IndexContext&) {
            return begin_prepared(1, package, tx);
        },
        [](uasset_package*, uasset_package_transaction* tx, IndexContext&, uasset_error* error) {
            return uasset_package_transaction_validate(tx, error);
        },
        [](IndexContext&, const SweepResult&) {}, [](IndexContext&) {});

    struct CommitContext {
        std::uint8_t sentinel = 0xAAU;
        std::uint8_t* out_data = nullptr;
        std::size_t out_size = 0U;
    };
    sweep_transaction_case<CommitContext>(
        "uasset_package_transaction_commit",
        [](uasset_package*& package, uasset_package_transaction*& tx, CommitContext& context) {
            if (!begin_prepared(1, package, tx)) {
                return false;
            }
            context.out_data = &context.sentinel;
            context.out_size = 77U;
            uasset_error error{};
            std::uint32_t index = 0U;
            return uasset_package_transaction_add_name(tx, "CommittedName", &index, &error) ==
                   UASSET_OK;
        },
        [](uasset_package*, uasset_package_transaction* tx, CommitContext& context,
           uasset_error* error) {
            return uasset_package_transaction_commit(tx, nullptr, &context.out_data,
                                                     &context.out_size, error);
        },
        [](CommitContext& context, const SweepResult& result) {
            if (result.status != UASSET_OK) {
                check(context.out_data == &context.sentinel, "out_data unchanged", __LINE__);
                check(context.out_size == 77U, "out_size unchanged", __LINE__);
            } else {
                check(context.out_data != &context.sentinel, "out_data allocated", __LINE__);
                check(context.out_size > 0U, "out_size > 0", __LINE__);
            }
        },
        [](CommitContext& context) {
            if (context.out_data != &context.sentinel) {
                uasset_buffer_release(context.out_data);
                context.out_data = &context.sentinel;
            }
        });
}

void sweep_commit_allocation_failure_rollback() {
    const long baseline = live_allocations();
    sweep_allocation_failures(
        "uasset_package_transaction_commit_rollback", [&](long failure_index) {
            SweepResult result{};
            {
                uasset_package* package = make_sweep_package(1);
                check(package != nullptr, "package != nullptr", __LINE__);
                if (package == nullptr) {
                    return SweepResult{};
                }
                const std::vector<std::uint8_t> before = write_memory(package);
                uasset_package_transaction* transaction = nullptr;
                uasset_error error{};
                if (uasset_package_transaction_begin(package, &transaction, &error) != UASSET_OK) {
                    uasset_package_release(package);
                    return SweepResult{};
                }
                std::uint32_t name_index = 0U;
                if (uasset_package_transaction_add_name(transaction, "RollbackName", &name_index,
                                                        &error) != UASSET_OK) {
                    uasset_package_transaction_release(transaction);
                    uasset_package_release(package);
                    return SweepResult{};
                }
                std::uint8_t sentinel = 0xAAU;
                std::uint8_t* out_data = &sentinel;
                std::size_t out_size = 77U;
                std::memset(&error, 0x5A, sizeof(error));
                result = injected_call(failure_index, [&]() -> uasset_status {
                    return uasset_package_transaction_commit(transaction, nullptr, &out_data,
                                                             &out_size, &error);
                });
                if (result.status == UASSET_OK) {
                    check(error.code == UASSET_OK, "error ok", __LINE__);
                    check(out_data != &sentinel && out_size > 0U, "outputs set", __LINE__);
                    uasset_buffer_release(out_data);
                } else if (!result.escaped_exception) {
                    check_structured_internal(error);
                    check(out_data == &sentinel && out_size == 77U, "outputs unchanged", __LINE__);
                    check(uasset_package_transaction_package(transaction) != nullptr,
                          "transaction remains open", __LINE__);
                    uasset_package_transaction_rollback(transaction);
                    check(uasset_package_transaction_package(transaction) == nullptr,
                          "transaction closed after rollback", __LINE__);
                    check(write_memory(package) == before, "live package unchanged", __LINE__);
                }
                uasset_package_transaction_release(transaction);
                uasset_package_release(package);
            }
            check(live_allocations() == baseline, "alloc restored", __LINE__);
            return result;
        });
}

void sweep_standalone_authoring_exports() {
    /* uasset_package_author_object_payload */
    {
        const long baseline = live_allocations();
        sweep_allocation_failures("uasset_package_author_object_payload", [&](long failure_index) {
            uasset_package* package = make_sweep_package(1);
            check(package != nullptr, "package != nullptr", __LINE__);
            if (package == nullptr) {
                return SweepResult{};
            }
            std::uint8_t script[64]{};
            std::size_t pos = 0U;
            script[pos++] = 0U;
            put_name(script, pos, N_COUNT_PROP);
            put_name(script, pos, N_INT_PROPERTY);
            put_u32(script, pos, 0U);
            put_u32(script, pos, 4U);
            script[pos++] = 0U;
            put_u32(script, pos, 23U);
            put_name(script, pos, N_NONE);
            uasset_object_payload_authoring_desc desc{};
            desc.struct_size = sizeof(desc);
            desc.script = script;
            desc.script_size = pos;
            uint8_t* data = nullptr;
            std::size_t size = 0U;
            uasset_error error{};
            std::memset(&error, 0x5A, sizeof(error));
            SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
                return uasset_package_author_object_payload(package, &desc, &data, &size, &error);
            });
            if (result.status == UASSET_OK) {
                check(error.code == UASSET_OK, "error ok", __LINE__);
                check(data != nullptr && size > 0U, "output set", __LINE__);
                uasset_buffer_release(data);
            } else if (!result.escaped_exception) {
                check(data == nullptr && size == 0U, "outputs unchanged", __LINE__);
                check_structured_internal(error);
            }
            uasset_package_release(package);
            check(live_allocations() == baseline, "alloc restored", __LINE__);
            return result;
        });
    }

    /* uasset_package_scan_references */
    {
        const long baseline = live_allocations();
        sweep_allocation_failures("uasset_package_scan_references", [&](long failure_index) {
            uasset_package* package = make_sweep_package(1);
            check(package != nullptr, "package != nullptr", __LINE__);
            if (package == nullptr) {
                return SweepResult{};
            }
            uasset_package_reference_coverage_info coverage{};
            const std::array<unsigned char, sizeof(coverage)> before =
                snapshot_object_bytes(coverage);
            uasset_error error{};
            std::memset(&error, 0x5A, sizeof(error));
            SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
                return uasset_package_scan_references(package, &coverage, &error);
            });
            if (result.status == UASSET_OK) {
                check(error.code == UASSET_OK, "error ok", __LINE__);
                check(coverage.struct_size == sizeof(coverage), "coverage size", __LINE__);
                check(coverage.reserved[0] == 0U && coverage.reserved[1] == 0U &&
                          coverage.reserved_padding == 0U && coverage.reserved2 == 0U,
                      "coverage reserved", __LINE__);
            } else if (!result.escaped_exception) {
                check(object_bytes_equal(coverage, before), "coverage unchanged", __LINE__);
                check_structured_internal(error);
            }
            uasset_package_release(package);
            check(live_allocations() == baseline, "alloc restored", __LINE__);
            return result;
        });
    }

    /* uasset_package_remap_references */
    {
        const long baseline = live_allocations();
        sweep_allocation_failures("uasset_package_remap_references", [&](long failure_index) {
            SweepResult result{};
            {
                uasset_package* package = make_sweep_package(1);
                check(package != nullptr, "package != nullptr", __LINE__);
                if (package == nullptr) {
                    return SweepResult{};
                }
                const std::vector<std::uint8_t> before = write_memory(package);
                std::vector<std::int32_t> names(N_COUNT);
                for (std::size_t i = 0U; i < names.size(); ++i) {
                    names[i] = static_cast<std::int32_t>(i);
                }
                std::vector<std::int32_t> imports(2U);
                imports[0] = 0;
                imports[1] = 1;
                std::vector<std::int32_t> exports(1U);
                exports[0] = 0;
                uasset_package_reference_maps maps{};
                maps.struct_size = sizeof(maps);
                maps.name_count = static_cast<std::uint32_t>(names.size());
                maps.import_count = static_cast<std::uint32_t>(imports.size());
                maps.export_count = static_cast<std::uint32_t>(exports.size());
                maps.names = names.data();
                maps.imports = imports.data();
                maps.exports = exports.data();
                uasset_error error{};
                std::memset(&error, 0x5A, sizeof(error));
                result = injected_call(failure_index, [&]() -> uasset_status {
                    return uasset_package_remap_references(package, &maps, &error);
                });
                if (result.status == UASSET_OK) {
                    check(error.code == UASSET_OK, "error ok", __LINE__);
                } else if (!result.escaped_exception) {
                    check(write_memory(package) == before, "package unchanged", __LINE__);
                    check_structured_internal(error);
                }
                uasset_package_release(package);
            }
            check(live_allocations() == baseline, "alloc restored", __LINE__);
            return result;
        });
    }

    /* uasset_package_refresh_dependencies */
    {
        const long baseline = live_allocations();
        sweep_allocation_failures("uasset_package_refresh_dependencies", [&](long failure_index) {
            SweepResult result{};
            {
                uasset_package* package = make_sweep_package(1);
                check(package != nullptr, "package != nullptr", __LINE__);
                if (package == nullptr) {
                    return SweepResult{};
                }
                const std::vector<std::uint8_t> before = write_memory(package);
                uasset_error error{};
                std::memset(&error, 0x5A, sizeof(error));
                result = injected_call(failure_index, [&]() -> uasset_status {
                    return uasset_package_refresh_dependencies(package, &error);
                });
                if (result.status == UASSET_OK) {
                    check(error.code == UASSET_OK, "error ok", __LINE__);
                } else if (!result.escaped_exception) {
                    check(write_memory(package) == before, "package unchanged", __LINE__);
                    check_structured_internal(error);
                }
                uasset_package_release(package);
            }
            check(live_allocations() == baseline, "alloc restored", __LINE__);
            return result;
        });
    }

    /* uasset_package_transaction_begin */
    {
        const long baseline = live_allocations();
        sweep_allocation_failures("uasset_package_transaction_begin", [&](long failure_index) {
            SweepResult result{};
            {
                uasset_package* package = make_sweep_package(1);
                check(package != nullptr, "package != nullptr", __LINE__);
                if (package == nullptr) {
                    return SweepResult{};
                }
                const std::vector<std::uint8_t> before = write_memory(package);
                uasset_package_transaction* transaction =
                    reinterpret_cast<uasset_package_transaction*>(0x1);
                uasset_error error{};
                std::memset(&error, 0x5A, sizeof(error));
                result = injected_call(failure_index, [&]() -> uasset_status {
                    return uasset_package_transaction_begin(package, &transaction, &error);
                });
                if (result.status == UASSET_OK) {
                    check(error.code == UASSET_OK, "error ok", __LINE__);
                    check(transaction != reinterpret_cast<uasset_package_transaction*>(0x1),
                          "transaction set", __LINE__);
                    uasset_package_transaction_release(transaction);
                } else if (!result.escaped_exception) {
                    check(transaction == reinterpret_cast<uasset_package_transaction*>(0x1),
                          "transaction unchanged", __LINE__);
                    check(write_memory(package) == before, "package unchanged", __LINE__);
                    check_structured_internal(error);
                }
                uasset_package_release(package);
            }
            check(live_allocations() == baseline, "alloc restored", __LINE__);
            return result;
        });
    }
}

void sweep_simple_edit_session_operations() {
    /* uasset_package_edit_begin */
    {
        const long baseline = live_allocations();
        sweep_allocation_failures("uasset_package_edit_begin", [&](long failure_index) {
            SweepResult result{};
            {
                uasset_package* package = make_sweep_package(1);
                check(package != nullptr, "package != nullptr", __LINE__);
                if (package == nullptr) {
                    return SweepResult{};
                }
                const std::vector<std::uint8_t> before = write_memory(package);
                uasset_edit_session* session = reinterpret_cast<uasset_edit_session*>(0x1);
                uasset_error error{};
                std::memset(&error, 0x5A, sizeof(error));
                result = injected_call(failure_index, [&]() -> uasset_status {
                    return uasset_package_edit_begin(package, &session, &error);
                });
                if (result.status == UASSET_OK) {
                    check(error.code == UASSET_OK, "error ok", __LINE__);
                    check(session != reinterpret_cast<uasset_edit_session*>(0x1), "session set",
                          __LINE__);
                    check(write_memory(package) == before, "live package unchanged", __LINE__);
                    uasset_edit_session_release(session);
                } else if (!result.escaped_exception) {
                    check(session == reinterpret_cast<uasset_edit_session*>(0x1),
                          "session unchanged", __LINE__);
                    check_structured_internal(error);
                    check(write_memory(package) == before, "live package unchanged", __LINE__);
                    /* The failed begin must not leave the package registered as active. */
                    uasset_edit_session* retry = nullptr;
                    check(uasset_package_edit_begin(package, &retry, &error) == UASSET_OK,
                          "edit session begin retry", __LINE__);
                    if (retry != nullptr) {
                        uasset_edit_session_release(retry);
                    }
                }
                uasset_package_release(package);
            }
            check(live_allocations() == baseline, "alloc restored", __LINE__);
            return result;
        });
    }

    /* uasset_edit_session_apply_property */
    {
        const long baseline = live_allocations();
        sweep_allocation_failures("uasset_edit_session_apply_property", [&](long failure_index) {
            SweepResult result{};
            {
                uasset_package* package = make_sweep_package(1);
                check(package != nullptr, "package != nullptr", __LINE__);
                if (package == nullptr) {
                    return SweepResult{};
                }
                const std::vector<std::uint8_t> before = write_memory(package);
                uasset_edit_session* session = nullptr;
                uasset_error error{};
                if (uasset_package_edit_begin(package, &session, &error) != UASSET_OK ||
                    session == nullptr) {
                    uasset_package_release(package);
                    return SweepResult{};
                }
                uasset_edit_path_step path{};
                path.struct_size = static_cast<std::uint32_t>(sizeof(path));
                path.kind = UASSET_EDIT_PATH_FIELD;
                path.name = "Count";
                uasset_edit_value value{};
                value.struct_size = static_cast<std::uint32_t>(sizeof(value));
                value.kind = UASSET_EDIT_VALUE_INTEGER;
                value.integer = 42;
                uasset_edit_property_request request{};
                request.struct_size = static_cast<std::uint32_t>(sizeof(request));
                request.operation = UASSET_EDIT_REPLACE;
                request.path = &path;
                request.path_count = 1U;
                request.value = &value;
                std::memset(&error, 0x5A, sizeof(error));
                result = injected_call(failure_index, [&]() -> uasset_status {
                    return uasset_edit_session_apply_property(session, "Asset", &request, &error);
                });
                if (result.status == UASSET_OK) {
                    check(error.code == UASSET_OK, "error ok", __LINE__);
                } else if (!result.escaped_exception) {
                    check_structured_internal(error);
                    check(write_memory(package) == before, "live package unchanged", __LINE__);
                    /* Staged state is unchanged after a failed apply: rollback discards it. */
                    uasset_edit_session_rollback(session);
                    check(write_memory(package) == before, "live package unchanged", __LINE__);
                }
                uasset_edit_session_release(session);
                uasset_package_release(package);
            }
            check(live_allocations() == baseline, "alloc restored", __LINE__);
            return result;
        });
    }

    /* uasset_edit_session_apply_object */
    {
        const long baseline = live_allocations();
        sweep_allocation_failures("uasset_edit_session_apply_object", [&](long failure_index) {
            SweepResult result{};
            {
                uasset_package* package = make_sweep_package(1);
                check(package != nullptr, "package != nullptr", __LINE__);
                if (package == nullptr) {
                    return SweepResult{};
                }
                const std::vector<std::uint8_t> before = write_memory(package);
                uasset_edit_session* session = nullptr;
                uasset_error error{};
                if (uasset_package_edit_begin(package, &session, &error) != UASSET_OK ||
                    session == nullptr) {
                    uasset_package_release(package);
                    return SweepResult{};
                }
                uasset_edit_object_request request{};
                request.struct_size = static_cast<std::uint32_t>(sizeof(request));
                request.operation = UASSET_EDIT_OBJECT_CREATE;
                request.path = "/Game/Test.SweptObject";
                request.class_path = "/Script/CoreUObject.Object";
                std::memset(&error, 0x5A, sizeof(error));
                result = injected_call(failure_index, [&]() -> uasset_status {
                    return uasset_edit_session_apply_object(session, &request, &error);
                });
                if (result.status == UASSET_OK) {
                    check(error.code == UASSET_OK, "error ok", __LINE__);
                } else if (!result.escaped_exception) {
                    check_structured_internal(error);
                    check(write_memory(package) == before, "live package unchanged", __LINE__);
                    uasset_edit_session_rollback(session);
                    check(write_memory(package) == before, "live package unchanged", __LINE__);
                }
                uasset_edit_session_release(session);
                uasset_package_release(package);
            }
            check(live_allocations() == baseline, "alloc restored", __LINE__);
            return result;
        });
    }

    /* uasset_edit_session_commit */
    {
        const long baseline = live_allocations();
        sweep_allocation_failures("uasset_edit_session_commit", [&](long failure_index) {
            SweepResult result{};
            {
                uasset_package* package = make_sweep_package(1);
                check(package != nullptr, "package != nullptr", __LINE__);
                if (package == nullptr) {
                    return SweepResult{};
                }
                const std::vector<std::uint8_t> before = write_memory(package);
                uasset_edit_session* session = nullptr;
                uasset_error error{};
                if (uasset_package_edit_begin(package, &session, &error) != UASSET_OK ||
                    session == nullptr) {
                    uasset_package_release(package);
                    return SweepResult{};
                }
                uasset_edit_property_request apply{};
                uasset_edit_path_step path{};
                path.struct_size = static_cast<std::uint32_t>(sizeof(path));
                path.kind = UASSET_EDIT_PATH_FIELD;
                path.name = "Count";
                uasset_edit_value value{};
                value.struct_size = static_cast<std::uint32_t>(sizeof(value));
                value.kind = UASSET_EDIT_VALUE_INTEGER;
                value.integer = 51;
                apply.struct_size = static_cast<std::uint32_t>(sizeof(apply));
                apply.operation = UASSET_EDIT_REPLACE;
                apply.path = &path;
                apply.path_count = 1U;
                apply.value = &value;
                if (uasset_edit_session_apply_property(session, "Asset", &apply, &error) !=
                    UASSET_OK) {
                    uasset_edit_session_release(session);
                    uasset_package_release(package);
                    return SweepResult{};
                }
                std::memset(&error, 0x5A, sizeof(error));
                result = injected_call(failure_index, [&]() -> uasset_status {
                    return uasset_edit_session_commit(session, nullptr, &error);
                });
                if (result.status == UASSET_OK) {
                    check(error.code == UASSET_OK, "error ok", __LINE__);
                    /* A committed session is closed and refuses further calls. */
                    check(uasset_edit_session_commit(session, nullptr, &error) ==
                              UASSET_ERROR_UNSUPPORTED_OPERATION,
                          "committed session closed", __LINE__);
                } else if (!result.escaped_exception) {
                    check_structured_internal(error);
                    check(write_memory(package) == before, "live package unchanged", __LINE__);
                    /* A failed commit keeps the session open; rollback closes it. */
                    uasset_edit_session_rollback(session);
                    check(write_memory(package) == before, "live package unchanged", __LINE__);
                }
                uasset_edit_session_release(session);
                uasset_package_release(package);
            }
            check(live_allocations() == baseline, "alloc restored", __LINE__);
            return result;
        });
    }
}

} // namespace

int main() {
    sweep_standalone_authoring_exports();
    sweep_transaction_operations();
    sweep_commit_allocation_failure_rollback();
    sweep_simple_edit_session_operations();
    if (GFailures == 0) {
        std::printf("[PASS] unit.api.allocation_package_authoring_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d authoring allocation sweep check(s) failed\n", GFailures);
    return 1;
}
