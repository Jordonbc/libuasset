// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/property_mutation.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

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
using SessionOwner = std::unique_ptr<uasset_edit_session, decltype(&uasset_edit_session_release)>;

PackageOwner own_package(uasset_package* package) {
    return PackageOwner(package, uasset_package_release);
}

SessionOwner own_session(uasset_edit_session* session) {
    return SessionOwner(session, uasset_edit_session_release);
}

pm_wire build_count_stream() {
    pm_wire stream;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&value, 0, sizeof(value));
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    pm_i32(&value, 5, 0);
    pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    return stream;
}

PackageOwner make_package(uasset_error* error) {
    const pm_wire stream = build_count_stream();
    PackageOwner package = own_package(pm_make_package(&stream, error));
    CHECK(package != nullptr);
    return package;
}

/** Builds a stream with one StructProperty "Outer" containing an IntProperty "Count". */
pm_wire build_nested_count_stream() {
    pm_wire stream;
    pm_wire body;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&body, 0, sizeof(body));
    std::memset(&value, 0, sizeof(value));
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    const pm_type struct_nodes[] = {{PM_N_STRUCT_PROPERTY, 1U}, {PM_N_STRUCT_PROPERTY, 0U}};
    pm_i32(&value, 5, 0);
    pm_tag(&body, PM_N_COUNT, int_nodes, 1U, 0U, 0, nullptr, value.bytes, value.pos, 0);
    pm_terminator(&body, 0);
    pm_tag(&stream, PM_N_OUTER, struct_nodes, 2U, 0U, 0, nullptr, body.bytes, body.pos, 0);
    pm_terminator(&stream, 0);
    return stream;
}

PackageOwner make_nested_package(uasset_error* error) {
    const pm_wire stream = build_nested_count_stream();
    PackageOwner package = own_package(pm_make_package(&stream, error));
    CHECK(package != nullptr);
    return package;
}

std::int64_t read_nested_count(uasset_package* package) {
    uasset_property_value* decoded = nullptr;
    if (!pm_decode_property_named(package, 0U, "Outer", &decoded, nullptr) || decoded == nullptr) {
        uasset_property_value_release(decoded);
        return -1;
    }
    std::uint32_t child = UINT32_MAX;
    std::int64_t value = -1;
    if (pm_find_child_named(decoded, 0U, "Count", &child)) {
        uasset_value_node_info info;
        std::memset(&info, 0, sizeof(info));
        if (uasset_property_value_get_node(decoded, child, &info, nullptr) == UASSET_OK &&
            info.kind == UASSET_VALUE_INT32) {
            value = info.numeric.value.i32;
        }
    }
    uasset_property_value_release(decoded);
    return value;
}

// Variable-stride path/value arrays: stride = sizeof(record) + 8 padding bytes.
struct PaddedSegment {
    uasset_property_path_segment record;
    std::uint8_t padding[8];
};

struct PaddedValue {
    uasset_property_mutation_value record;
    std::uint8_t padding[8];
};

struct PaddedStep {
    uasset_edit_path_step record;
    std::uint8_t padding[8];
};

struct PaddedEditValue {
    uasset_edit_value record;
    std::uint8_t padding[8];
};

struct PaddedField {
    uasset_struct_field_desc record;
    std::uint8_t padding[8];
};

std::int64_t read_count(uasset_package* package) {
    uasset_property_snapshot* snapshot = nullptr;
    if (uasset_package_read_properties(package, 0U, &snapshot, nullptr) != UASSET_OK ||
        snapshot == nullptr) {
        uasset_property_snapshot_release(snapshot);
        return -1;
    }
    uasset_property_query query;
    std::memset(&query, 0, sizeof(query));
    query.struct_size = sizeof(query);
    query.name = "Count";
    uasset_lookup_result result = UASSET_LOOKUP_ABSENT;
    std::uint32_t ordinal = 0U;
    std::uint32_t matches = 0U;
    if (uasset_property_snapshot_find(snapshot, &query, &result, &ordinal, &matches, nullptr) !=
            UASSET_OK ||
        result != UASSET_LOOKUP_FOUND || matches != 1U) {
        uasset_property_snapshot_release(snapshot);
        return -1;
    }
    uasset_value_tree* tree = nullptr;
    if (uasset_property_snapshot_decode(package, snapshot, ordinal, &tree, nullptr) != UASSET_OK) {
        uasset_property_snapshot_release(snapshot);
        return -1;
    }
    uasset_property_snapshot_release(snapshot);
    uasset_value_node node;
    std::memset(&node, 0, sizeof(node));
    std::int64_t value = -1;
    if (tree != nullptr && uasset_value_tree_get_node(tree, 0U, &node, nullptr) == UASSET_OK) {
        value = node.signed_integer;
    }
    uasset_value_tree_release(tree);
    return value;
}

void test_advanced_padded_records() {
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    PackageOwner package = make_package(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    PaddedSegment path{};
    path.record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedSegment));
    path.record.kind = UASSET_PROPERTY_PATH_SEGMENT_FIELD;
    path.record.field_name = "Count";
    PaddedValue value{};
    value.record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedValue));
    value.record.kind = UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER;
    value.record.signed_integer = 77;
    uasset_property_mutation mutation{};
    mutation.struct_size = sizeof(mutation);
    mutation.operation = UASSET_PROPERTY_MUTATION_REPLACE;
    mutation.path = &path.record;
    mutation.path_count = 1U;
    mutation.value = &value.record;
    CHECK(uasset_package_apply_property_mutation(package.get(), 0U, &mutation, nullptr, &error) ==
          UASSET_OK);
    CHECK(read_count(package.get()) == 77);
}

void test_simple_padded_records() {
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    PackageOwner package = make_package(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_edit_session* raw_session = nullptr;
    CHECK(uasset_package_edit_begin(package.get(), &raw_session, &error) == UASSET_OK);
    SessionOwner session = own_session(raw_session);
    if (session == nullptr) {
        return;
    }
    PaddedStep step{};
    step.record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedStep));
    step.record.kind = UASSET_EDIT_PATH_FIELD;
    step.record.name = "Count";
    PaddedEditValue value{};
    value.record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedEditValue));
    value.record.kind = UASSET_EDIT_VALUE_INTEGER;
    value.record.integer = 31;
    uasset_edit_property_request request{};
    request.struct_size = sizeof(request);
    request.operation = UASSET_EDIT_REPLACE;
    request.path = &step.record;
    request.path_count = 1U;
    request.value = &value.record;
    CHECK(uasset_edit_session_apply_property(session.get(), "Asset", &request, &error) ==
          UASSET_OK);
    CHECK(uasset_edit_session_commit(session.get(), nullptr, &error) == UASSET_OK);
    session.reset();
    CHECK(read_count(package.get()) == 31);
}

/** Two-element padded path array: later elements advance by the first record's stride. */
void test_advanced_multi_element_padded_path() {
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    PackageOwner package = make_nested_package(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    PaddedSegment path[2]{};
    path[0].record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedSegment));
    path[0].record.kind = UASSET_PROPERTY_PATH_SEGMENT_FIELD;
    path[0].record.field_name = "Outer";
    path[1].record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedSegment));
    path[1].record.kind = UASSET_PROPERTY_PATH_SEGMENT_FIELD;
    path[1].record.field_name = "Count";
    PaddedValue value{};
    value.record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedValue));
    value.record.kind = UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER;
    value.record.signed_integer = 88;
    uasset_property_mutation mutation{};
    mutation.struct_size = sizeof(mutation);
    mutation.operation = UASSET_PROPERTY_MUTATION_REPLACE;
    mutation.path = &path[0].record;
    mutation.path_count = 2U;
    mutation.value = &value.record;
    CHECK(uasset_package_apply_property_mutation(package.get(), 0U, &mutation, nullptr, &error) ==
          UASSET_OK);
    CHECK(read_nested_count(package.get()) == 88);
}

void test_simple_multi_element_padded_path() {
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    PackageOwner package = make_nested_package(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_edit_session* raw_session = nullptr;
    CHECK(uasset_package_edit_begin(package.get(), &raw_session, &error) == UASSET_OK);
    SessionOwner session = own_session(raw_session);
    if (session == nullptr) {
        return;
    }
    PaddedStep steps[2]{};
    steps[0].record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedStep));
    steps[0].record.kind = UASSET_EDIT_PATH_FIELD;
    steps[0].record.name = "Outer";
    steps[1].record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedStep));
    steps[1].record.kind = UASSET_EDIT_PATH_FIELD;
    steps[1].record.name = "Count";
    PaddedEditValue value{};
    value.record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedEditValue));
    value.record.kind = UASSET_EDIT_VALUE_INTEGER;
    value.record.integer = 44;
    uasset_edit_property_request request{};
    request.struct_size = sizeof(request);
    request.operation = UASSET_EDIT_REPLACE;
    request.path = &steps[0].record;
    request.path_count = 2U;
    request.value = &value.record;
    CHECK(uasset_edit_session_apply_property(session.get(), "Asset", &request, &error) ==
          UASSET_OK);
    CHECK(uasset_edit_session_commit(session.get(), nullptr, &error) == UASSET_OK);
    session.reset();
    CHECK(read_nested_count(package.get()) == 44);
}

/** Immutable schema field descriptor array with padded stride reads every field. */
void test_immutable_field_array_padded_stride() {
    pm_wire stream;
    pm_wire value;
    std::memset(&stream, 0, sizeof(stream));
    std::memset(&value, 0, sizeof(value));
    const pm_type immutable_nodes[] = {{PM_N_STRUCT_PROPERTY, 1U}, {PM_N_IMMUTABLE_STRUCT, 0U}};
    pm_i32(&value, 5, 0);
    pm_i32(&value, 6, 0);
    pm_tag(&stream, PM_N_TARGET, immutable_nodes, 2U, 0x08U, 0, nullptr, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    PackageOwner package = own_package(pm_make_package(&stream, &error));
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_value_type_desc field_type{};
    field_type.struct_size = sizeof(field_type);
    field_type.type_name = "IntProperty";
    PaddedField fields[2]{};
    fields[0].record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedField));
    fields[0].record.array_dim = 1U;
    fields[0].record.field_name = "ImmutableField";
    fields[0].record.type = &field_type;
    fields[1].record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedField));
    fields[1].record.array_dim = 1U;
    fields[1].record.field_name = "ImmutableText";
    fields[1].record.type = &field_type;
    uasset_property_mutation_context context{};
    context.struct_size = sizeof(context);
    context.immutable_struct_name = "ImmutableStruct";
    context.immutable_fields = &fields[0].record;
    context.immutable_field_count = 2U;
    const uasset_property_path_segment path[] = {pm_field_segment("Target"),
                                                 pm_field_segment("ImmutableText")};
    uasset_property_mutation_value replacement =
        pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
    replacement.signed_integer = 12;
    uasset_property_mutation mutation =
        pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &replacement);
    CHECK(uasset_package_apply_property_mutation(package.get(), 0U, &mutation, &context, &error) ==
          UASSET_OK);
}

/** A later path record declaring a different struct_size is rejected. */
void test_inconsistent_later_stride_rejected() {
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    PackageOwner package = make_nested_package(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    PaddedSegment path[2]{};
    path[0].record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedSegment));
    path[0].record.kind = UASSET_PROPERTY_PATH_SEGMENT_FIELD;
    path[0].record.field_name = "Outer";
    path[1].record.struct_size = static_cast<std::uint32_t>(sizeof(uasset_property_path_segment));
    path[1].record.kind = UASSET_PROPERTY_PATH_SEGMENT_FIELD;
    path[1].record.field_name = "Count";
    PaddedValue value{};
    value.record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedValue));
    value.record.kind = UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER;
    value.record.signed_integer = 5;
    uasset_property_mutation mutation{};
    mutation.struct_size = sizeof(mutation);
    mutation.operation = UASSET_PROPERTY_MUTATION_REPLACE;
    mutation.path = &path[0].record;
    mutation.path_count = 2U;
    mutation.value = &value.record;
    CHECK(uasset_package_apply_property_mutation(package.get(), 0U, &mutation, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    PaddedStep steps[2]{};
    steps[0].record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedStep));
    steps[0].record.kind = UASSET_EDIT_PATH_FIELD;
    steps[0].record.name = "Outer";
    steps[1].record.struct_size = static_cast<std::uint32_t>(sizeof(uasset_edit_path_step));
    steps[1].record.kind = UASSET_EDIT_PATH_FIELD;
    steps[1].record.name = "Count";
    PaddedEditValue edit_value{};
    edit_value.record.struct_size = static_cast<std::uint32_t>(sizeof(PaddedEditValue));
    edit_value.record.kind = UASSET_EDIT_VALUE_INTEGER;
    edit_value.record.integer = 5;
    uasset_edit_property_request request{};
    request.struct_size = sizeof(request);
    request.operation = UASSET_EDIT_REPLACE;
    request.path = &steps[0].record;
    request.path_count = 2U;
    request.value = &edit_value.record;
    uasset_edit_session* raw_session = nullptr;
    CHECK(uasset_package_edit_begin(package.get(), &raw_session, &error) == UASSET_OK);
    SessionOwner session = own_session(raw_session);
    if (session != nullptr) {
        CHECK(uasset_edit_session_apply_property(session.get(), "Asset", &request, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
}

void test_mixed_zero_stride_rejected() {
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    PackageOwner package = make_package(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_property_path_segment path[2] = {pm_field_segment("Outer"), pm_field_segment("Count")};
    path[0].struct_size = 0U;
    path[1].struct_size = static_cast<std::uint32_t>(sizeof(path[1]) + 8U);
    uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
    value.signed_integer = 3;
    uasset_property_mutation mutation =
        pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
    CHECK(uasset_package_apply_property_mutation(package.get(), 0U, &mutation, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_edit_path_step steps[2];
    std::memset(steps, 0, sizeof(steps));
    steps[0].kind = UASSET_EDIT_PATH_FIELD;
    steps[0].name = "Outer";
    steps[0].struct_size = 0U;
    steps[1].kind = UASSET_EDIT_PATH_FIELD;
    steps[1].name = "Count";
    steps[1].struct_size = static_cast<std::uint32_t>(sizeof(steps[1]) + 8U);
    uasset_edit_value edit_value{};
    edit_value.struct_size = sizeof(edit_value);
    edit_value.kind = UASSET_EDIT_VALUE_INTEGER;
    edit_value.integer = 3;
    uasset_edit_property_request request{};
    request.struct_size = sizeof(request);
    request.operation = UASSET_EDIT_REPLACE;
    request.path = steps;
    request.path_count = 2U;
    request.value = &edit_value;
    uasset_edit_session* raw_session = nullptr;
    CHECK(uasset_package_edit_begin(package.get(), &raw_session, &error) == UASSET_OK);
    SessionOwner session = own_session(raw_session);
    if (session != nullptr) {
        CHECK(uasset_edit_session_apply_property(session.get(), "Asset", &request, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
}

void test_shared_depth_limit() {
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    PackageOwner package = make_package(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::vector<uasset_property_path_segment> path(65U, pm_field_segment("Count"));
    uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
    value.signed_integer = 9;
    uasset_property_mutation mutation =
        pm_mutation(path.data(), path.size(), UASSET_PROPERTY_MUTATION_REPLACE, &value);
    CHECK(uasset_package_apply_property_mutation(package.get(), 0U, &mutation, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    std::vector<uasset_edit_path_step> steps(65U);
    for (uasset_edit_path_step& step : steps) {
        std::memset(&step, 0, sizeof(step));
        step.struct_size = sizeof(step);
        step.kind = UASSET_EDIT_PATH_FIELD;
        step.name = "Count";
    }
    uasset_edit_value edit_value{};
    edit_value.struct_size = sizeof(edit_value);
    edit_value.kind = UASSET_EDIT_VALUE_INTEGER;
    edit_value.integer = 9;
    uasset_edit_property_request request{};
    request.struct_size = sizeof(request);
    request.operation = UASSET_EDIT_REPLACE;
    request.path = steps.data();
    request.path_count = steps.size();
    request.value = &edit_value;
    uasset_edit_session* raw_session = nullptr;
    CHECK(uasset_package_edit_begin(package.get(), &raw_session, &error) == UASSET_OK);
    SessionOwner session = own_session(raw_session);
    if (session != nullptr) {
        CHECK(uasset_edit_session_apply_property(session.get(), "Asset", &request, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
}

} // namespace

int main() {
    test_advanced_padded_records();
    test_simple_padded_records();
    test_advanced_multi_element_padded_path();
    test_simple_multi_element_padded_path();
    test_immutable_field_array_padded_stride();
    test_inconsistent_later_stride_rejected();
    test_mixed_zero_stride_rejected();
    test_shared_depth_limit();
    if (GFailures != 0) {
        std::fprintf(stderr, "%d property adapter record-stride check(s) failed\n", GFailures);
        return 1;
    }
    std::printf("[PASS] unit.api.property_adapter_record_stride\n");
    return 0;
}
