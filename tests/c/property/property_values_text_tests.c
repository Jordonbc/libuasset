// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"

#include <stdio.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum text_name {
    N_TEXT = PV_FIRST,
    N_STR,
    N_DELEGATE_TYPE,
    N_MULTICAST_TYPE,
    N_FIELDPATH_TYPE,
    N_CAPTION,
    N_TRANSFORMVAL,
    N_TABLEVAL,
    N_ORDEREDVAL,
    N_DELEGATEVAL,
    N_MULTIVAL,
    N_FIELDVAL,
    N_FUNC,
    N_TABLEID,
    N_SEGMENT,
    N_SEGMENT2,
    N_ARG_NAME,
    N_SPARSE_TYPE,
    N_SPARSEVAL
};

static const char* const GNames[] = {"TextProperty",      "StrProperty",
                                     "DelegateProperty",  "MulticastInlineDelegateProperty",
                                     "FieldPathProperty", "Caption",
                                     "TransformVal",      "TableVal",
                                     "OrderedVal",        "DelegateVal",
                                     "MultiVal",          "FieldVal",
                                     "FunctionName",      "TableId",
                                     "Segment",           "Segment2",
                                     "ArgName",           "MulticastSparseDelegateProperty",
                                     "SparseVal"};

static size_t none_text(uint8_t* out, size_t pos) {
    pos = pv_word(out, pos, 0U);
    out[pos++] = 0xFFU;
    return pv_word(out, pos, 0U);
}

static void test_text_delegates_and_field_paths(void) {
    uint8_t payload[1024] = {0};
    size_t n = 0;
    uint8_t value[256] = {0};
    const pv_type_node text_type[] = {{N_TEXT, 0}};
    const pv_type_node delegate_type[] = {{N_DELEGATE_TYPE, 0}};
    const pv_type_node multicast_type[] = {{N_MULTICAST_TYPE, 0}};
    const pv_type_node field_path_type[] = {{N_FIELDPATH_TYPE, 0}};
    const pv_type_node sparse_type[] = {{N_SPARSE_TYPE, 0}};

    size_t v = 0;
    v = pv_word(value, v, 8U);
    value[v++] = 0U;
    v = pv_fstring_ansi(value, v, "ns");
    v = pv_fstring_ansi(value, v, "k");
    v = pv_fstring_ansi(value, v, "Hello");
    v = pv_fstring_ansi(value, v, "");
    n = pv_tag(payload, n, N_CAPTION, text_type, 1, 0, value, v);

    v = 0;
    v = pv_word(value, v, 0U);
    value[v++] = 10U;
    v = none_text(value, v);
    value[v++] = 0U;
    n = pv_tag(payload, n, N_TRANSFORMVAL, text_type, 1, 0, value, v);

    v = 0;
    v = pv_word(value, v, 0U);
    value[v++] = 11U;
    v = pv_name(value, v, N_TABLEID);
    v = pv_fstring_ansi(value, v, "Key");
    n = pv_tag(payload, n, N_TABLEVAL, text_type, 1, 0, value, v);

    v = 0;
    v = pv_word(value, v, 0U);
    value[v++] = 2U;
    v = none_text(value, v);
    v = pv_word(value, v, 1U);
    value[v++] = 0U;
    v = pv_u64(value, v, 7U);
    n = pv_tag(payload, n, N_ORDEREDVAL, text_type, 1, 0, value, v);

    v = 0;
    v = pv_word(value, v, 1U);
    v = pv_name(value, v, N_FUNC);
    n = pv_tag(payload, n, N_DELEGATEVAL, delegate_type, 1, 0, value, v);

    v = 0;
    v = pv_word(value, v, 1U);
    v = pv_word(value, v, 1U);
    v = pv_name(value, v, N_FUNC);
    n = pv_tag(payload, n, N_MULTIVAL, multicast_type, 1, 0, value, v);

    v = 0;
    v = pv_word(value, v, 2U);
    v = pv_name(value, v, N_SEGMENT);
    v = pv_name(value, v, N_SEGMENT2);
    v = pv_word(value, v, 1U);
    n = pv_tag(payload, n, N_FIELDVAL, field_path_type, 1, 0, value, v);

    v = 0;
    v = pv_word(value, v, 1U);
    v = pv_word(value, v, 1U);
    v = pv_name(value, v, N_FUNC);
    n = pv_tag(payload, n, N_SPARSEVAL, sparse_type, 1, 0, value, v);

    n = pv_terminator(payload, n);
    const size_t stream_length = n;
    payload[n++] = 0xE5U;
    pv_package fixture =
        pv_make_package(GNames, sizeof(GNames) / sizeof(GNames[0]), payload, n, stream_length);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        pv_release(&fixture);
        return;
    }

    uasset_property_value* decoded = NULL;
    uasset_value_node_info info;
    memset(&info, 0, sizeof(info));
    uasset_string text = {0};

    CHECK(pv_child(&fixture, 0U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_node_count(decoded) == 5U);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_TEXT && info.text_flags == 8U && info.has_text_history == 1U &&
          info.text_history == 0 && info.child_count == 4U);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_FSTRING && info.role == UASSET_VALUE_ROLE_TEXT_FIELD &&
          info.string_units == 2U);
    CHECK(uasset_property_value_get_property_name(decoded, 1U, &text, NULL) == UASSET_OK &&
          pv_text_equals(&text, "Namespace"));
    CHECK(uasset_property_value_get_node(decoded, 3U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_FSTRING && info.string_units == 5U);
    CHECK(uasset_property_value_get_property_name(decoded, 3U, &text, NULL) == UASSET_OK &&
          pv_text_equals(&text, "SourceString"));
    CHECK(uasset_property_value_get_node(decoded, 4U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_FSTRING && info.string_units == 0U);
    CHECK(uasset_property_value_get_property_name(decoded, 4U, &text, NULL) == UASSET_OK &&
          pv_text_equals(&text, "DevNotes"));
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 1U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_node_count(decoded) == 4U);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_TEXT && info.text_history == 10 && info.child_count == 2U);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_TEXT && info.text_history == -1 && info.child_count == 1U &&
          info.next_sibling == 3U);
    CHECK(uasset_property_value_get_node(decoded, 2U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_BOOL && info.boolean == 0U);
    CHECK(uasset_property_value_get_node(decoded, 3U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_UINT8 && info.role == UASSET_VALUE_ROLE_TEXT_FIELD &&
          info.byte_value == 0U);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 2U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_node_count(decoded) == 3U);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_TEXT && info.text_history == 11);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_NAME && info.name_ref.index == (int32_t)N_TABLEID);
    CHECK(uasset_property_value_get_node(decoded, 2U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_FSTRING && info.string_units == 3U);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 3U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_node_count(decoded) == 7U);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_TEXT && info.text_history == 2 && info.child_count == 2U);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_TEXT && info.text_history == -1 && info.child_count == 1U &&
          info.next_sibling == 3U);
    CHECK(uasset_property_value_get_node(decoded, 2U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_BOOL && info.boolean == 0U);
    CHECK(uasset_property_value_get_node(decoded, 3U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_ARRAY && info.role == UASSET_VALUE_ROLE_TEXT_FIELD &&
          info.element_count == 1U && info.child_count == 1U && info.first_child == 4U);
    CHECK(uasset_property_value_get_node(decoded, 4U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_STRUCT && info.role == UASSET_VALUE_ROLE_ELEMENT &&
          info.child_count == 2U && info.first_child == 5U);
    CHECK(uasset_property_value_get_node(decoded, 5U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_INT8 && info.role == UASSET_VALUE_ROLE_FIELD &&
          info.numeric.value.i8 == 0 && info.next_sibling == 6U);
    CHECK(uasset_property_value_get_node(decoded, 6U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_INT64 && info.role == UASSET_VALUE_ROLE_FIELD &&
          info.numeric.value.i64 == 7);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 4U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_node_count(decoded) == 1U);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_DELEGATE && info.has_package_index == 1U &&
          info.package_index == 1 && info.has_name_ref == 1U &&
          info.name_ref.index == (int32_t)N_FUNC);
    CHECK(uasset_property_value_get_reference_path(decoded, 0U, &text, NULL) == UASSET_OK &&
          text.length > 0U);
    uasset_string_release(&text);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 5U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_node_count(decoded) == 2U);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_MULTICAST_INLINE_DELEGATE && info.element_count == 1U &&
          info.child_count == 1U);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_DELEGATE && info.role == UASSET_VALUE_ROLE_ELEMENT &&
          info.package_index == 1 && info.name_ref.index == (int32_t)N_FUNC);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 6U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_node_count(decoded) == 3U);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_FIELD_PATH && info.element_count == 2U &&
          info.has_package_index == 1U && info.package_index == 1 &&
          (info.flags & UASSET_VALUE_FLAG_OWNER_SERIALIZED) != 0U && info.child_count == 2U);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_NAME && info.role == UASSET_VALUE_ROLE_PATH_SEGMENT &&
          info.name_ref.index == (int32_t)N_SEGMENT && info.next_sibling == 2U);
    CHECK(uasset_property_value_get_node(decoded, 2U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_NAME && info.name_ref.index == (int32_t)N_SEGMENT2);
    CHECK(uasset_property_value_get_reference_path(decoded, 0U, &text, NULL) == UASSET_OK &&
          text.length > 0U);
    uasset_string_release(&text);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 7U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_node_count(decoded) == 2U);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_MULTICAST_SPARSE_DELEGATE && info.element_count == 1U &&
          info.child_count == 1U);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_DELEGATE && info.package_index == 1 &&
          info.name_ref.index == (int32_t)N_FUNC);
    uasset_property_value_release(decoded);

    pv_release(&fixture);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_text_delegates_and_field_paths();
    return GFailures == 0 ? 0 : 1;
}
