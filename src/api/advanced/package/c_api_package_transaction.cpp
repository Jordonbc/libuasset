// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/transaction.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_package_options.h"
#include "package/package_authoring.h"
#include "package/package_writer.h"

using libuasset::ErrorCategory;
using namespace libuasset::c_api_detail;

/** Owns one isolated staged package and its lifetime registration. */
struct uasset_package_transaction {
    uasset_package* target = nullptr;
    uasset_package staged{};
    libuasset::Package original_package;
    std::vector<std::uint8_t> baseline_bytes;
    bool open = true;
    bool registered = false;
};

namespace {

constexpr const char* GSection = "package-transaction";

std::mutex GTransactionMutex;
std::set<const uasset_package*> GTransactionTargets;

uasset_status invalid(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                             message, GSection);
}

uasset_status unsupported(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                             ErrorCategory::unsupported_operation, message, GSection);
}

uasset_status preservation(uasset_error* error, const char* message) {
    return make_error_status(error, UASSET_ERROR_PRESERVATION, ErrorCategory::preservation, message,
                             GSection);
}

void unregister_transaction(uasset_package_transaction* transaction) noexcept {
    if (transaction == nullptr || !transaction->registered) {
        return;
    }
    try {
        std::lock_guard<std::mutex> lock(GTransactionMutex);
        GTransactionTargets.erase(transaction->target);
    } catch (...) {
    }
    transaction->registered = false;
}

uasset_status check_open(uasset_package_transaction* transaction, uasset_error* error) {
    if (transaction == nullptr) {
        return invalid(error, "Transaction handle must be non-NULL");
    }
    if (!transaction->open) {
        return unsupported(error, "Transaction is closed or otherwise unavailable");
    }
    return UASSET_OK;
}

/** Applies one private transactional operation to the staged candidate. */
template <typename Operation>
uasset_status apply_staged(uasset_package_transaction* transaction, uasset_error* error,
                           Operation operation) {
    libuasset::Package staged_copy = transaction->staged.package;
    libuasset::PackageTransaction local(staged_copy);
    const libuasset::Status result = operation(local);
    if (!result) {
        set_error(error, result.error());
        return status_from_category(result.error().category);
    }
    libuasset::Package next = local.candidate();
    std::swap(transaction->staged.package, next);
    return UASSET_OK;
}

uasset_status build_soft_path(const uasset_transaction_soft_path_desc& desc,
                              libuasset::SoftObjectPath& out, uasset_error* error) {
    out = libuasset::SoftObjectPath{};
    const auto assign = [&](const char* text, libuasset::FString& target) -> uasset_status {
        const char* value = text == nullptr ? "" : text;
        libuasset::ValueResult<libuasset::FString> parsed = libuasset::FString::from_utf8(value);
        if (!parsed) {
            return invalid(error, "Soft path text is not valid UTF-8");
        }
        target = std::move(*parsed);
        return UASSET_OK;
    };
    if (desc.variant == UASSET_TRANSACTION_SOFT_PATH_MODERN) {
        out.variant = libuasset::SoftObjectPath::Variant::modern_direct;
        out.package_name = {desc.package_name.index, desc.package_name.number};
        out.asset_name = {desc.asset_name.index, desc.asset_name.number};
        const char* value = desc.sub_path == nullptr ? "" : desc.sub_path;
        const std::string_view sub_path(value);
        const libuasset::ValueResult<std::u16string> validated = libuasset::utf8_to_utf16(sub_path);
        if (!validated) {
            return invalid(error, "Modern soft path sub-path is not valid UTF-8");
        }
        out.sub_path.bytes.assign(value, sub_path.size());
        return UASSET_OK;
    }
    if (desc.variant == UASSET_TRANSACTION_SOFT_PATH_LEGACY_FNAME_FSTRING) {
        out.variant = libuasset::SoftObjectPath::Variant::legacy_fname_fstring;
        out.legacy_asset_path = {desc.legacy_asset_path.index, desc.legacy_asset_path.number};
        return assign(desc.legacy_sub_path, out.legacy_sub_path);
    }
    if (desc.variant == UASSET_TRANSACTION_SOFT_PATH_LEGACY_FSTRING_ONLY) {
        out.variant = libuasset::SoftObjectPath::Variant::legacy_fstring_only;
        return assign(desc.legacy_full_path, out.legacy_full_path);
    }
    return invalid(error, "Unknown soft object path variant");
}

uasset_status verify_live_target_unchanged(uasset_package_transaction* transaction,
                                           uasset_error* error) {
    libuasset::ValueResult<libuasset::WriteResult> current =
        libuasset::serialize_package(transaction->target->package, libuasset::WriteOptions{});
    if (!current) {
        return preservation(error,
                            "Live package could not be serialized while the transaction was open");
    }
    if (current->bytes != transaction->baseline_bytes) {
        return preservation(error, "Live package changed while the transaction was open");
    }
    return UASSET_OK;
}

void publish_commit_owners(uasset_package* target,
                           uasset_package_transaction* transaction) noexcept {
    if (target != nullptr) {
        target->edit_owner.reset();
    }
    if (transaction != nullptr) {
        transaction->staged.edit_owner.reset();
    }
}

void invalidate_staged_owner(uasset_package_transaction* transaction) noexcept {
    if (transaction != nullptr) {
        transaction->staged.edit_owner.reset();
    }
}

} // namespace

extern "C" {

uasset_status uasset_package_transaction_begin(uasset_package* package,
                                               uasset_package_transaction** out_transaction,
                                               uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected transaction begin failure", [&]() -> uasset_status {
            if (package == nullptr || out_transaction == nullptr) {
                return invalid(error, "Package and output transaction must be non-NULL");
            }
            if (!package->owned) {
                return unsupported(
                    error, "A transaction-scoped borrowed package cannot start a transaction");
            }
            std::unique_lock<std::mutex> lock(GTransactionMutex);
            if (GTransactionTargets.find(package) != GTransactionTargets.end()) {
                return unsupported(error, "A transaction is already open on this package");
            }
            libuasset::ValueResult<libuasset::WriteResult> baseline =
                libuasset::serialize_package(package->package, libuasset::WriteOptions{});
            if (!baseline) {
                set_error(error, baseline.error());
                return status_from_category(baseline.error().category);
            }
            std::unique_ptr<uasset_package_transaction> transaction =
                std::make_unique<uasset_package_transaction>();
            transaction->target = package;
            transaction->staged.package = package->package;
            transaction->staged.owned = false;
            transaction->staged.edit_owner =
                std::make_shared<const libuasset::c_api_detail::PackageEditOwner>();
            transaction->original_package = package->package;
            transaction->baseline_bytes = std::move(baseline->bytes);
            GTransactionTargets.insert(package);
            transaction->registered = true;
            *out_transaction = transaction.release();
            return UASSET_OK;
        });
}

void uasset_package_transaction_release(uasset_package_transaction* transaction) {
    if (transaction == nullptr) {
        return;
    }
    try {
        unregister_transaction(transaction);
        delete transaction;
    } catch (...) {
    }
}

uasset_package* uasset_package_transaction_package(uasset_package_transaction* transaction) {
    if (transaction == nullptr || !transaction->open) {
        return nullptr;
    }
    return &transaction->staged;
}

uasset_status uasset_package_transaction_add_name(uasset_package_transaction* transaction,
                                                  const char* utf8_name, uint32_t* out_name_index,
                                                  uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected name add failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            if (utf8_name == nullptr || out_name_index == nullptr) {
                return invalid(error, "Name and output index must be non-NULL");
            }
            std::uint32_t index = 0U;
            const uasset_status status =
                apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                    return local.add_name(utf8_name, index);
                });
            if (status != UASSET_OK) {
                return status;
            }
            *out_name_index = index;
            return UASSET_OK;
        });
}

uasset_status uasset_package_transaction_rename_name(uasset_package_transaction* transaction,
                                                     uint32_t name_index, const char* utf8_name,
                                                     uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected name rename failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            if (utf8_name == nullptr) {
                return invalid(error, "UTF-8 name must be non-NULL");
            }
            return apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                return local.rename_name(name_index, utf8_name);
            });
        });
}

uasset_status uasset_package_transaction_remove_name(uasset_package_transaction* transaction,
                                                     uint32_t name_index, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected name removal failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            return apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                return local.remove_name(name_index);
            });
        });
}

uasset_status uasset_package_transaction_add_import(uasset_package_transaction* transaction,
                                                    const uasset_import_info* info,
                                                    uint32_t* out_import_index,
                                                    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected import add failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            if (info == nullptr || out_import_index == nullptr) {
                return invalid(error, "Import info and output index must be non-NULL");
            }
            libuasset::ImportEntry entry;
            const uasset_status converted = import_entry_from_info(*info, entry, GSection, error);
            if (converted != UASSET_OK) {
                return converted;
            }
            std::uint32_t index = 0U;
            const uasset_status status =
                apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                    return local.add_import(entry, index);
                });
            if (status != UASSET_OK) {
                return status;
            }
            *out_import_index = index;
            return UASSET_OK;
        });
}

uasset_status
uasset_package_transaction_add_or_reuse_import(uasset_package_transaction* transaction,
                                               const uasset_import_info* info,
                                               uint32_t* out_import_index, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected import add-or-reuse failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            if (info == nullptr || out_import_index == nullptr) {
                return invalid(error, "Import info and output index must be non-NULL");
            }
            libuasset::ImportEntry entry;
            const uasset_status converted = import_entry_from_info(*info, entry, GSection, error);
            if (converted != UASSET_OK) {
                return converted;
            }
            std::uint32_t index = 0U;
            const uasset_status status =
                apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                    return local.add_or_reuse_import(entry, index);
                });
            if (status != UASSET_OK) {
                return status;
            }
            *out_import_index = index;
            return UASSET_OK;
        });
}

uasset_status uasset_package_transaction_modify_import(uasset_package_transaction* transaction,
                                                       uint32_t import_index,
                                                       const uasset_import_info* replacement,
                                                       uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected import modification failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            if (replacement == nullptr) {
                return invalid(error, "Replacement import info must be non-NULL");
            }
            libuasset::ImportEntry entry;
            const uasset_status converted =
                import_entry_from_info(*replacement, entry, GSection, error);
            if (converted != UASSET_OK) {
                return converted;
            }
            return apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                return local.modify_import(import_index, entry);
            });
        });
}

uasset_status uasset_package_transaction_remove_import(
    uasset_package_transaction* transaction, uint32_t import_index,
    const uasset_transaction_remove_import_options* options, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected import removal failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            if (options != nullptr && options->struct_size != sizeof(*options)) {
                return invalid(error, "Remove import options struct_size is invalid");
            }
            libuasset::RemoveImportOptions internal;
            if (options != nullptr) {
                if ((options->flags & ~UASSET_TRANSACTION_REMOVE_HAS_REPLACEMENT) != 0U) {
                    return invalid(error,
                                   "Unsupported remove import option flags (descendant removal is "
                                   "export-only)");
                }
                if ((options->flags & UASSET_TRANSACTION_REMOVE_HAS_REPLACEMENT) != 0U) {
                    internal.replacement_import_index = options->replacement_import_index;
                }
            }
            return apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                return local.remove_import(import_index, internal);
            });
        });
}

uasset_status uasset_package_transaction_add_export(uasset_package_transaction* transaction,
                                                    const uasset_export_info* info,
                                                    const uint8_t* payload, size_t payload_size,
                                                    uint32_t* out_export_index,
                                                    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export add failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            if (info == nullptr || out_export_index == nullptr ||
                (payload == nullptr && payload_size != 0U)) {
                return invalid(error, "Export info, payload and output index are invalid");
            }
            if (!supported_byte_count(payload_size)) {
                return invalid(error, "Export payload size exceeds supported bounds");
            }
            const bool stores_offsets = transaction->staged.package.summary.versions.ue5_at_least(
                libuasset::ue5_version::kScriptSerializationOffset);
            libuasset::ExportEntry entry;
            const uasset_status converted =
                export_entry_from_info(*info, stores_offsets, entry, GSection, error);
            if (converted != UASSET_OK) {
                return converted;
            }
            std::uint32_t index = 0U;
            const uasset_status status =
                apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                    std::span<const std::uint8_t> bytes;
                    if (payload_size != 0U) {
                        bytes = std::span<const std::uint8_t>(payload, payload_size);
                    }
                    return local.add_export(entry, bytes, index);
                });
            if (status != UASSET_OK) {
                return status;
            }
            *out_export_index = index;
            return UASSET_OK;
        });
}

uasset_status
uasset_package_transaction_duplicate_export(uasset_package_transaction* transaction,
                                            uint32_t source_export_index,
                                            const uasset_transaction_duplicate_options* options,
                                            uint32_t* out_export_index, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export duplication failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            if (out_export_index == nullptr) {
                return invalid(error, "Output export index must be non-NULL");
            }
            libuasset::DuplicateExportOptions internal;
            if (options != nullptr) {
                if (options->struct_size != sizeof(*options)) {
                    return invalid(error, "Duplicate options struct_size is invalid");
                }
                if (options->reserved != 0U) {
                    return invalid(error, "Duplicate options reserved field must be zero");
                }
                const std::uint32_t known = UASSET_TRANSACTION_DUPLICATE_HAS_OBJECT_NAME |
                                            UASSET_TRANSACTION_DUPLICATE_HAS_OUTER_INDEX |
                                            UASSET_TRANSACTION_DUPLICATE_REMAP_SOURCE_REFERENCES |
                                            UASSET_TRANSACTION_DUPLICATE_INCLUDE_DESCENDANTS;
                if ((options->flags & ~known) != 0U) {
                    return invalid(error, "Unsupported duplicate option flags");
                }
                if ((options->flags & UASSET_TRANSACTION_DUPLICATE_HAS_OBJECT_NAME) != 0U) {
                    if (options->object_name_text == nullptr) {
                        return invalid(error, "Duplicate object name text must be non-NULL");
                    }
                    internal.object_name = options->object_name_text;
                }
                if ((options->flags & UASSET_TRANSACTION_DUPLICATE_HAS_OUTER_INDEX) != 0U) {
                    internal.outer_index = options->outer_index;
                }
                internal.remap_source_references =
                    (options->flags & UASSET_TRANSACTION_DUPLICATE_REMAP_SOURCE_REFERENCES) != 0U;
                internal.include_descendants =
                    (options->flags & UASSET_TRANSACTION_DUPLICATE_INCLUDE_DESCENDANTS) != 0U;
            }
            std::uint32_t index = 0U;
            const uasset_status status =
                apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                    return local.duplicate_export(source_export_index, index, internal);
                });
            if (status != UASSET_OK) {
                return status;
            }
            *out_export_index = index;
            return UASSET_OK;
        });
}

uasset_status uasset_package_transaction_modify_export(uasset_package_transaction* transaction,
                                                       uint32_t export_index,
                                                       const uasset_transaction_export_patch* patch,
                                                       uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export modification failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            if (patch == nullptr) {
                return invalid(error, "Export patch must be non-NULL");
            }
            if (patch->struct_size != sizeof(*patch)) {
                return invalid(error, "Export patch struct_size is invalid");
            }
            if (patch->reserved != 0U) {
                return invalid(error, "Export patch reserved field must be zero");
            }
            libuasset::ExportEntryPatch internal;
            const std::uint32_t flags = patch->field_flags;
            const std::uint32_t known =
                UASSET_TRANSACTION_PATCH_CLASS_INDEX | UASSET_TRANSACTION_PATCH_SUPER_INDEX |
                UASSET_TRANSACTION_PATCH_TEMPLATE_INDEX | UASSET_TRANSACTION_PATCH_OUTER_INDEX |
                UASSET_TRANSACTION_PATCH_OBJECT_NAME | UASSET_TRANSACTION_PATCH_OBJECT_FLAGS |
                UASSET_TRANSACTION_PATCH_FORCED_EXPORT | UASSET_TRANSACTION_PATCH_NOT_FOR_CLIENT |
                UASSET_TRANSACTION_PATCH_NOT_FOR_SERVER |
                UASSET_TRANSACTION_PATCH_IS_INHERITED_INSTANCE |
                UASSET_TRANSACTION_PATCH_PACKAGE_FLAGS |
                UASSET_TRANSACTION_PATCH_NOT_ALWAYS_LOADED_FOR_EDITOR_GAME |
                UASSET_TRANSACTION_PATCH_IS_ASSET | UASSET_TRANSACTION_PATCH_GENERATE_PUBLIC_HASH |
                UASSET_TRANSACTION_PATCH_SCRIPT_START | UASSET_TRANSACTION_PATCH_SCRIPT_END;
            if ((flags & ~known) != 0U) {
                return invalid(error, "Unsupported export patch field flags");
            }
            if ((flags & UASSET_TRANSACTION_PATCH_CLASS_INDEX) != 0U) {
                internal.class_index = patch->class_index;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_SUPER_INDEX) != 0U) {
                internal.super_index = patch->super_index;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_TEMPLATE_INDEX) != 0U) {
                internal.template_index = patch->template_index;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_OUTER_INDEX) != 0U) {
                internal.outer_index = patch->outer_index;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_OBJECT_NAME) != 0U) {
                internal.object_name =
                    libuasset::NameRef{patch->object_name.index, patch->object_name.number};
            }
            if ((flags & UASSET_TRANSACTION_PATCH_OBJECT_FLAGS) != 0U) {
                internal.object_flags = patch->object_flags;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_FORCED_EXPORT) != 0U) {
                internal.forced_export = patch->forced_export != 0U;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_NOT_FOR_CLIENT) != 0U) {
                internal.not_for_client = patch->not_for_client != 0U;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_NOT_FOR_SERVER) != 0U) {
                internal.not_for_server = patch->not_for_server != 0U;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_IS_INHERITED_INSTANCE) != 0U) {
                internal.is_inherited_instance = patch->is_inherited_instance != 0U;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_PACKAGE_FLAGS) != 0U) {
                internal.package_flags = patch->package_flags;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_NOT_ALWAYS_LOADED_FOR_EDITOR_GAME) != 0U) {
                internal.not_always_loaded_for_editor_game =
                    patch->not_always_loaded_for_editor_game != 0U;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_IS_ASSET) != 0U) {
                internal.is_asset = patch->is_asset != 0U;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_GENERATE_PUBLIC_HASH) != 0U) {
                internal.generate_public_hash = patch->generate_public_hash != 0U;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_SCRIPT_START) != 0U) {
                internal.script_start = patch->script_start;
            }
            if ((flags & UASSET_TRANSACTION_PATCH_SCRIPT_END) != 0U) {
                internal.script_end = patch->script_end;
            }
            return apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                return local.modify_export(export_index, internal);
            });
        });
}

uasset_status uasset_package_transaction_set_export_payload(
    uasset_package_transaction* transaction, uint32_t export_index, const uint8_t* payload,
    size_t payload_size, int64_t script_start, int64_t script_end, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export payload replacement failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            if (payload == nullptr && payload_size != 0U) {
                return invalid(error,
                               "Payload pointer must be non-NULL when payload_size is nonzero");
            }
            if (!supported_byte_count(payload_size)) {
                return invalid(error, "Export payload size exceeds supported bounds");
            }
            return apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                std::span<const std::uint8_t> bytes;
                if (payload_size != 0U) {
                    bytes = std::span<const std::uint8_t>(payload, payload_size);
                }
                return local.set_export_payload(export_index, bytes, script_start, script_end);
            });
        });
}

uasset_status uasset_package_transaction_remove_export(
    uasset_package_transaction* transaction, uint32_t export_index,
    const uasset_transaction_remove_export_options* options, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected export removal failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            if (options != nullptr && options->struct_size != sizeof(*options)) {
                return invalid(error, "Remove export options struct_size is invalid");
            }
            libuasset::RemoveExportOptions internal;
            if (options != nullptr) {
                const std::uint32_t known = UASSET_TRANSACTION_REMOVE_HAS_REPLACEMENT |
                                            UASSET_TRANSACTION_REMOVE_DESCENDANTS;
                if ((options->flags & ~known) != 0U) {
                    return invalid(error, "Unsupported remove export option flags");
                }
                if ((options->flags & UASSET_TRANSACTION_REMOVE_HAS_REPLACEMENT) != 0U) {
                    internal.replacement_export_index = options->replacement_export_index;
                }
                internal.remove_descendants =
                    (options->flags & UASSET_TRANSACTION_REMOVE_DESCENDANTS) != 0U;
            }
            return apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                return local.remove_export(export_index, internal);
            });
        });
}

uasset_status uasset_package_transaction_add_soft_object_path(
    uasset_package_transaction* transaction, const uasset_transaction_soft_path_desc* desc,
    uint32_t* out_soft_path_index, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected soft path add failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            if (desc == nullptr || out_soft_path_index == nullptr) {
                return invalid(error, "Soft path desc and output index must be non-NULL");
            }
            if (desc->struct_size != sizeof(*desc)) {
                return invalid(error, "Soft path desc struct_size is invalid");
            }
            libuasset::SoftObjectPath path;
            const uasset_status built = build_soft_path(*desc, path, error);
            if (built != UASSET_OK) {
                return built;
            }
            std::uint32_t index = 0U;
            const uasset_status status =
                apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                    return local.add_soft_object_path(path, index);
                });
            if (status != UASSET_OK) {
                return status;
            }
            *out_soft_path_index = index;
            return UASSET_OK;
        });
}

uasset_status
uasset_package_transaction_remove_soft_object_path(uasset_package_transaction* transaction,
                                                   uint32_t soft_path_index, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected soft path removal failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            return apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                return local.remove_soft_object_path(soft_path_index);
            });
        });
}

uasset_status
uasset_package_transaction_refresh_dependencies(uasset_package_transaction* transaction,
                                                uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected dependency refresh failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            return apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                return local.refresh_dependencies();
            });
        });
}

uasset_status uasset_package_transaction_set_package_flags(uasset_package_transaction* transaction,
                                                           uint32_t flags, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package flag update failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            return apply_staged(transaction, error, [&](libuasset::PackageTransaction& local) {
                return local.set_package_flags(flags);
            });
        });
}

uasset_status uasset_package_transaction_validate(uasset_package_transaction* transaction,
                                                  uasset_error* error) {
    return guard_c_api_operation(error, GSection, "Unexpected transaction validation failure",
                                 [&]() -> uasset_status {
                                     const uasset_status open = check_open(transaction, error);
                                     if (open != UASSET_OK) {
                                         return open;
                                     }
                                     libuasset::Package copy = transaction->staged.package;
                                     libuasset::PackageTransaction local(copy);
                                     const libuasset::Status status = local.validate();
                                     if (!status) {
                                         set_error(error, status.error());
                                         return status_from_category(status.error().category);
                                     }
                                     return UASSET_OK;
                                 });
}

uasset_status uasset_package_transaction_commit(uasset_package_transaction* transaction,
                                                const uasset_write_options* options,
                                                uint8_t** out_data, size_t* out_size,
                                                uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected transaction commit failure", [&]() -> uasset_status {
            const uasset_status open = check_open(transaction, error);
            if (open != UASSET_OK) {
                return open;
            }
            if (out_data == nullptr || out_size == nullptr) {
                return invalid(error, "Output buffer pointers must be non-NULL");
            }
            libuasset::WriteOptions write_options;
            const char* option_error = nullptr;
            if (!parse_write_options(options, write_options, &option_error)) {
                return invalid(error,
                               option_error != nullptr ? option_error : "Invalid write options");
            }
            const uasset_status unchanged = verify_live_target_unchanged(transaction, error);
            if (unchanged != UASSET_OK) {
                return unchanged;
            }
            libuasset::Package target_copy = transaction->staged.package;
            libuasset::PackageTransaction local(target_copy);
            libuasset::ValueResult<libuasset::WriteResult> written = local.commit(write_options);
            if (!written) {
                set_error(error, written.error());
                return status_from_category(written.error().category);
            }
            const uasset_status published = publish_uasset_bytes(
                written->bytes, out_data, out_size, "Failed to allocate serialized package bytes",
                GSection, error);
            if (published != UASSET_OK) {
                return published;
            }
            uasset_package* target = transaction->target;
            std::swap(target->package, target_copy);
            transaction->open = false;
            unregister_transaction(transaction);
            publish_commit_owners(target, transaction);
            transaction->target = nullptr;
            return UASSET_OK;
        });
}

void uasset_package_transaction_rollback(uasset_package_transaction* transaction) {
    if (transaction == nullptr || !transaction->open) {
        return;
    }
    try {
        std::swap(transaction->staged.package, transaction->original_package);
    } catch (...) {
    }
    transaction->open = false;
    unregister_transaction(transaction);
    transaction->target = nullptr;
    invalidate_staged_owner(transaction);
}

} // extern "C"
