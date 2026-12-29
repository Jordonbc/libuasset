// SPDX-License-Identifier: MPL-2.0

#include "format/serialization_archive.h"

#include <utility>

namespace libuasset {

SerializationContext::SerializationContext(const PackageFileVersion& file_versions,
                                           const ParseLimits& limits, Diagnostics* diagnostics)
    : file_versions_(file_versions), limits_(limits), diagnostics_(diagnostics) {}

SerializationContext::SerializationContext(const VersionView& versions, const ParseLimits& limits,
                                           Diagnostics* diagnostics)
    : file_versions_(versions.file()), custom_versions_(&versions.custom()), limits_(limits),
      diagnostics_(diagnostics) {}

SerializationContext::SerializationContext(const PackageFileVersion& file_versions,
                                           const CustomVersionContainer& custom_versions,
                                           const ParseLimits& limits, Diagnostics* diagnostics)
    : file_versions_(file_versions), custom_versions_(&custom_versions), limits_(limits),
      diagnostics_(diagnostics) {}

template <ArchiveMode Mode>
Status BinaryArchive<Mode>::validate_name_ref(const NameRef& reference, std::string_view field,
                                              const char* section, std::uint64_t offset) const {
    const ArchiveReferenceResolver* resolver = context_.references();
    if (resolver == nullptr || resolver->validate_name_ref == nullptr) {
        return {};
    }
    return resolver->validate_name_ref(resolver->context, reference, field, section, offset);
}

template <ArchiveMode Mode>
Status BinaryArchive<Mode>::validate_package_index(std::int32_t index, std::string_view field,
                                                   const char* section,
                                                   std::uint64_t offset) const {
    const ArchiveReferenceResolver* resolver = context_.references();
    if (resolver == nullptr || resolver->validate_package_index == nullptr) {
        return {};
    }
    return resolver->validate_package_index(resolver->context, index, field, section, offset);
}

template class BinaryArchive<ArchiveMode::load>;
template class BinaryArchive<ArchiveMode::save>;

} // namespace libuasset
