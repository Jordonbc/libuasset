// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/container_write.h>
#include <libuasset/advanced/property/object_properties.h>

#include <stdio.h>

#include "support/property/tagged_reconstruction_fixture.h"
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum { TARGET_EXPORT = 0, LATER_EXPORT = 1, TARGET_ORDINAL = 0, BOTH_TAGS = 2 };
static int GFailures;
static const uint8_t GLaterBytes[] = {0xed, 0xa4, 0x36, 0x5a};

/** Create, write and independently reopen a synthetic fixture with hash verification. */
static uasset_package* fresh(const recon_bytes* body, int include_later) {
    uasset_package* source = uasset_package_create(NULL);
    uint8_t* bytes = NULL;
    size_t extent = 0;
    uasset_package* package = NULL;
    if (source != NULL &&
        re_add_exports(source, body, include_later ? GLaterBytes : NULL,
                       include_later ? sizeof GLaterBytes : 0U) == UASSET_OK &&
        uasset_package_write_memory(source, NULL, &bytes, &extent, NULL) == UASSET_OK) {
        uasset_open_options options;
        uasset_open_options_init(&options);
        options.verify_saved_hash = 1U;
        package = uasset_package_open_memory(bytes, extent, &options, NULL);
    }
    CHECK(package != NULL);
    uasset_package_release(source);
    uasset_buffer_release(bytes);
    return package;
}

/** Reopen a normal written file with SavedHash verification enabled. */
static uasset_package* reopen(const char* path) {
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1U;
    uasset_package* package = uasset_package_open_file(path, &options, NULL);
    CHECK(package != NULL);
    return package;
}

/** Compare every byte including sibling, None and annotation on the consumer read path. */
static void check_target(uasset_package* p, const recon_bytes* expected) {
    const uint8_t* raw = NULL;
    size_t size = 0;
    CHECK(uasset_package_get_export_payload(p, TARGET_EXPORT, &raw, &size, NULL) == UASSET_OK &&
          raw != NULL && size == expected->size && memcmp(raw, expected->data, size) == 0);
    uasset_object_property_frame frame = {0};
    uasset_tagged_property_list* tags = NULL;
    CHECK(uasset_package_read_export_properties(p, TARGET_EXPORT, &frame, &tags, NULL) ==
          UASSET_OK);
    CHECK(frame.stream.offset == 0 && frame.stream.length == expected->script_end &&
          frame.has_lazy_guid_marker && frame.has_lazy_guid &&
          frame.native_tail_offset == expected->size &&
          uasset_tagged_property_list_count(tags) == BOTH_TAGS);
    uasset_export_info meta = {0};
    CHECK(uasset_package_get_export(p, TARGET_EXPORT, &meta, NULL) == UASSET_OK);
    CHECK(meta.script_serialization_start_offset == 0 &&
          meta.script_serialization_end_offset == (int64_t)expected->script_end &&
          meta.serial_size == (int64_t)expected->size);
    uasset_tagged_property_list_release(tags);
}

/** Reject using a captured exact value edit against a different originating handle. */
static void check_origin(uasset_tagged_value_edit* edit, const recon_bytes* old_body,
                         const recon_bytes* new_value) {
    uasset_package* different = fresh(old_body, 0);
    if (different == NULL)
        return;
    CHECK(uasset_package_apply_tagged_value_edit(different, edit, new_value->data, new_value->size,
                                                 NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    check_target(different, old_body);
    uasset_package_release(different);
}

/** Exercise public edit preparation, staleness, growth and subsequent shrink on files. */
static void roundtrip(const char* path) {
    const recon_bytes old_value = re_nested_value("abc", 0);
    const recon_bytes same_size_other = re_nested_value("xyz", 0);
    const recon_bytes large_value = re_nested_value("a longer container string", 0);
    const recon_bytes small_value = re_nested_value("x", 0);
    const recon_bytes old_body = re_export(&old_value, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const recon_bytes replacement_body =
        re_export(&same_size_other, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const recon_bytes large_body = re_export(&large_value, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const recon_bytes small_body = re_export(&small_value, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    uasset_package* package = fresh(&old_body, 0);
    if (package == NULL)
        return;
    uasset_tagged_value_edit* stale = NULL;
    CHECK(uasset_package_prepare_tagged_value_edit(package, TARGET_EXPORT, TARGET_ORDINAL, &stale,
                                                   NULL) == UASSET_OK &&
          stale != NULL);
    const uint8_t* actual = NULL;
    size_t size = 0;
    CHECK(uasset_tagged_value_edit_get_original_value(stale, &actual, &size, NULL) == UASSET_OK &&
          actual != NULL && size == old_value.size && memcmp(actual, old_value.data, size) == 0);
    check_origin(stale, &old_body, &large_value);

    CHECK(uasset_package_set_export_payload(
              package, TARGET_EXPORT, replacement_body.data, replacement_body.size, 0,
              (int64_t)replacement_body.script_end, NULL) == UASSET_OK);
    uasset_error error = {0};
    CHECK(uasset_package_apply_tagged_value_edit(package, stale, large_value.data, large_value.size,
                                                 &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(strstr(error.message, "original tag and value") != NULL);
    check_target(package, &replacement_body);
    uasset_tagged_value_edit_release(stale);

    uasset_tagged_value_edit* current = NULL;
    CHECK(uasset_package_prepare_tagged_value_edit(package, TARGET_EXPORT, TARGET_ORDINAL, &current,
                                                   &error) == UASSET_OK &&
          current != NULL);
    recon_bytes malformed = large_value;
    malformed.data[malformed.size++] = 0x4a;
    CHECK(uasset_package_apply_tagged_value_edit(package, current, malformed.data, malformed.size,
                                                 &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    check_target(package, &replacement_body);
    CHECK(uasset_package_apply_tagged_value_edit(package, current, large_value.data,
                                                 large_value.size, &error) == UASSET_OK);
    check_target(package, &large_body);
    CHECK(uasset_package_write_file(package, path, NULL, &error) == UASSET_OK);
    uasset_package_release(package);
    package = reopen(path);
    if (package == NULL) {
        uasset_tagged_value_edit_release(current);
        return;
    }
    check_target(package, &large_body);
    CHECK(uasset_tagged_value_edit_get_original_value(current, &actual, &size, NULL) == UASSET_OK &&
          actual != NULL && size == same_size_other.size &&
          memcmp(actual, same_size_other.data, size) == 0);
    uasset_tagged_value_edit_release(current);
    current = NULL;
    CHECK(uasset_package_prepare_tagged_value_edit(package, TARGET_EXPORT, TARGET_ORDINAL, &current,
                                                   &error) == UASSET_OK &&
          current != NULL);
    CHECK(uasset_package_apply_tagged_value_edit(package, current, small_value.data,
                                                 small_value.size, &error) == UASSET_OK);
    check_target(package, &small_body);
    CHECK(uasset_package_write_file(package, path, NULL, &error) == UASSET_OK);
    uasset_tagged_value_edit_release(current);
    uasset_package_release(package);
    package = reopen(path);
    if (package != NULL)
        check_target(package, &small_body);
    uasset_package_release(package);
}

/** Compare the preexisting destination directly, not through a canonical resave. */
static void check_disk_bytes(const char* path, const uint8_t* expected, size_t size) {
    enum { CHUNK_BYTES = 512 };
    uint8_t chunk[CHUNK_BYTES];
    FILE* file = fopen(path, "rb");
    CHECK(file != NULL && expected != NULL);
    if (file == NULL || expected == NULL) {
        if (file != NULL)
            fclose(file);
        return;
    }
    while (size != 0U) {
        const size_t count = size < sizeof chunk ? size : sizeof chunk;
        if (fread(chunk, 1U, count, file) != count || memcmp(expected, chunk, count) != 0) {
            CHECK(0);
            fclose(file);
            return;
        }
        expected += count;
        size -= count;
    }
    CHECK(fgetc(file) == EOF && !ferror(file));
    fclose(file);
}

/** Guard refuses moving later opaque bytes; safe in-place shrink retains their exact address. */
static void check_geometry(const char* path) {
    const recon_bytes old = re_nested_value("fits in the existing slot", 0);
    const recon_bytes large = re_nested_value("this would move the opaque export and must fail", 0);
    const recon_bytes small = re_nested_value("tiny", 0);
    const recon_bytes original = re_export(&old, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const recon_bytes expected = re_export(&small, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    uasset_package* package = fresh(&original, 1);
    if (package == NULL)
        return;
    uasset_export_info before = {0};
    CHECK(uasset_package_get_export(package, LATER_EXPORT, &before, NULL) == UASSET_OK);
    CHECK(uasset_package_write_file(package, path, NULL, NULL) == UASSET_OK);
    uint8_t* baseline = NULL;
    size_t baseline_size = 0;
    CHECK(uasset_package_write_memory(package, NULL, &baseline, &baseline_size, NULL) == UASSET_OK);
    uasset_tagged_value_edit* edit = NULL;
    CHECK(uasset_package_prepare_tagged_value_edit(package, TARGET_EXPORT, TARGET_ORDINAL, &edit,
                                                   NULL) == UASSET_OK &&
          edit != NULL);
    CHECK(uasset_package_apply_tagged_value_edit(package, edit, large.data, large.size, NULL) ==
          UASSET_ERROR_PRESERVATION);
    uint8_t* memory = NULL;
    size_t memory_size = 0;
    CHECK(uasset_package_write_memory(package, NULL, &memory, &memory_size, NULL) == UASSET_OK &&
          memory_size == baseline_size && memory != NULL && baseline != NULL &&
          memcmp(baseline, memory, memory_size) == 0);
    check_disk_bytes(path, baseline, baseline_size);
    uasset_buffer_release(memory);
    uasset_buffer_release(baseline);
    CHECK(uasset_package_apply_tagged_value_edit(package, edit, small.data, small.size, NULL) ==
          UASSET_OK);
    CHECK(uasset_package_write_file(package, path, NULL, NULL) == UASSET_OK);
    uasset_tagged_value_edit_release(edit);
    uasset_package_release(package);
    package = reopen(path);
    if (package == NULL)
        return;
    check_target(package, &expected);
    uasset_export_info after = {0};
    CHECK(uasset_package_get_export(package, LATER_EXPORT, &after, NULL) == UASSET_OK &&
          after.serial_offset == before.serial_offset && after.serial_size == before.serial_size);
    const uint8_t* raw = NULL;
    size_t size = 0;
    CHECK(uasset_package_get_export_payload(package, LATER_EXPORT, &raw, &size, NULL) ==
              UASSET_OK &&
          size == sizeof GLaterBytes && raw != NULL && memcmp(raw, GLaterBytes, size) == 0);
    uasset_package_release(package);
}

/** The published detached encoder composes with this real package edit, not just handbuilt bytes.
 */
static void check_detached_encoder(const char* path) {
    static const uint8_t text[] = "authored through the public detached encoder";
    const recon_bytes previous = re_nested_value("before", 0);
    const recon_bytes expected = re_nested_value((const char*)text, 0);
    const recon_bytes before = re_export(&previous, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const recon_bytes after = re_export(&expected, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    uasset_package* package = fresh(&before, 0);
    if (package == NULL)
        return;
    const uasset_container_write_schema_step schema[] = {{UASSET_FIXED_CONTAINER_ARRAY, 0},
                                                         {UASSET_FIXED_CONTAINER_OPTIONAL, 0},
                                                         {UASSET_FIXED_CONTAINER_ARRAY, 0},
                                                         {UASSET_STRING_CONTAINER_FSTRING, 0}};
    const uasset_fstring_view in = {UASSET_FSTRING_ANSI, sizeof(text) - 1U, text, NULL};
    uasset_fstring_value* leaf = NULL;
    CHECK(uasset_fstring_create(&in, &leaf, NULL) == UASSET_OK);
    const uasset_container_write_node nodes[] = {
        {.kind = UASSET_FIXED_CONTAINER_ARRAY, .child_count = 2},
        {.kind = UASSET_FIXED_CONTAINER_OPTIONAL, .child_count = 1},
        {.kind = UASSET_FIXED_CONTAINER_ARRAY, .child_count = 1},
        {.kind = UASSET_STRING_CONTAINER_FSTRING, .value.fstring = leaf},
        {.kind = UASSET_FIXED_CONTAINER_OPTIONAL}};
    uint8_t* encoded = NULL;
    size_t length = 0;
    CHECK(uasset_encode_container_value(schema, sizeof schema / sizeof *schema, nodes,
                                        sizeof nodes / sizeof *nodes, 0, NULL, &encoded, &length,
                                        NULL) == UASSET_OK &&
          encoded != NULL && length == expected.size &&
          memcmp(encoded, expected.data, length) == 0);
    uasset_tagged_value_edit* edit = NULL;
    CHECK(uasset_package_prepare_tagged_value_edit(package, TARGET_EXPORT, TARGET_ORDINAL, &edit,
                                                   NULL) == UASSET_OK);
    CHECK(uasset_package_apply_tagged_value_edit(package, edit, encoded, length, NULL) ==
          UASSET_OK);
    CHECK(uasset_package_write_file(package, path, NULL, NULL) == UASSET_OK);
    uasset_tagged_value_edit_release(edit);
    uasset_buffer_release(encoded);
    uasset_fstring_release(leaf);
    uasset_package_release(package);
    package = reopen(path);
    if (package != NULL)
        check_target(package, &after);
    uasset_package_release(package);
}

/** A closed binding is stale even though the reopened file and property are unchanged. */
static void check_reopened_owner(const char* path) {
    const recon_bytes old = re_nested_value("same original bytes after closing", 0);
    const recon_bytes new_value = re_nested_value("a different value", 0);
    const recon_bytes body = re_export(&old, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    uasset_package* owner = fresh(&body, 0);
    if (owner == NULL)
        return;
    CHECK(uasset_package_write_file(owner, path, NULL, NULL) == UASSET_OK);
    uasset_tagged_value_edit* old_edit = NULL;
    CHECK(uasset_package_prepare_tagged_value_edit(owner, TARGET_EXPORT, TARGET_ORDINAL, &old_edit,
                                                   NULL) == UASSET_OK);
    uasset_package_release(owner);
    const uint8_t* retained = NULL;
    size_t length = 0;
    CHECK(uasset_tagged_value_edit_get_original_value(old_edit, &retained, &length, NULL) ==
              UASSET_OK &&
          retained != NULL && length == old.size && memcmp(retained, old.data, length) == 0);
    uasset_package* reopened = reopen(path);
    if (reopened != NULL) {
        uasset_tagged_value_edit* new_edit = NULL;
        CHECK(uasset_package_prepare_tagged_value_edit(reopened, TARGET_EXPORT, TARGET_ORDINAL,
                                                       &new_edit, NULL) == UASSET_OK);
        CHECK(uasset_package_apply_tagged_value_edit(reopened, old_edit, new_value.data,
                                                     new_value.size,
                                                     NULL) == UASSET_ERROR_INVALID_ARGUMENT);
        check_target(reopened, &body);
        uasset_tagged_value_edit_release(new_edit);
    }
    uasset_package_release(reopened);
    uasset_tagged_value_edit_release(old_edit);
}

/** Existing ordinal and root name still match, but changing its actual tree is stale. */
static void check_retyped_tag(void) {
    const recon_bytes old = re_nested_value("old tree", 0);
    const recon_bytes names = re_name_value(RE_ASSET, 0);
    const recon_bytes before = re_export(&old, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const recon_bytes changed = re_export(&names, 0, 1, RE_INT, RE_FLAG_STANDARD, 0);
    uasset_package* package = fresh(&before, 0);
    if (package == NULL)
        return;
    uasset_tagged_value_edit* edit = NULL;
    CHECK(uasset_package_prepare_tagged_value_edit(package, TARGET_EXPORT, TARGET_ORDINAL, &edit,
                                                   NULL) == UASSET_OK);
    CHECK(uasset_package_set_export_payload(package, TARGET_EXPORT, changed.data, changed.size, 0,
                                            (int64_t)changed.script_end, NULL) == UASSET_OK);
    CHECK(uasset_package_apply_tagged_value_edit(package, edit, old.data, old.size, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_target(package, &changed);
    uasset_tagged_value_edit_release(edit);
    uasset_package_release(package);
}

/** Prove exact package-name validation and unsupported layout refusal without edit output. */
static void refusals(void) {
    const recon_bytes original = re_name_value(RE_ASSET, 0);
    const recon_bytes wrong = re_name_value(RE_NAME + 1U, 0);
    const recon_bytes body = re_export(&original, 0, 1, RE_INT, RE_FLAG_STANDARD, 0);
    uasset_package* package = fresh(&body, 0);
    if (package == NULL)
        return;
    uasset_tagged_value_edit* edit = NULL;
    CHECK(uasset_package_prepare_tagged_value_edit(package, TARGET_EXPORT, TARGET_ORDINAL, &edit,
                                                   NULL) == UASSET_OK &&
          edit != NULL);
    CHECK(uasset_package_apply_tagged_value_edit(package, edit, wrong.data, wrong.size, NULL) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    check_target(package, &body);
    const recon_bytes unknown = re_export(&original, 0, 1, RE_UNKNOWN, RE_FLAG_STANDARD, 0);
    const recon_bytes extension = re_export(&original, 0, 1, RE_INT, RE_FLAG_EXTENSION, 0);
    const recon_bytes opaque = re_export(&original, 0, 1, RE_INT, RE_FLAG_STANDARD, 1);
    const recon_bytes* invalid[] = {&unknown, &extension, &opaque};
    for (size_t index = 0; index < sizeof invalid / sizeof *invalid; ++index) {
        uasset_package* unsupported = fresh(invalid[index], 0);
        if (unsupported == NULL)
            continue;
        uasset_tagged_value_edit* untouched = edit;
        const uasset_status status = uasset_package_prepare_tagged_value_edit(
            unsupported, TARGET_EXPORT, TARGET_ORDINAL, &untouched, NULL);
        CHECK(
            (status == UASSET_ERROR_UNSUPPORTED_OPERATION || status == UASSET_ERROR_PRESERVATION) &&
            untouched == edit);
        const uint8_t* bytes = NULL;
        size_t size = 0;
        CHECK(uasset_package_get_export_payload(unsupported, TARGET_EXPORT, &bytes, &size, NULL) ==
                  UASSET_OK &&
              bytes != NULL && size == invalid[index]->size &&
              memcmp(bytes, invalid[index]->data, size) == 0);
        uasset_package_release(unsupported);
    }
    uasset_tagged_value_edit_release(edit);
    uasset_package_release(package);
}

int main(int argc, char** argv) {
    if (argc != 2)
        return 1;
    roundtrip(argv[1]);
    check_geometry(argv[1]);
    check_detached_encoder(argv[1]);
    check_reopened_owner(argv[1]);
    check_retyped_tag();
    refusals();
    remove(argv[1]);
    return GFailures != 0;
}
