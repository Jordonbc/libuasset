// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/transaction.h>

int main(void) {
    uasset_package_transaction* transaction = NULL;
    uasset_transaction_export_patch patch = {0};
    uasset_transaction_duplicate_options duplicate = {0};
    uasset_transaction_remove_import_options remove_import = {0};
    uasset_transaction_remove_export_options remove_export = {0};
    uasset_transaction_soft_path_desc path = {0};
    uasset_error error;
    uasset_package_transaction_release(transaction);
    uasset_package_transaction_rollback(transaction);
    (void)uasset_package_transaction_begin;
    (void)uasset_package_transaction_package;
    (void)uasset_package_transaction_add_name;
    (void)uasset_package_transaction_rename_name;
    (void)uasset_package_transaction_remove_name;
    (void)uasset_package_transaction_add_import;
    (void)uasset_package_transaction_add_or_reuse_import;
    (void)uasset_package_transaction_modify_import;
    (void)uasset_package_transaction_remove_import;
    (void)uasset_package_transaction_add_export;
    (void)uasset_package_transaction_duplicate_export;
    (void)uasset_package_transaction_modify_export;
    (void)uasset_package_transaction_set_export_payload;
    (void)uasset_package_transaction_remove_export;
    (void)uasset_package_transaction_add_soft_object_path;
    (void)uasset_package_transaction_remove_soft_object_path;
    (void)uasset_package_transaction_refresh_dependencies;
    (void)uasset_package_transaction_set_package_flags;
    (void)uasset_package_transaction_validate;
    (void)uasset_package_transaction_commit;
    (void)patch;
    (void)duplicate;
    (void)remove_import;
    (void)remove_export;
    (void)path;
    (void)error;
    return 0;
}
