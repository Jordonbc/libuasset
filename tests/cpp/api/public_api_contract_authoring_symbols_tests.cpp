// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_authoring.h>
#include <libuasset/advanced/package/references.h>
#include <libuasset/advanced/package/transaction.h>

#include <cstddef>

namespace {

using PublicFunction = void (*)();

const PublicFunction GPublicFunctions[] = {
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_begin),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_release),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_package),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_add_name),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_rename_name),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_remove_name),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_add_import),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_add_or_reuse_import),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_modify_import),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_remove_import),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_add_export),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_duplicate_export),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_modify_export),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_set_export_payload),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_remove_export),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_add_soft_object_path),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_remove_soft_object_path),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_refresh_dependencies),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_set_package_flags),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_validate),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_commit),
    reinterpret_cast<PublicFunction>(&uasset_package_transaction_rollback),
    reinterpret_cast<PublicFunction>(&uasset_package_scan_references),
    reinterpret_cast<PublicFunction>(&uasset_package_remap_references),
    reinterpret_cast<PublicFunction>(&uasset_package_refresh_dependencies),
    reinterpret_cast<PublicFunction>(&uasset_package_author_object_payload),
};

} // namespace

int main() {
    const std::size_t count = sizeof(GPublicFunctions) / sizeof(GPublicFunctions[0]);
    std::size_t resolved = 0U;
    for (std::size_t index = 0U; index < count; ++index) {
        if (GPublicFunctions[index] != nullptr) {
            ++resolved;
        }
    }
    return resolved == count ? 0 : 1;
}
