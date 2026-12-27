// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/tagged_struct_writer.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <memory>

#include "api/common/c_api_internal.h"
#include "property/properties.h"

namespace {

int GFailures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "%d: %s\n", __LINE__, #e);                                        \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum { NValue, NType, NNone };
constexpr uasset_name_ref GNone{NNone, 0};

/** Independent byte sequence for a big-endian IntProperty(-2) and exact
 * None reference in a name table where None is not at index zero. */
constexpr std::array<uint8_t, 37> GSwapped{
    0,    0,    0,    NValue, 0, 0, 0, 0, /* field FName */
    0,    0,    0,    NType,  0, 0, 0, 0, /* type FName */
    0,    0,    0,    0,                  /* no type children */
    0,    0,    0,    4,                  /* value length */
    0,                                    /* flags */
    0xff, 0xff, 0xff, 0xfe,               /* signed value */
    0,    0,    0,    NNone,  0, 0, 0, 0  /* exactly one terminator */
};

void swapped_at_boundary() {
    auto package = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>(
        uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package)
        return;
    // A detached synthetic table deliberately puts None at a nonzero
    // index. The programmatic package/read-reopen test uses normal index zero.
    package->package.names.entries().clear();
    constexpr std::array names{"Value", "IntProperty", "None"};
    for (uint32_t i = 0; i < names.size(); ++i) {
        uint32_t index = UINT32_MAX;
        CHECK(uasset_package_add_name(package.get(), names[i], &index, nullptr) == UASSET_OK &&
              index == i);
    }

    package->package.byte_swapped = true;
    package->package.summary.versions.ue5 = libuasset::ue5_version::kPropertyTagCompleteTypeName;
    uasset_tagged_struct_field leaf{};
    leaf.name = {NValue, 0};
    leaf.type_name = {NType, 0};
    leaf.kind = UASSET_TAGGED_STRUCT_FIELD_NUMERIC;
    leaf.value.numeric.kind = UASSET_NUMERIC_INT32;
    leaf.value.numeric.value.i32 = -2;

    uint8_t* data = nullptr;
    size_t size = 0;
    CHECK(uasset_package_encode_tagged_struct_value(package.get(), GNone, &leaf, 1, &data, &size,
                                                    nullptr) == UASSET_OK);
    auto owned =
        std::unique_ptr<uint8_t, decltype(&uasset_buffer_release)>(data, uasset_buffer_release);
    CHECK(data && size == GSwapped.size() && std::memcmp(data, GSwapped.data(), size) == 0);
    if (data) {
        libuasset::Diagnostics diagnostics;
        const libuasset::VersionView versions(package->package.summary.versions,
                                              package->package.summary.custom_versions);
        const auto parsed = libuasset::parse_tagged_property_stream(
            {data, size}, false, versions, package->package.names, libuasset::ParseLimits{},
            diagnostics, true, false);
        CHECK(parsed && parsed->consumed_size == size && parsed->properties.size() == 2 &&
              parsed->properties[0].root_type_name == "IntProperty" &&
              parsed->properties[1].terminator);
    }
    uint8_t marker{};
    data = &marker;
    size = 123;
    --package->package.summary.versions.ue5;
    CHECK(uasset_package_encode_tagged_struct_value(package.get(), GNone, &leaf, 1, &data, &size,
                                                    nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION &&
          data == &marker && size == 123);
    ++package->package.summary.versions.ue5;
    package->package.summary.package_flags |= libuasset::package_flags::kUnversionedProperties;
    CHECK(uasset_package_encode_tagged_struct_value(package.get(), GNone, &leaf, 1, &data, &size,
                                                    nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION &&
          data == &marker && size == 123);
}

} // namespace

int main() {
    swapped_at_boundary();
    return GFailures ? 1 : 0;
}
