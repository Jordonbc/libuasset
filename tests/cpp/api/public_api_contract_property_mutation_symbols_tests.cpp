// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/property_mutation.h>

#include <cstddef>

namespace {

using PublicFunction = void (*)();

const PublicFunction GPublicFunctions[] = {
    reinterpret_cast<PublicFunction>(&uasset_package_apply_property_mutation),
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
