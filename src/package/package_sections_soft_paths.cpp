// SPDX-License-Identifier: MPL-2.0

#include "package/package_sections.h"

#include <cstdint>
#include <limits>
#include <utility>

#include "format/section_parse_util.h"
#include "format/section_util.h"
#include "package/package_section_validation.h"

namespace libuasset {

namespace {

/** Serialized size of a name reference (package index and name index). */
constexpr std::uint64_t GNameRefSize = 8U;

} // namespace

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
        static_cast<std::uint64_t>(count) * GNameRefSize, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    parsed.references.resize(static_cast<std::size_t>(count));
    for (NameRef& reference : parsed.references) {
        Status status = section_reader.read_name_ref(reference);
        if (!status) {
            return status;
        }
        status = names.validate_reference(reference, limits);
        if (!status) {
            return status;
        }
    }
    end_offset = static_cast<std::uint64_t>(section_offset) + section_reader.position();
    *this = std::move(parsed);
    return {};
}

Status SoftPackageReferenceList::write(BinaryWriter& writer) const {
    if (references.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Soft package reference list too large"));
    }
    for (const NameRef& reference : references) {
        writer.write_name_ref(reference);
    }
    return {};
}

} // namespace libuasset
