#include "metadata_snapshot.h"

#include <libuasset/libuasset.h>

#include <cstring>
#include <iostream>
#include <string>

#include "errors.h"
#include "format.h"
#include "metadata_report.h"

namespace cli {

namespace {

bool open_package(const InfoCommandOptions& options, lu_package*& package) {
    lu_open_options open_options;
    lu_open_options_init(&open_options);
    open_options.verify_saved_hash = options.verify_hash ? 1U : 0U;
    lu_error error;
    lu_error_clear(&error);
    package = lu_package_open_file(options.path.c_str(), &open_options, &error);
    if (package == nullptr) {
        print_lu_error(error, std::cerr);
        return false;
    }
    return true;
}

void apply_validation(lu_package* package, const InfoCommandOptions& options,
                      PackageSnapshot& snapshot) {
    lu_error validation_error;
    lu_error_clear(&validation_error);
    const lu_status status =
        lu_package_validate(package, options.verify_hash ? 1U : 0U, &validation_error);
    snapshot.verify_hash_requested = options.verify_hash;
    if (status == LU_OK) {
        snapshot.validation_ok = true;
        snapshot.validation_category.clear();
        snapshot.validation_section.clear();
        snapshot.validation_message.clear();
        snapshot.validation_has_offset = false;
        snapshot.validation_offset = 0U;
        return;
    }
    snapshot.validation_ok = false;
    snapshot.validation_category = validation_error.category;
    snapshot.validation_section = validation_error.section;
    snapshot.validation_message = validation_error.message;
    snapshot.validation_has_offset = validation_error.has_offset != 0U;
    snapshot.validation_offset = validation_error.offset;
}

} // namespace

int run_info_command(const InfoCommandOptions& options) {
    lu_package* package = nullptr;
    if (!open_package(options, package)) {
        return 1;
    }
    const TerminalStyle style = detect_terminal_style();
    const bool full = options.json || options.verbose;
    PackageSnapshot snapshot;
    lu_error collect_error;
    lu_error_clear(&collect_error);
    if (!collect_package_metadata(package, options.path, full, snapshot, collect_error)) {
        print_lu_error(collect_error, std::cerr);
        lu_package_release(package);
        return 1;
    }
    apply_validation(package, options, snapshot);
    lu_package_release(package);

    if (options.json) {
        render_json(snapshot, std::cout);
    } else if (options.verbose) {
        render_verbose_text(snapshot, style, std::cout);
    } else {
        render_dashboard(snapshot, style, std::cout);
    }
    return snapshot.validation_ok ? 0 : 1;
}

} // namespace cli
