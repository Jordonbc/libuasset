#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/property/delegates.h>
#include <libuasset/advanced/property/ftext.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int GFailures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                        \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void word(uint8_t* out, size_t* at, uint32_t value) {
    for (unsigned int i = 0; i < 4; ++i)
        out[(*at)++] = (uint8_t)(value >> (8U * i));
}
static void u16(uint8_t* out, size_t* at, uint16_t value) {
    out[(*at)++] = (uint8_t)(value & 0xffU);
    out[(*at)++] = (uint8_t)(value >> 8U);
}
static void u64(uint8_t* out, size_t* at, uint64_t value) {
    for (unsigned int i = 0; i < 8; ++i)
        out[(*at)++] = (uint8_t)(value >> (8U * i));
}
static void fstring(uint8_t* out, size_t* at, const char* text) {
    const size_t length = strlen(text);
    word(out, at, (uint32_t)(length + 1U));
    memcpy(out + *at, text, length + 1U);
    *at += length + 1U;
}
static void base_text(uint8_t* out, size_t* at, const char* source) {
    word(out, at, 0U);
    out[(*at)++] = 0U;
    fstring(out, at, "");
    fstring(out, at, "");
    fstring(out, at, source);
}

static lu_status key_callback(void* user_data, const uint8_t* data, size_t available,
                              size_t* consumed, lu_string* out_key_text, lu_error* error) {
    int* calls = (int*)user_data;
    (void)error;
    ++*calls;
    if (available < 1U)
        return LU_ERROR_MALFORMED_PROPERTY;
    const size_t length = data[0];
    if (length == 0U || length + 1U > available)
        return LU_ERROR_MALFORMED_PROPERTY;
    char* text = (char*)malloc(length + 1U);
    if (text == NULL)
        return LU_ERROR_INTERNAL;
    memcpy(text, data + 1U, length);
    text[length] = '\0';
    out_key_text->data = text;
    out_key_text->length = length;
    *consumed = length + 1U;
    return LU_OK;
}

static lu_status payload_callback(void* user_data, const uint8_t* data, size_t available,
                                  lu_delegate_payload_value* out_value, size_t* consumed,
                                  lu_error* error) {
    int* calls = (int*)user_data;
    (void)error;
    ++*calls;
    if (available < 14U)
        return LU_ERROR_MALFORMED_PROPERTY;
    const uint32_t magic = (uint32_t)data[0] | ((uint32_t)data[1] << 8U) |
                           ((uint32_t)data[2] << 16U) | ((uint32_t)data[3] << 24U);
    if (magic != 0xABCD1234U)
        return LU_ERROR_MALFORMED_PROPERTY;
    uint64_t scalar = 0;
    for (unsigned int i = 0; i < 8; ++i)
        scalar |= (uint64_t)data[4U + i] << (8U * i);
    const uint16_t length = (uint16_t)(data[12] | (uint16_t)(data[13] << 8));
    if (14U + length > available)
        return LU_ERROR_MALFORMED_PROPERTY;
    char* text = (char*)malloc((size_t)length + 1U);
    if (text == NULL)
        return LU_ERROR_INTERNAL;
    memcpy(text, data + 14U, length);
    text[length] = '\0';
    out_value->schema_kind = 9U;
    out_value->scalar = scalar;
    out_value->text.data = text;
    out_value->text.length = length;
    *consumed = 14U + length;
    return LU_OK;
}

static void test_named_format_hook(void) {
    lu_package* package = lu_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL)
        return;
    uint8_t value[256] = {0};
    size_t at = 0;
    word(value, &at, 0U);
    value[at++] = 1U;
    base_text(value, &at, "Fmt");
    word(value, &at, 1U);
    value[at++] = 2U;
    value[at++] = 'O';
    value[at++] = 'K';
    value[at++] = 0U;
    u64(value, &at, 7U);

    int calls = 0;
    lu_ftext_named_format_hook hook;
    memset(&hook, 0, sizeof(hook));
    hook.struct_size = sizeof(hook);
    hook.user_data = &calls;
    hook.decode = key_callback;
    lu_ftext_decode_gates gates;
    memset(&gates, 0, sizeof(gates));
    gates.struct_size = sizeof(gates);
    gates.named_format_hook = &hook;
    lu_property_value* decoded = NULL;
    size_t consumed = 0;
    CHECK(lu_package_decode_ftext_value(package, value, at, &gates, &decoded, &consumed, NULL) ==
              LU_OK &&
          decoded != NULL && consumed == at);
    CHECK(calls == 1);
    if (decoded != NULL) {
        int found_key = 0;
        for (uint32_t i = 0; i < lu_property_value_node_count(decoded); ++i) {
            lu_value_node_info info;
            memset(&info, 0, sizeof(info));
            if (lu_property_value_get_node(decoded, i, &info, NULL) == LU_OK &&
                info.kind == LU_VALUE_UTF8_STRING) {
                lu_string text = {0};
                if (lu_property_value_get_string(decoded, i, &text, NULL) == LU_OK) {
                    if (text.length == 2U && memcmp(text.data, "OK", 2U) == 0)
                        found_key = 1;
                    lu_string_release(&text);
                }
            }
        }
        CHECK(found_key);
        lu_property_value_release(decoded);
        decoded = NULL;
    }
    gates.named_format_hook = NULL;
    CHECK(lu_package_decode_ftext_value(package, value, at, &gates, &decoded, &consumed, NULL) ==
              LU_ERROR_SCHEMA_UNRESOLVED &&
          decoded == NULL);
    lu_package_release(package);
}

static void test_delegate_payload_hook(void) {
    lu_package* package = lu_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL)
        return;
    const lu_custom_version_key fortnite = {0x601d1886U, 0xac644f84U, 0xaa16d3deU, 0x0deac7d6U};
    CHECK(lu_package_declare_custom_version(package, fortnite, 262, NULL) == LU_OK);

    uint8_t record[128] = {0};
    size_t at = 0;
    word(record, &at, 0U); /* object */
    word(record, &at, 0U); /* function index None */
    word(record, &at, 0U); /* function number */
    word(record, &at, 1U); /* bHasPayload */
    word(record, &at, 0xABCD1234U);
    u64(record, &at, 0x0102030405060708ULL);
    u16(record, &at, 2U);
    record[at++] = 'H';
    record[at++] = 'i';

    int calls = 0;
    lu_delegate_payload_hook hook;
    memset(&hook, 0, sizeof(hook));
    hook.struct_size = sizeof(hook);
    hook.user_data = &calls;
    hook.decode = payload_callback;
    lu_script_delegate_value out;
    memset(&out, 0, sizeof(out));
    size_t consumed = 0;
    CHECK(lu_package_decode_script_delegate(package, record, at, &hook, &out, &consumed, NULL) ==
              LU_OK &&
          consumed == at);
    CHECK(calls == 1 && out.has_payload == 1U && out.payload_schema_kind == 9U &&
          out.payload_scalar == 0x0102030405060708ULL && out.payload_text.data != NULL &&
          strcmp(out.payload_text.data, "Hi") == 0);
    lu_script_delegate_value_release(&out);

    lu_script_delegate_value unchanged;
    unchanged.struct_size = 42U;
    CHECK(lu_package_decode_script_delegate(package, record, at, NULL, &unchanged, &consumed,
                                            NULL) == LU_ERROR_SCHEMA_UNRESOLVED &&
          unchanged.struct_size == 42U);
    lu_package_release(package);
}

int main(void) {
    test_named_format_hook();
    test_delegate_payload_hook();
    return GFailures == 0 ? 0 : 1;
}
