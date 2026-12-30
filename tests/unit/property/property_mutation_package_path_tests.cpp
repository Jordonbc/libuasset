// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/enum_property.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/property_mutation.h>
#include <libuasset/advanced/property/struct_decode.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "property/object_property_frame.h"
#include "property/object_values.h"
#include "property/property_mutation.h"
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

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

/* Schema-backed immutable field edit with undecodable native content keeps DependsMap. */
void test_immutable_reference_free_preserves_dependencies() {
    pm_wire stream;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&value, 0, sizeof(value));
    const pm_type struct_nodes[] = {{PM_N_STRUCT_PROPERTY, 1U}, {PM_N_IMMUTABLE_STRUCT, 0U}};
    pm_i32(&value, 5, 0);
    pm_tag(&stream, PM_N_TARGET, struct_nodes, 2U, 0x08U, 0, nullptr, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    PackageOwner package(pm_make_package(&stream, &error), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    /* Seed an existing dependency row that must be preserved. */
    package->package.depends_map.present = true;
    package->package.depends_map.export_dependencies = {{-1}};

    uasset_value_type_desc field_type;
    std::memset(&field_type, 0, sizeof(field_type));
    field_type.struct_size = static_cast<std::uint32_t>(sizeof(field_type));
    field_type.type_name = "IntProperty";
    uasset_struct_field_desc field;
    std::memset(&field, 0, sizeof(field));
    field.struct_size = static_cast<std::uint32_t>(sizeof(field));
    field.field_name = "ImmutableField";
    field.type = &field_type;
    field.array_dim = 1U;
    uasset_property_mutation_context context;
    std::memset(&context, 0, sizeof(context));
    context.struct_size = static_cast<std::uint32_t>(sizeof(context));
    context.immutable_struct_name = "ImmutableStruct";
    context.immutable_fields = &field;
    context.immutable_field_count = 1U;

    const uasset_property_path_segment path[2] = {pm_field_segment("Target"),
                                                  pm_field_segment("ImmutableField")};
    uasset_property_mutation_value replacement =
        pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
    replacement.signed_integer = 9;
    uasset_property_mutation mutation =
        pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &replacement);
    const uasset_status applied =
        uasset_package_apply_property_mutation(package.get(), 0U, &mutation, &context, &error);
    if (applied != UASSET_OK) {
        std::fprintf(stderr, "immutable status %d: %s\n", static_cast<int>(applied), error.message);
    }
    CHECK(applied == UASSET_OK);
    CHECK(package->package.depends_map.present);
    CHECK(package->package.depends_map.export_dependencies.size() == 1U);
    CHECK(package->package.depends_map.export_dependencies[0] == std::vector<std::int32_t>{-1});

    /* Package path serialize + reopen succeeds with preserved row. */
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_write_memory(package.get(), nullptr, &bytes, &size, &error) == UASSET_OK);
    CHECK(bytes != nullptr && size > 0U);
    uasset_buffer_release(bytes);
}

struct NestedCallbackState {
    uasset_package* package = nullptr;
    bool nested_done = false;
    bool nested_ok = false;
    bool session_commit_ok = false;
    bool session_done = false;
};

uasset_status nested_enum_resolver(void* user_data, const char* enum_path,
                                   const uasset_enum_schema** out_schema, uasset_error* error) {
    (void)error;
    NestedCallbackState* state = static_cast<NestedCallbackState*>(user_data);
    CHECK(std::strcmp(enum_path, "EnumPath") == 0);
    if (!state->nested_done) {
        state->nested_done = true;
        uasset_edit_session* session = nullptr;
        if (state->session_done) {
            /* Simple-session path: commit a same-size Count change on the live handle. */
            uasset_status begin_status = UASSET_ERROR_INTERNAL;
            if (state->package != nullptr) {
                begin_status = uasset_package_edit_begin(state->package, &session, nullptr);
            }
            if (begin_status == UASSET_OK && session != nullptr) {
                uasset_edit_path_step step{};
                step.struct_size = static_cast<std::uint32_t>(sizeof(step));
                step.kind = UASSET_EDIT_PATH_FIELD;
                step.name = "Count";
                uasset_edit_value edit_value{};
                edit_value.struct_size = static_cast<std::uint32_t>(sizeof(edit_value));
                edit_value.kind = UASSET_EDIT_VALUE_INTEGER;
                edit_value.integer = 42;
                uasset_edit_property_request request{};
                request.struct_size = static_cast<std::uint32_t>(sizeof(request));
                request.operation = UASSET_EDIT_REPLACE;
                request.path = &step;
                request.path_count = 1U;
                request.value = &edit_value;
                state->nested_ok = uasset_edit_session_apply_property(session, "Asset", &request,
                                                                      nullptr) == UASSET_OK;
                state->session_commit_ok =
                    uasset_edit_session_commit(session, nullptr, nullptr) == UASSET_OK;
                uasset_edit_session_release(session);
            }
        } else {
            libuasset::ValueResult<libuasset::ObjectPropertySnapshot> snapshot =
                libuasset::read_object_property_snapshot(state->package->package, 0U, 0U);
            if (snapshot) {
                libuasset::PropertyMutation inner;
                inner.path.push_back(libuasset::PropertyPathSegment{});
                inner.path[0].kind = libuasset::PropertyPathSegment::Kind::field;
                inner.path[0].name = "Count";
                inner.operation = libuasset::PropertyEditOperation::replace;
                inner.value.kind = libuasset::PropertyMutationValueKind::signed_integer;
                inner.value.signed_integer = 42;
                state->nested_ok = static_cast<bool>(
                    libuasset::mutate_object_property(state->package->package, *snapshot, inner));
            }
        }
    }
    static uasset_enum_schema schema;
    static uasset_enum_member member;
    member.name = "Munich";
    member.value = 1;
    schema.struct_size = static_cast<std::uint32_t>(sizeof(schema));
    schema.members = &member;
    schema.member_count = 1U;
    schema.underlying_width = 1U;
    schema.underlying_unsigned = 1U;
    *out_schema = &schema;
    return UASSET_OK;
}

/* Nested mutation from an enum callback must not be overwritten by the outer edit. */
void test_nested_mutation_detected() {
    pm_wire stream;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&value, 0, sizeof(value));
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    const pm_type enum_nodes[] = {{PM_N_BYTE_PROPERTY, 1U}, {PM_N_ENUM_PATH, 0U}};
    pm_i32(&value, 5, 0);
    pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, 0);
    value.pos = 0U;
    pm_fname_value(&value, PM_N_MUNICH, 0);
    pm_tag(&stream, PM_N_ENUM_NAME, enum_nodes, 2U, 0U, 0, nullptr, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    PackageOwner package(pm_make_package(&stream, &error), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    NestedCallbackState state;
    state.package = package.get();
    uasset_property_mutation_context context;
    std::memset(&context, 0, sizeof(context));
    context.struct_size = static_cast<std::uint32_t>(sizeof(context));
    context.enum_resolver = nested_enum_resolver;
    context.enum_user_data = &state;
    const uasset_property_path_segment path[1] = {pm_field_segment("EnumName")};
    uasset_property_mutation_value replacement = pm_value(UASSET_PROPERTY_MUTATION_VALUE_ENUM_NAME);
    replacement.text = "Munich";
    uasset_property_mutation mutation =
        pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &replacement);
    const uasset_status outer =
        uasset_package_apply_property_mutation(package.get(), 0U, &mutation, &context, &error);
    CHECK(state.nested_done);
    CHECK(state.nested_ok);
    CHECK(outer != UASSET_OK);
    /* Inner edit remains published while the outer edit failed unchanged. */
    uasset_property_value* decoded = nullptr;
    CHECK(pm_decode_property_named(package.get(), 0U, "Count", &decoded, nullptr));
    if (decoded != nullptr) {
        CHECK(pm_node_int32(decoded, 0U, 42));
        uasset_property_value_release(decoded);
    }
    decoded = nullptr;
    CHECK(pm_decode_property_named(package.get(), 0U, "EnumName", &decoded, nullptr));
    if (decoded != nullptr) {
        uasset_string text = {nullptr, 0U};
        CHECK(uasset_property_value_get_name_text(decoded, 0U, &text, nullptr) == UASSET_OK &&
              pm_string_equals(&text, "Munich"));
        uasset_property_value_release(decoded);
    }
}

/* Fresh loaded package: callback commits a same-size edit via simple session. */
void test_nested_simple_session_commit_detected() {
    pm_wire stream;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&value, 0, sizeof(value));
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    const pm_type enum_nodes[] = {
        {PM_N_ENUM_PROPERTY, 2U}, {PM_N_ENUM_PATH, 0U}, {PM_N_BYTE_PROPERTY, 0U}};
    pm_i32(&value, 5, 0);
    pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, 0);
    value.pos = 0U;
    pm_fname_value(&value, PM_N_MUNICH, 0);
    pm_tag(&stream, PM_N_ENUM_NAME, enum_nodes, 3U, 0U, 0, nullptr, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    uasset_package* built = pm_package_create(&error);
    CHECK(built != nullptr);
    if (built == nullptr) {
        return;
    }
    const uasset_custom_version_key core_object = {0x375EC13CU, 0x06E448FBU, 0xB50084F0U,
                                                   0x262A717EU};
    if (uasset_package_declare_custom_version(built, core_object, 4, &error) != UASSET_OK) {
        std::fprintf(stderr, "declare core object version failed: %s\n", error.message);
        uasset_package_release(built);
        return;
    }
    std::uint32_t export_index = 0U;
    if (pm_attach_stream_export(built, stream.bytes, stream.pos, &export_index, &error) !=
            UASSET_OK ||
        export_index != 0U) {
        uasset_package_release(built);
        return;
    }
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    CHECK(uasset_package_write_memory(built, nullptr, &bytes, &size, &error) == UASSET_OK);
    uasset_package_release(built);
    CHECK(bytes != nullptr && size > 0U);
    if (bytes == nullptr || size == 0U) {
        uasset_buffer_release(bytes);
        return;
    }
    uasset_open_options options{};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 0U;
    PackageOwner package(uasset_package_open_memory(bytes, size, &options, &error),
                         uasset_package_release);
    uasset_buffer_release(bytes);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::uint8_t* original_before = nullptr;
    std::size_t original_before_size = 0U;
    CHECK(uasset_package_get_original_bytes(package.get(), &original_before, &original_before_size,
                                            nullptr) == UASSET_OK);
    const std::vector<std::uint8_t> original_bytes(original_before,
                                                   original_before + original_before_size);
    std::span<const std::uint8_t> payload_before;
    CHECK(package->package.get_export_payload(0U, payload_before));
    const std::vector<std::uint8_t> payload_copy(payload_before.begin(), payload_before.end());
    const std::int64_t serial_offset_before = package->package.exports[0].serial_offset;
    const std::int64_t serial_size_before = package->package.exports[0].serial_size;
    NestedCallbackState state;
    state.package = package.get();
    state.session_done = true;
    uasset_property_mutation_context context{};
    context.struct_size = static_cast<std::uint32_t>(sizeof(context));
    context.enum_resolver = nested_enum_resolver;
    context.enum_user_data = &state;
    const uasset_property_path_segment path[1] = {pm_field_segment("EnumName")};
    uasset_property_mutation_value replacement = pm_value(UASSET_PROPERTY_MUTATION_VALUE_ENUM_NAME);
    replacement.text = "Munich";
    uasset_property_mutation mutation =
        pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &replacement);
    const uasset_status outer =
        uasset_package_apply_property_mutation(package.get(), 0U, &mutation, &context, &error);
    CHECK(state.nested_done);
    CHECK(state.nested_ok);
    CHECK(state.session_commit_ok);
    CHECK(outer != UASSET_OK);
    const std::uint8_t* original_after = nullptr;
    std::size_t original_after_size = 0U;
    CHECK(uasset_package_get_original_bytes(package.get(), &original_after, &original_after_size,
                                            nullptr) == UASSET_OK);
    CHECK(original_after_size == original_bytes.size() && original_after != nullptr &&
          std::memcmp(original_after, original_bytes.data(), original_bytes.size()) != 0);
    std::span<const std::uint8_t> payload_after;
    CHECK(package->package.get_export_payload(0U, payload_after));
    CHECK(payload_after.size() == payload_copy.size() &&
          std::memcmp(payload_after.data(), payload_copy.data(), payload_copy.size()) != 0);
    CHECK(package->package.exports[0].serial_offset == serial_offset_before);
    CHECK(package->package.exports[0].serial_size == serial_size_before);
    uasset_property_value* decoded = nullptr;
    CHECK(pm_decode_property_named(package.get(), 0U, "Count", &decoded, nullptr));
    if (decoded != nullptr) {
        CHECK(pm_node_int32(decoded, 0U, 42));
        uasset_property_value_release(decoded);
    }
    /* A normal outer mutation succeeds after the failed stale attempt. */
    {
        uasset_error retry_error{};
        const uasset_status retry = uasset_package_apply_property_mutation(
            package.get(), 0U, &mutation, &context, &retry_error);
        if (retry != UASSET_OK) {
            std::fprintf(stderr, "retry outer status %d: %s\n", static_cast<int>(retry),
                         retry_error.message);
        }
        CHECK(retry == UASSET_OK);
    }
    /* Variant: callback commits a same-size edit without an override or DependsMap. */
    {
        uasset_package* variant_fixture = pm_package_create(&error);
        CHECK(variant_fixture != nullptr);
        if (variant_fixture != nullptr) {
            CHECK(uasset_package_declare_custom_version(variant_fixture, core_object, 4, &error) ==
                  UASSET_OK);
            std::uint32_t variant_index = 0U;
            CHECK(pm_attach_stream_export(variant_fixture, stream.bytes, stream.pos, &variant_index,
                                          &error) == UASSET_OK &&
                  variant_index == 0U);
            std::uint8_t* variant_bytes = nullptr;
            std::size_t variant_size = 0U;
            CHECK(uasset_package_write_memory(variant_fixture, nullptr, &variant_bytes,
                                              &variant_size, &error) == UASSET_OK);
            uasset_package_release(variant_fixture);
            if (variant_bytes != nullptr && variant_size > 0U) {
                PackageOwner variant(
                    uasset_package_open_memory(variant_bytes, variant_size, &options, &error),
                    uasset_package_release);
                uasset_buffer_release(variant_bytes);
                CHECK(variant != nullptr);
                if (variant != nullptr) {
                    NestedCallbackState variant_state;
                    variant_state.package = variant.get();
                    variant_state.session_done = true;
                    uasset_property_mutation_context variant_context{};
                    variant_context.struct_size =
                        static_cast<std::uint32_t>(sizeof(variant_context));
                    variant_context.enum_resolver = nested_enum_resolver;
                    variant_context.enum_user_data = &variant_state;
                    const uasset_status variant_outer = uasset_package_apply_property_mutation(
                        variant.get(), 0U, &mutation, &variant_context, &error);
                    CHECK(variant_state.nested_done);
                    CHECK(variant_state.nested_ok);
                    CHECK(variant_state.session_commit_ok);
                    CHECK(variant_outer != UASSET_OK);
                    uasset_property_value* variant_decoded = nullptr;
                    CHECK(pm_decode_property_named(variant.get(), 0U, "Count", &variant_decoded,
                                                   nullptr));
                    if (variant_decoded != nullptr) {
                        CHECK(pm_node_int32(variant_decoded, 0U, 42));
                        uasset_property_value_release(variant_decoded);
                    }
                }
            }
        }
    }
    std::uint8_t* committed_bytes = nullptr;
    std::size_t committed_size = 0U;
    CHECK(uasset_package_write_memory(package.get(), nullptr, &committed_bytes, &committed_size,
                                      &error) == UASSET_OK);
    CHECK(committed_bytes != nullptr && committed_size > 0U);
    if (committed_bytes != nullptr && committed_size > 0U) {
        uasset_open_options reopen_options{};
        uasset_open_options_init(&reopen_options);
        reopen_options.verify_saved_hash = 0U;
        uasset_package* reopened =
            uasset_package_open_memory(committed_bytes, committed_size, &reopen_options, &error);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            uasset_property_value* redecoded = nullptr;
            CHECK(pm_decode_property_named(reopened, 0U, "Count", &redecoded, nullptr));
            if (redecoded != nullptr) {
                CHECK(pm_node_int32(redecoded, 0U, 42));
                uasset_property_value_release(redecoded);
            }
            uasset_package_release(reopened);
        }
    }
    uasset_buffer_release(committed_bytes);
}

} // namespace

/* DependsMap row on a bound delegate is not preserved when the unbound edit clears it. */
void test_delegate_unbound_dependency_fails_closed() {
    pm_wire stream;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&value, 0, sizeof(value));
    const pm_type delegate_nodes[] = {{PM_N_DELEGATE_PROPERTY, 0U}};
    const pm_type struct_nodes[] = {{PM_N_STRUCT_PROPERTY, 1U}, {PM_N_IMMUTABLE_STRUCT, 0U}};
    /* Bound FScriptDelegate: package index +2 (export 1 = Target), function DelegateFunc. */
    pm_i32(&value, 2, 0);
    pm_fname_value(&value, PM_N_DELEGATE_FUNC, 0);
    pm_tag(&stream, PM_N_OTHER, delegate_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, 0);
    /* Undecodable sibling so dependency refresh cannot scan the opaque body. */
    value.pos = 0U;
    pm_i32(&value, 3, 0);
    pm_i32(&value, 3, 0);
    pm_tag(&stream, PM_N_OUTER, struct_nodes, 2U, 0x08U, 0, nullptr, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    PackageOwner package(pm_make_package(&stream, &error), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    /* Append an unrelated export and seed the dependency row to target. */
    {
        uint32_t index = 0U;
        pm_wire empty;
        std::memset(&empty, 0, sizeof(empty));
        pm_terminator(&empty, 0);
        CHECK(pm_attach_stream_export(package.get(), empty.bytes, empty.pos, &index, &error) ==
              UASSET_OK);
        CHECK(index == 1U);
    }
    package->package.depends_map.present = true;
    package->package.depends_map.export_dependencies = {{2}, {2}};
    const std::vector<std::int32_t> before_depends =
        package->package.depends_map.export_dependencies[0];
    CHECK(before_depends == std::vector<std::int32_t>{2});
    {
        std::span<const std::uint8_t> payload;
        CHECK(package->package.get_export_payload(0U, payload));
        const std::vector<std::uint8_t> before_payload(payload.begin(), payload.end());
        const uasset_property_path_segment path[1] = {pm_field_segment("Other")};
        uasset_property_mutation_value unbound =
            pm_value(UASSET_PROPERTY_MUTATION_VALUE_DELEGATE_UNBOUND);
        uasset_property_mutation mutation =
            pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &unbound);
        const uasset_status status =
            uasset_package_apply_property_mutation(package.get(), 0U, &mutation, nullptr, &error);
        CHECK(status != UASSET_OK);
        CHECK(package->package.depends_map.export_dependencies.size() == 2U);
        CHECK(package->package.depends_map.export_dependencies[0] == std::vector<std::int32_t>{2});
        std::span<const std::uint8_t> after_payload;
        CHECK(package->package.get_export_payload(0U, after_payload));
        CHECK(std::ranges::equal(before_payload, after_payload));
    }
}

int main() {
    test_immutable_reference_free_preserves_dependencies();
    test_nested_mutation_detected();
    test_nested_simple_session_commit_detected();
    test_delegate_unbound_dependency_fails_closed();
    if (GFailures != 0) {
        std::fprintf(stderr, "%d property mutation package path check(s) failed\n", GFailures);
        return 1;
    }
    std::printf("[PASS] unit.property.property_mutation_package_path\n");
    return 0;
}
