// SPDX-License-Identifier: MPL-2.0

#include "package/package_export_append.h"

#include <cstdint>
#include <span>

namespace libuasset {

ValueResult<std::uint32_t> append_export_entry(Package& package, const ExportEntry& entry,
                                               std::span<const std::uint8_t> payload) {
    const LoadedExportAppendProof proof =
        package.programmatic ? LoadedExportAppendProof::none
                             : LoadedExportAppendProof::canonical_offset_independent_uobject;
    std::uint32_t index = 0;
    const Status status = package.add_export(entry, payload, index, proof);
    if (!status) {
        Error error = status.error();
        return std::unexpected(std::move(error));
    }
    return index;
}

} // namespace libuasset
