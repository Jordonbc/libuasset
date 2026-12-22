#include "c_api_internal.h"
#include "libuasset/libuasset_custom_versions.h"
#include "libuasset/libuasset_delegates.h"
#include "libuasset/libuasset_field_path.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {
using Owner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
unsigned Failures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++Failures;                                                                            \
        }                                                                                          \
    } while (false)

constexpr libuasset::Guid GFortnite{0x601d1886U, 0xac644f84U, 0xaa16d3deU, 0x0deac7d6U};
constexpr libuasset::Guid GRelease{0x9c54d522U, 0xa8264fbeU, 0x94210746U, 0x61b482d0U};

enum NameIndex : uint32_t {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_HOLDER,
    N_REF,
    N_FUNC,
    N_FUNC_SUFFIX,
    N_SEG_A,
    N_SEG_B,
    N_DELEGATE_TYPE,
    N_INLINE_TYPE,
    N_SPARSE_TYPE,
    N_FIELD_TYPE,
    N_DELEGATE_VAL,
    N_MULTI_VAL,
    N_FIELD_VAL,
    N_DEFERRED
};

const char* const GNames[] = {"None",
                              "/Script/CoreUObject",
                              "Package",
                              "Class",
                              "Object",
                              "Holder",
                              "Ref",
                              "Func",
                              "Func[bHasPayload]",
                              "SegA",
                              "SegB",
                              "DelegateProperty",
                              "MulticastInlineDelegateProperty",
                              "MulticastSparseDelegateProperty",
                              "FieldPathProperty",
                              "DelegateVal",
                              "MultiVal",
                              "FieldVal",
                              "Deferred"};

void word(std::vector<uint8_t>& out, uint32_t value, bool swapped = false) {
    for (size_t i = 0; i < 4; ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? 3 - i : i) * 8)));
}

void name(std::vector<uint8_t>& out, uint32_t index, uint32_t number = 0) {
    word(out, index);
    word(out, number);
}

Owner make_package(int32_t ue5 = 1018, bool with_exports = false) {
    Owner p(lu_package_create(nullptr), lu_package_release);
    CHECK(p != nullptr);
    if (p == nullptr)
        return p;
    p->package.summary.versions.ue4 = 522;
    p->package.summary.versions.ue5 = ue5;
    uint32_t index = 0;
    for (const char* text : GNames)
        CHECK(lu_package_add_name(p.get(), text, &index, nullptr) == LU_OK);
    lu_import_info imp{};
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    CHECK(lu_package_add_import(p.get(), &imp, &index, nullptr) == LU_OK);
    imp.class_name.index = N_CLASS;
    imp.outer_index = -1;
    imp.object_name.index = N_OBJECT;
    CHECK(lu_package_add_import(p.get(), &imp, &index, nullptr) == LU_OK);
    if (with_exports) {
        const uint8_t holder_payload[] = {0x19};
        lu_export_info entry{};
        entry.class_index = -2;
        entry.object_name.index = N_HOLDER;
        entry.first_export_dependency = -1;
        CHECK(lu_package_add_export(p.get(), &entry, holder_payload, sizeof(holder_payload),
                                    &index, nullptr) == LU_OK);
    }
    return p;
}

std::vector<uint8_t> delegate_record(uint32_t object_index, uint32_t function,
                                     const std::vector<uint8_t>& tail = {}, bool swapped = false) {
    std::vector<uint8_t> out;
    word(out, object_index, swapped);
    name(out, function);
    out.insert(out.end(), tail.begin(), tail.end());
    return out;
}

void modern_tag(std::vector<uint8_t>& stream, uint32_t prop, uint32_t type,
                const std::vector<uint8_t>& value, uint32_t flags = 0) {
    name(stream, prop);
    name(stream, type);
    word(stream, 0); /* no complete-type children */
    word(stream, static_cast<uint32_t>(value.size()));
    stream.push_back(static_cast<uint8_t>(flags));
    stream.insert(stream.end(), value.begin(), value.end());
}

void legacy_tag(std::vector<uint8_t>& stream, uint32_t prop, uint32_t type, uint32_t size,
                uint32_t flags = 0) {
    name(stream, prop);
    name(stream, type);
    word(stream, size);
    word(stream, 0);
    stream.push_back(static_cast<uint8_t>(flags));
    stream.push_back(0);
}

struct StreamFixture {
    Owner owner{nullptr, lu_package_release};
    std::vector<uint8_t> bytes;
    lu_tagged_stream_range range{};
    uint32_t export_index = 0;
};

StreamFixture make_stream(std::vector<uint8_t> stream, int32_t ue5 = 1018) {
    StreamFixture result;
    result.owner = make_package(ue5, false);
    if (!result.owner)
        return result;
    std::vector<uint8_t> payload{0x77};
    const size_t begin = payload.size();
    payload.push_back(0);
    payload.insert(payload.end(), stream.begin(), stream.end());
    const size_t end = payload.size();
    word(payload, 0);
    payload.push_back(0x88);
    lu_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_HOLDER;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = static_cast<int64_t>(begin);
    entry.script_serialization_end_offset = static_cast<int64_t>(end);
    uint32_t index = 0;
    CHECK(lu_package_add_export(result.owner.get(), &entry, payload.data(), payload.size(),
                                &index, nullptr) == LU_OK);
    result.bytes = std::move(payload);
    result.export_index = index;
    result.range = {begin, end - begin, index, 1};
    return result;
}

void test_delegate_single_versions() {
    Owner p = make_package(1018, true);
    if (!p)
        return;
    lu_script_delegate_value out{};
    const std::vector<uint8_t> base = delegate_record(0, 0); /* unbound */

    /* Before v262: 12 bytes, no marker. */
    CHECK(lu_package_decode_script_delegate(p.get(), base.data(), base.size(), &out, nullptr) ==
          LU_OK);
    CHECK(out.is_unbound == 1 && out.reference_kind == LU_REFERENCE_NULL &&
          out.table_index == -1 && out.has_payload_marker == 0 &&
          out.compact_payload_suffix == 0);
    std::vector<uint8_t> trailing = base;
    trailing.push_back(0);
    CHECK(lu_package_decode_script_delegate(p.get(), trailing.data(), trailing.size(), &out,
                                             nullptr) == LU_ERROR_MALFORMED_PROPERTY);

    /* Exactly v262: mandatory 4-byte generic bool marker. */
    p->package.summary.custom_versions.set(GFortnite, 262);
    std::vector<uint8_t> marker = base;
    word(marker, 0);
    CHECK(lu_package_decode_script_delegate(p.get(), marker.data(), marker.size(), &out,
                                             nullptr) == LU_OK);
    CHECK(out.has_payload_marker == 1 && out.payload_marker == 0 && out.is_unbound == 1);
    std::vector<uint8_t> payload = base;
    word(payload, 1);
    CHECK(lu_package_decode_script_delegate(p.get(), payload.data(), payload.size(), &out,
                                             nullptr) == LU_ERROR_SCHEMA_UNRESOLVED);
    std::vector<uint8_t> bad_bool = base;
    word(bad_bool, 2);
    CHECK(lu_package_decode_script_delegate(p.get(), bad_bool.data(), bad_bool.size(), &out,
                                             nullptr) == LU_ERROR_MALFORMED_PROPERTY);
    CHECK(lu_package_decode_script_delegate(p.get(), base.data(), base.size(), &out, nullptr) ==
          LU_ERROR_MALFORMED_PROPERTY);

    /* v263+: compact payload suffix lives in function FName string. */
    p->package.summary.custom_versions.set(GFortnite, 263);
    const std::vector<uint8_t> bound = delegate_record(1, N_FUNC);
    CHECK(lu_package_decode_script_delegate(p.get(), bound.data(), bound.size(), &out, nullptr) ==
          LU_OK);
    CHECK(out.is_unbound == 0 && out.package_index == 1 &&
          out.reference_kind == LU_REFERENCE_EXPORT && out.table_index == 0 &&
          out.function_name.index == N_FUNC && out.compact_payload_suffix == 0);
    const std::vector<uint8_t> suffix = delegate_record(1, N_FUNC_SUFFIX);
    CHECK(lu_package_decode_script_delegate(p.get(), suffix.data(), suffix.size(), &out,
                                             nullptr) == LU_ERROR_SCHEMA_UNRESOLVED);
    const std::vector<uint8_t> invalid_index = delegate_record(9, N_FUNC);
    CHECK(lu_package_decode_script_delegate(p.get(), invalid_index.data(), invalid_index.size(),
                                             &out, nullptr) == LU_ERROR_MALFORMED_PROPERTY);
    const std::vector<uint8_t> invalid_name = delegate_record(0, N_DEFERRED + 100U);
    CHECK(lu_package_decode_script_delegate(p.get(), invalid_name.data(), invalid_name.size(),
                                             &out, nullptr) == LU_ERROR_MALFORMED_PROPERTY);
}

void test_delegate_multicast_validation() {
    Owner p = make_package(1018, true);
    if (!p)
        return;
    p->package.summary.custom_versions.set(GFortnite, 263);
    std::vector<uint8_t> valid;
    word(valid, 2);
    const std::vector<uint8_t> first = delegate_record(1, N_FUNC);
    const std::vector<uint8_t> second = delegate_record(0, 0);
    valid.insert(valid.end(), first.begin(), first.end());
    valid.insert(valid.end(), second.begin(), second.end());
    lu_delegate_list_value* list = nullptr;
    CHECK(lu_package_decode_multicast_delegate(p.get(), valid.data(), valid.size(), &list,
                                                nullptr) == LU_OK && list != nullptr);
    CHECK(lu_delegate_list_count(list) == 2U);
    lu_script_delegate_value entry{};
    CHECK(lu_delegate_list_get(list, 0, &entry, nullptr) == LU_OK && entry.package_index == 1 &&
          entry.function_name.index == N_FUNC);
    CHECK(lu_delegate_list_get(list, 1, &entry, nullptr) == LU_OK && entry.is_unbound == 1);
    lu_delegate_list_release(list);

    std::vector<uint8_t> negative;
    word(negative, 0xffffffffU);
    CHECK(lu_package_decode_multicast_delegate(p.get(), negative.data(), negative.size(), &list,
                                                nullptr) == LU_ERROR_MALFORMED_PROPERTY);
    std::vector<uint8_t> too_large;
    word(too_large, 2);
    too_large.insert(too_large.end(), first.begin(), first.end());
    CHECK(lu_package_decode_multicast_delegate(p.get(), too_large.data(), too_large.size(), &list,
                                                nullptr) == LU_ERROR_MALFORMED_PROPERTY);
    std::vector<uint8_t> extra = valid;
    extra.push_back(0);
    CHECK(lu_package_decode_multicast_delegate(p.get(), extra.data(), extra.size(), &list,
                                                nullptr) == LU_ERROR_MALFORMED_PROPERTY);
    std::vector<uint8_t> zero;
    word(zero, 0);
    CHECK(lu_package_decode_multicast_delegate(p.get(), zero.data(), zero.size(), &list,
                                                nullptr) == LU_OK && list != nullptr &&
          lu_delegate_list_count(list) == 0U);
    lu_delegate_list_release(list);

    /* v262 multicast record requires the 4-byte marker per entry. */
    p->package.summary.custom_versions.set(GFortnite, 262);
    std::vector<uint8_t> v262;
    word(v262, 1);
    const std::vector<uint8_t> item = delegate_record(1, N_FUNC);
    v262.insert(v262.end(), item.begin(), item.end());
    word(v262, 0);
    CHECK(lu_package_decode_multicast_delegate(p.get(), v262.data(), v262.size(), &list,
                                                nullptr) == LU_OK && list != nullptr &&
          lu_delegate_list_count(list) == 1U);
    lu_delegate_list_release(list);
    std::vector<uint8_t> payload = v262;
    payload[payload.size() - 4] = 1;
    CHECK(lu_package_decode_multicast_delegate(p.get(), payload.data(), payload.size(), &list,
                                                nullptr) == LU_ERROR_SCHEMA_UNRESOLVED);
}

void test_delegate_tagged_properties() {
    const std::vector<uint8_t> record = delegate_record(0, 0);
    std::vector<uint8_t> values;
    modern_tag(values, N_DELEGATE_VAL, N_DELEGATE_TYPE, record);
    std::vector<uint8_t> multicast;
    word(multicast, 1);
    multicast.insert(multicast.end(), record.begin(), record.end());
    modern_tag(values, N_MULTI_VAL, N_INLINE_TYPE, multicast);
    modern_tag(values, N_MULTI_VAL, N_SPARSE_TYPE, multicast);
    name(values, N_NONE);
    StreamFixture fixture = make_stream(values);
    if (!fixture.owner)
        return;
    fixture.owner->package.summary.custom_versions.set(GFortnite, 263);

    lu_script_delegate_value single{};
    CHECK(lu_package_get_delegate_property(fixture.owner.get(), &fixture.range, 0, &single,
                                             nullptr) == LU_OK);
    CHECK(single.is_unbound == 1);
    /* Asking for a multicast property through the single getter is unsupported. */
    CHECK(lu_package_get_delegate_property(fixture.owner.get(), &fixture.range, 1, &single,
                                             nullptr) == LU_ERROR_UNSUPPORTED_OPERATION);
    lu_delegate_list_value* list = nullptr;
    CHECK(lu_package_get_multicast_delegate_property(fixture.owner.get(), &fixture.range, 1,
                                                       &list, nullptr) == LU_OK && list != nullptr);
    CHECK(lu_delegate_list_count(list) == 1U);
    lu_delegate_list_release(list);
    list = nullptr;
    CHECK(lu_package_get_multicast_delegate_property(fixture.owner.get(), &fixture.range, 2,
                                                       &list, nullptr) == LU_OK && list != nullptr);
    CHECK(lu_delegate_list_count(list) == 1U);
    lu_delegate_list_release(list);
    list = nullptr;
    CHECK(lu_package_get_multicast_delegate_property(fixture.owner.get(), &fixture.range, 0,
                                                       &list, nullptr) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
}

void test_field_path_values() {
    /* Owner-path resolution and validation. */
    std::vector<uint8_t> value;
    word(value, 1);
    name(value, N_SEG_A);
    word(value, 1); /* export index 0 */
    std::vector<uint8_t> values;
    modern_tag(values, N_FIELD_VAL, N_FIELD_TYPE, value);
    /* Owner 0 clears path, even when segments preceded it. */
    std::vector<uint8_t> cleared;
    word(cleared, 1);
    name(cleared, N_SEG_A);
    word(cleared, 0);
    modern_tag(values, N_FIELD_VAL, N_FIELD_TYPE, cleared);
    /* Single None segment normalizes. */
    std::vector<uint8_t> none_segment;
    word(none_segment, 1);
    name(none_segment, N_NONE);
    word(none_segment, 1);
    modern_tag(values, N_FIELD_VAL, N_FIELD_TYPE, none_segment);
    /* Empty path with owner gate still carries owner. */
    std::vector<uint8_t> empty;
    word(empty, 0);
    word(empty, 0);
    modern_tag(values, N_FIELD_VAL, N_FIELD_TYPE, empty);
    /* Invalid owner index. */
    std::vector<uint8_t> bad_owner;
    word(bad_owner, 1);
    name(bad_owner, N_SEG_A);
    word(bad_owner, 99);
    modern_tag(values, N_FIELD_VAL, N_FIELD_TYPE, bad_owner);
    /* Negative count. */
    std::vector<uint8_t> negative_count;
    word(negative_count, 0xffffffffU);
    word(negative_count, 0);
    modern_tag(values, N_FIELD_VAL, N_FIELD_TYPE, negative_count);
    /* Truncated segment name. */
    std::vector<uint8_t> truncated_segment;
    word(truncated_segment, 1);
    word(truncated_segment, N_SEG_A);
    word(truncated_segment, 0); /* only half a NameRef plus owner = trailing/truncated */
    modern_tag(values, N_FIELD_VAL, N_FIELD_TYPE, truncated_segment);
    /* Trailing byte after owner. */
    std::vector<uint8_t> trailing;
    word(trailing, 0);
    word(trailing, 0);
    trailing.push_back(0xaaU);
    modern_tag(values, N_FIELD_VAL, N_FIELD_TYPE, trailing);
    name(values, N_NONE);
    StreamFixture fixture = make_stream(values);
    if (!fixture.owner)
        return;
    fixture.owner->package.summary.custom_versions.set(GFortnite, 33);

    lu_field_path_value* path = nullptr;
    CHECK(lu_package_get_field_path_property(fixture.owner.get(), &fixture.range, 0, &path,
                                              nullptr) == LU_OK && path != nullptr);
    lu_field_path_view view{};
    CHECK(lu_field_path_get_view(path, &view, nullptr) == LU_OK);
    CHECK(view.segment_count == 1U && view.segments != nullptr &&
          view.segments[0].index == N_SEG_A &&
          (view.flags & LU_FIELD_PATH_FLAG_OWNER_SERIALIZED) != 0U &&
          (view.flags & LU_FIELD_PATH_FLAG_NORMALIZED_EMPTY) == 0U &&
          view.owner_package_index == 1 &&
          view.owner_reference_kind == LU_REFERENCE_EXPORT && view.owner_table_index == 0 &&
          view.path_length > 0U && view.path[0] != '\0');
    lu_field_path_release(path);
    path = nullptr;

    CHECK(lu_package_get_field_path_property(fixture.owner.get(), &fixture.range, 1, &path,
                                              nullptr) == LU_OK && path != nullptr);
    CHECK(lu_field_path_get_view(path, &view, nullptr) == LU_OK &&
          view.segment_count == 0U && view.segments == nullptr &&
          (view.flags & LU_FIELD_PATH_FLAG_NORMALIZED_EMPTY) != 0U &&
          view.owner_package_index == 0 && view.path_length == 0U);
    lu_field_path_release(path);
    path = nullptr;

    CHECK(lu_package_get_field_path_property(fixture.owner.get(), &fixture.range, 2, &path,
                                              nullptr) == LU_OK && path != nullptr);
    CHECK(lu_field_path_get_view(path, &view, nullptr) == LU_OK &&
          view.segment_count == 0U &&
          (view.flags & LU_FIELD_PATH_FLAG_NORMALIZED_EMPTY) != 0U &&
          view.owner_package_index == 1);
    lu_field_path_release(path);
    path = nullptr;

    CHECK(lu_package_get_field_path_property(fixture.owner.get(), &fixture.range, 3, &path,
                                              nullptr) == LU_OK && path != nullptr);
    CHECK(lu_field_path_get_view(path, &view, nullptr) == LU_OK &&
          view.segment_count == 0U && view.owner_package_index == 0);
    lu_field_path_release(path);
    path = nullptr;

    CHECK(lu_package_get_field_path_property(fixture.owner.get(), &fixture.range, 4, &path,
                                              nullptr) == LU_ERROR_MALFORMED_PROPERTY &&
          path == nullptr);
    CHECK(lu_package_get_field_path_property(fixture.owner.get(), &fixture.range, 5, &path,
                                              nullptr) == LU_ERROR_MALFORMED_PROPERTY &&
          path == nullptr);
    CHECK(lu_package_get_field_path_property(fixture.owner.get(), &fixture.range, 6, &path,
                                              nullptr) == LU_ERROR_MALFORMED_PROPERTY &&
          path == nullptr);
    CHECK(lu_package_get_field_path_property(fixture.owner.get(), &fixture.range, 7, &path,
                                              nullptr) == LU_ERROR_MALFORMED_PROPERTY &&
          path == nullptr);

    /* Pre-owner-gate versions (FMB < 33 and Release < 30) omit owner. */
    std::vector<uint8_t> pre;
    word(pre, 2);
    name(pre, N_SEG_A);
    name(pre, N_SEG_B);
    std::vector<uint8_t> pre_values;
    modern_tag(pre_values, N_FIELD_VAL, N_FIELD_TYPE, pre);
    name(pre_values, N_NONE);
    StreamFixture pre_fixture = make_stream(pre_values);
    if (!pre_fixture.owner)
        return;
    pre_fixture.owner->package.summary.custom_versions.set(GFortnite, 32);
    pre_fixture.owner->package.summary.custom_versions.set(GRelease, 29);
    uint8_t gate = 0xff;
    CHECK(lu_package_field_path_owner_serialized(pre_fixture.owner.get(), &gate, nullptr) ==
          LU_OK && gate == 0);
    CHECK(lu_package_get_field_path_property(pre_fixture.owner.get(), &pre_fixture.range, 0,
                                              &path, nullptr) == LU_OK && path != nullptr);
    CHECK(lu_field_path_get_view(path, &view, nullptr) == LU_OK && view.segment_count == 2U &&
          (view.flags & LU_FIELD_PATH_FLAG_OWNER_SERIALIZED) == 0U &&
          view.path_length == 9U && std::string(view.path, view.path_length) == "SegA.SegB");
    lu_field_path_release(path);
    path = nullptr;

    pre_fixture.owner->package.summary.custom_versions.set(GRelease, 30);
    CHECK(lu_package_field_path_owner_serialized(pre_fixture.owner.get(), &gate, nullptr) ==
          LU_OK && gate == 1);
    /* A pre-gate stream now has four trailing bytes where owner is required. */
    CHECK(lu_package_get_field_path_property(pre_fixture.owner.get(), &pre_fixture.range, 0,
                                              &path, nullptr) ==
          LU_ERROR_MALFORMED_PROPERTY);
}

void test_delegate_legacy_tag() {
    std::vector<uint8_t> stream;
    const std::vector<uint8_t> record = delegate_record(0, 0);
    legacy_tag(stream, N_DELEGATE_VAL, N_DELEGATE_TYPE, static_cast<uint32_t>(record.size()));
    stream.insert(stream.end(), record.begin(), record.end());
    name(stream, N_NONE);
    StreamFixture fixture = make_stream(stream, 1011);
    if (!fixture.owner)
        return;
    lu_script_delegate_value out{};
    CHECK(lu_package_get_delegate_property(fixture.owner.get(), &fixture.range, 0, &out,
                                             nullptr) == LU_OK);
    CHECK(out.is_unbound == 1);
}
} // namespace

int main() {
    test_delegate_single_versions();
    test_delegate_multicast_validation();
    test_delegate_tagged_properties();
    test_field_path_values();
    test_delegate_legacy_tag();
    return Failures == 0 ? 0 : 1;
}
