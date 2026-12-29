// SPDX-License-Identifier: MPL-2.0

#include "package/package_sections.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

#include "format/section_util.h"
#include "format/serialization_archive.h"
#include "package/package_sections_archive.h"

namespace libuasset {

Status SoftPackageReferenceList::read(BinaryReader& reader, std::int32_t count,
                                      std::int32_t section_offset, const NameTable& names,
                                      std::uint64_t header_limit, const ParseLimits& limits,
                                      Diagnostics& diagnostics, std::uint64_t& end_offset) {
    SoftPackageReferenceList parsed;
    parsed.present = section_offset != 0 || count != 0;
    parsed.offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    (void)diagnostics;
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "SoftPackageReferencesCount is negative",
                                          "soft-package-references"));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "SoftPackageReferencesCount exceeds limit",
                                          "soft-package-references"));
    }
    if (count == 0) {
        end_offset = parsed.offset;
        *this = std::move(parsed);
        return {};
    }
    if (section_offset <= 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Nonzero soft package reference count has zero offset",
                                          "soft-package-references"));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, static_cast<std::uint64_t>(section_offset), header_limit, "soft-package-references",
        static_cast<std::uint64_t>(count) * package_sections_archive::GNameRefSize, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    LoadArchive archive(section_reader, package_sections_archive::make_limits_context(limits));
    parsed.references.resize(static_cast<std::size_t>(count));
    for (std::size_t index = 0; index < parsed.references.size(); ++index) {
        const Status status = package_sections_archive::archive_name_ref_validated(
            archive, parsed.references[index], names, limits);
        if (!status) {
            return status;
        }
    }
    end_offset = static_cast<std::uint64_t>(section_offset) + archive.position();
    *this = std::move(parsed);
    return {};
}

Status SoftPackageReferenceList::write(BinaryWriter& writer) const {
    if (references.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Soft package reference list too large"));
    }
    SaveArchive archive(writer, SerializationContext{});
    const NameTable unused_names;
    const ParseLimits write_limits;
    for (const NameRef& reference : references) {
        const Status status = package_sections_archive::archive_name_ref_validated(
            archive, reference, unused_names, write_limits);
        if (!status) {
            return status;
        }
    }
    return {};
}

} // namespace libuasset
