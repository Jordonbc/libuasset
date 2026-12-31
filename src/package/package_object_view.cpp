// SPDX-License-Identifier: MPL-2.0

#include "package/package_object_view.h"

#include <memory>

namespace libuasset {

PackageObjectView make_package_object_view(const Package& package) {
    PackageObjectView view;
    view.summary = &package.summary;
    view.names = &package.names;
    if (!package.imports.empty()) {
        view.imports = std::span<const ImportEntry>(std::addressof(package.imports[0]),
                                                    package.imports.size());
    }
    if (!package.exports.empty()) {
        view.exports = std::span<const ExportEntry>(std::addressof(package.exports[0]),
                                                    package.exports.size());
    }
    view.import_count = package.imports.size();
    view.export_count = package.exports.size();
    view.imports_available = true;
    view.exports_available = true;
    return view;
}

} // namespace libuasset
