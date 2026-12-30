// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "api/common/c_api_internal.h"
#include "support/property/property_mutation_fixture.h"

namespace {

int GFailures;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

using PublicFunction = void (*)();

const PublicFunction GPublicFunctions[] = {
    reinterpret_cast<PublicFunction>(&uasset_package_edit_begin),
    reinterpret_cast<PublicFunction>(&uasset_edit_session_release),
    reinterpret_cast<PublicFunction>(&uasset_edit_session_rollback),
    reinterpret_cast<PublicFunction>(&uasset_edit_session_commit),
    reinterpret_cast<PublicFunction>(&uasset_edit_session_apply_property),
    reinterpret_cast<PublicFunction>(&uasset_edit_session_apply_object),
};

pm_wire build_swapped_stream(int swapped) {
    pm_wire stream;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&value, 0, sizeof(value));
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    const pm_type str_nodes[] = {{PM_N_STR_PROPERTY, 0U}};
    pm_i32(&value, 5, swapped);
    pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, swapped);
    value.pos = 0U;
    pm_fstring(&value, "abc", swapped);
    pm_tag(&stream, PM_N_LABEL, str_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, swapped);
    pm_terminator(&stream, swapped);
    return stream;
}

void test_simple_edit_both_byte_orders() {
    for (int swapped = 0; swapped <= 1; ++swapped) {
        const pm_wire stream = build_swapped_stream(swapped);
        uasset_error error;
        std::memset(&error, 0, sizeof(error));
        uasset_package* package = pm_package_create(&error);
        CHECK(package != nullptr);
        if (package == nullptr) {
            continue;
        }
        if (swapped != 0) {
            package->package.byte_swapped = true;
            package->package.summary.byte_swapped = true;
        }
        uint32_t export_index = 0U;
        CHECK(pm_attach_stream_export(package, stream.bytes, stream.pos, &export_index, &error) ==
                  UASSET_OK &&
              export_index == 0U);
        uasset_edit_session* session = nullptr;
        CHECK(uasset_package_edit_begin(package, &session, &error) == UASSET_OK);
        if (session != nullptr) {
            uasset_edit_path_step path[1];
            std::memset(path, 0, sizeof(path));
            path[0].struct_size = static_cast<uint32_t>(sizeof(path[0]));
            path[0].kind = UASSET_EDIT_PATH_FIELD;
            path[0].name = "Label";
            uasset_edit_value value;
            std::memset(&value, 0, sizeof(value));
            value.struct_size = static_cast<uint32_t>(sizeof(value));
            value.kind = UASSET_EDIT_VALUE_STRING;
            value.text = "a longer swapped label";
            uasset_edit_property_request request;
            std::memset(&request, 0, sizeof(request));
            request.struct_size = static_cast<uint32_t>(sizeof(request));
            request.operation = UASSET_EDIT_REPLACE;
            request.path = path;
            request.path_count = 1U;
            request.value = &value;
            CHECK(uasset_edit_session_apply_property(session, "Asset", &request, &error) ==
                  UASSET_OK);
            CHECK(uasset_edit_session_commit(session, nullptr, &error) == UASSET_OK);
            uasset_edit_session_release(session);
        }
        uasset_property_value* decoded = nullptr;
        CHECK(pm_decode_property_named(package, 0U, "Label", &decoded, nullptr));
        if (decoded != nullptr) {
            CHECK(pm_node_string(decoded, 0U, "a longer swapped label"));
            uasset_property_value_release(decoded);
        }
        uasset_package_release(package);
    }
}

} // namespace

int main() {
    const std::size_t count = sizeof(GPublicFunctions) / sizeof(GPublicFunctions[0]);
    std::size_t resolved = 0U;
    for (std::size_t index = 0U; index < count; ++index) {
        if (GPublicFunctions[index] != nullptr) {
            ++resolved;
        }
    }
    CHECK(resolved == count);
    test_simple_edit_both_byte_orders();
    if (GFailures != 0) {
        std::fprintf(stderr, "%d simple semantic edit contract check(s) failed\n", GFailures);
        return 1;
    }
    return 0;
}
