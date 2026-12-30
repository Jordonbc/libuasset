// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <vector>

#include "api/common/c_api_internal.h"
#include "objects/object_authoring.h"
#include "support/property/tagged_reconstruction_fixture.h"

namespace {

using namespace libuasset;

using CPackage = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
int GFailures = 0;

void check(bool passed, const char* expression, int line) {
    if (!passed) {
        std::cerr << line << ": " << expression << '\n';
        ++GFailures;
    }
}
#define CHECK(condition) check(static_cast<bool>(condition), #condition, __LINE__)

void test_ordinary_object_authoring(bool swapped) {
    CPackage handle(uasset_package_create(nullptr), uasset_package_release);
    CHECK(handle != nullptr);
    if (!handle) {
        return;
    }
    handle->package.byte_swapped = swapped;
    handle->package.summary.byte_swapped = swapped;
    const recon_bytes value = re_nested_value("AuthorBody", swapped ? 1 : 0);
    const recon_bytes whole = re_export(&value, swapped ? 1 : 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    CHECK(re_add_exports(handle.get(), &whole, nullptr, 0U) == UASSET_OK);
    std::span<const std::uint8_t> payload;
    CHECK(handle->package.get_export_payload(0U, payload));
    const std::size_t script_end = whole.script_end;
    CHECK(payload.size() > script_end);
    OrdinaryObjectPayloadRequest request;
    request.script = payload.first(script_end);
    request.lazy_guid = Guid{0x01234567U, 0x12345678U, 0x23456789U, 0x34567890U};
    const ValueResult<std::vector<std::uint8_t>> authored =
        author_ordinary_object_payload(handle->package, request);
    CHECK(authored.has_value());
    if (authored) {
        CHECK(authored->size() == payload.size());
        CHECK(std::equal(authored->begin(), authored->end(), payload.begin()));
    }
    // CDO authoring emits no lazy marker and ends at script end.
    OrdinaryObjectPayloadRequest cdo;
    cdo.script = payload.first(script_end);
    cdo.class_default_object = true;
    const ValueResult<std::vector<std::uint8_t>> cdo_payload =
        author_ordinary_object_payload(handle->package, cdo);
    CHECK(cdo_payload.has_value());
    if (cdo_payload) {
        CHECK(cdo_payload->size() == script_end);
    }
    // Zero lazy GUID is refused; malformed/opaque scripts are refused.
    OrdinaryObjectPayloadRequest zero;
    zero.script = payload.first(script_end);
    zero.lazy_guid = Guid{};
    CHECK(!author_ordinary_object_payload(handle->package, zero).has_value());
    const std::uint8_t opaque[2] = {0x7FU, 0x01U};
    OrdinaryObjectPayloadRequest bad;
    bad.script = std::span<const std::uint8_t>(opaque, sizeof(opaque));
    const ValueResult<std::vector<std::uint8_t>> rejected =
        author_ordinary_object_payload(handle->package, bad);
    CHECK(!rejected.has_value());
    if (rejected) {
        CHECK(false);
    } else {
        CHECK(rejected.error().category == ErrorCategory::unsupported_operation ||
              rejected.error().category == ErrorCategory::malformed_property);
    }
}

} // namespace

int main() {
    test_ordinary_object_authoring(false);
    test_ordinary_object_authoring(true);
    if (GFailures == 0) {
        std::cout << "[PASS] unit.objects.object_authoring\n";
        return 0;
    }
    std::cerr << GFailures << " object authoring check(s) failed\n";
    return 1;
}
