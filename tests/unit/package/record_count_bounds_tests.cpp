#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/property/ftext.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "format/binary_io.h"
#include "property/property_values_detail.h"
#include "support/blueprint/blueprint_fixture.h"
#include "support/property/property_value_semantics_fixture.h"

namespace {

int GFailures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::int32_t kUe4Version = 522;
constexpr std::int32_t kUe5Version = 1018;
constexpr std::uint32_t kSentinelValue = 0x1234U;
constexpr std::uint32_t kTwoEntries = 2U;
constexpr std::uint32_t kOneEntry = 1U;
constexpr std::int32_t kNegativeCount = -1;
constexpr std::int32_t kZeroCount = 0;
constexpr std::size_t kShortTailBytes = 4U;
constexpr std::size_t kNamedFormatShortTailBytes = 2U;
constexpr std::uint64_t kSentinelOffset = 0xA5A5A5A5ULL;
constexpr std::uint64_t kSentinelSize = 0x5A5A5A5AULL;
constexpr std::uint32_t kShaderBlockDataBytes = 1U;
constexpr std::uint32_t kShaderSecondBlockLength = 1U;
constexpr std::uint8_t kNamedFormatHistory = 1U;
constexpr std::uint8_t kBaseTextHistory = 0U;

/** Builds a Blueprint format snapshot accepted by decode entry points. */
uasset_blueprint_format make_blueprint_format() {
    uasset_blueprint_format format{};
    format.struct_size = sizeof(format);
    format.file_version_ue4 = kUe4Version;
    format.blueprints_object_version = 10;
    format.framework_object_version = 40;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    return format;
}

/** Finishes an export payload with a None terminator and lazy GUID marker. */
void finish_blueprint_payload(blueprint_fixture_buf& payload, std::int64_t& script_end) {
    blueprint_fixture_put_terminator(&payload);
    script_end = static_cast<std::int64_t>(payload.size);
    blueprint_fixture_put_bool32(&payload, 0);
}

/** Adds one UserDefinedStruct export carrying a PropertyIDs array tag. */
bool add_property_ids_export(blueprint_fixture_pkg& pkg, std::int32_t count,
                             std::size_t tail_bytes) {
    const std::uint32_t n_property_ids = blueprint_fixture_tag_name(&pkg, "PropertyIDs");
    const std::uint32_t n_array = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
    const std::uint32_t n_struct = blueprint_fixture_tag_name(&pkg, "StructProperty");
    const std::uint32_t n_property_id = blueprint_fixture_tag_name(&pkg, "UserPropertyId");
    const std::uint32_t n_asset = blueprint_fixture_tag_name(&pkg, "StructAsset");
    blueprint_fixture_buf payload{};
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_buf value{};
    blueprint_fixture_put_i32(&value, count);
    for (std::size_t index = 0U; index < tail_bytes; ++index) {
        blueprint_fixture_put_u8(&value, 0U);
    }
    const blueprint_fixture_type_node nodes[] = {
        {n_array, 1}, {n_struct, 1}, {n_property_id, 1}, {pkg.n_core, 0}};
    blueprint_fixture_put_tag(&payload, n_property_ids, nodes, 4U, 0U, nullptr, value.data,
                              value.size);
    std::int64_t script_end = 0;
    finish_blueprint_payload(payload, script_end);
    return blueprint_fixture_add_export(&pkg, pkg.class_user_struct_ref, n_asset, payload.data,
                                        payload.size, script_end, 0U) == 0;
}

/** Runs one PropertyIDs malformed-count case and checks transactional output. */
void check_property_ids_case(std::int32_t count, std::size_t tail_bytes, std::size_t max_entries,
                             const char* expected_message_fragment) {
    blueprint_fixture_pkg pkg{};
    CHECK(blueprint_fixture_setup_package(&pkg));
    if (pkg.package == nullptr) {
        return;
    }
    CHECK(add_property_ids_export(pkg, count, tail_bytes));
    if (max_entries != 0U) {
        pkg.package->package.limits.max_section_entries = max_entries;
    }
    const uasset_blueprint_format format = make_blueprint_format();
    uasset_blueprint_object* object = reinterpret_cast<uasset_blueprint_object*>(0x1);
    uasset_blueprint_object* const sentinel = object;
    uasset_error error{};
    const uasset_status status =
        uasset_blueprint_decode_object(pkg.package, 0U, &format, nullptr, &object, &error);
    CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(object == sentinel);
    CHECK(error.message[0] != '\0');
    if (expected_message_fragment != nullptr) {
        CHECK(std::strstr(error.message, expected_message_fragment) != nullptr);
    }
    blueprint_fixture_release_package(&pkg);
}

/** Verifies PropertyIDs count rejection without emitting an object. */
void test_property_ids_count_bounds() {
    check_property_ids_case(kTwoEntries, kShortTailBytes, 0U, "remaining bytes");
    check_property_ids_case(kTwoEntries, kShortTailBytes, kOneEntry, "configured entry limit");
}

/** Runs one MetaDataArray malformed-count case and checks transactional output. */
void check_metadata_array_case(std::int32_t count, std::size_t tail_bytes,
                               std::int32_t max_metadata_entries,
                               const char* expected_message_fragment) {
    blueprint_fixture_pkg pkg{};
    CHECK(blueprint_fixture_setup_package(&pkg));
    if (pkg.package == nullptr) {
        return;
    }
    const std::uint32_t n_metadata = blueprint_fixture_tag_name(&pkg, "MetaDataArray");
    const std::uint32_t n_array = blueprint_fixture_tag_name(&pkg, "ArrayProperty");
    blueprint_fixture_buf variable{};
    blueprint_fixture_buf value{};
    blueprint_fixture_put_i32(&value, count);
    for (std::size_t index = 0U; index < tail_bytes; ++index) {
        blueprint_fixture_put_u8(&value, 0U);
    }
    blueprint_fixture_put_tag_simple(&variable, n_metadata, n_array, 0U, value.data, value.size);
    blueprint_fixture_put_terminator(&variable);
    if (max_metadata_entries > 0) {
        pkg.package->package.limits.max_metadata_entries =
            static_cast<std::uint64_t>(max_metadata_entries);
    }
    const uasset_blueprint_format format = make_blueprint_format();
    uasset_blueprint_variable* decoded = reinterpret_cast<uasset_blueprint_variable*>(0x1);
    uasset_blueprint_variable* const sentinel = decoded;
    std::size_t consumed = kSentinelValue;
    uasset_error error{};
    const uasset_status status = uasset_blueprint_decode_variable(pkg.package, variable.data, variable.size,
                                                          &format, &decoded, &consumed, &error);
    CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(decoded == sentinel);
    CHECK(consumed == kSentinelValue);
    CHECK(error.message[0] != '\0');
    if (expected_message_fragment != nullptr) {
        CHECK(std::strstr(error.message, expected_message_fragment) != nullptr);
    }
    blueprint_fixture_release_package(&pkg);
}

/** Verifies MetaDataArray negative, oversized and truncated counts. */
void test_metadata_array_count_bounds() {
    check_metadata_array_case(kNegativeCount, 0U, 0, "negative");
    check_metadata_array_case(kTwoEntries, kShortTailBytes, 1, "configured entry limit");
    check_metadata_array_case(kTwoEntries, kShortTailBytes, 0, "remaining bytes");
}

/** Creates a package with UE5 versions suitable for standalone FText decoding. */
PackageOwner make_ftext_package(std::size_t max_container_elements) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (package == nullptr) {
        return package;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    if (max_container_elements != 0U) {
        package->package.limits.max_container_elements = max_container_elements;
    }
    return package;
}

/** Builds a NamedFormat FText with a chosen count and trailing byte count. */
blueprint_fixture_buf make_named_format_value(std::int32_t count, std::size_t tail_bytes) {
    blueprint_fixture_buf value{};
    blueprint_fixture_put_u32(&value, 0U);
    blueprint_fixture_put_u8(&value, kNamedFormatHistory);
    blueprint_fixture_put_u32(&value, 0U);
    blueprint_fixture_put_u8(&value, kBaseTextHistory);
    blueprint_fixture_put_fstring(&value, "");
    blueprint_fixture_put_fstring(&value, "");
    blueprint_fixture_put_fstring(&value, "");
    blueprint_fixture_put_i32(&value, count);
    for (std::size_t index = 0U; index < tail_bytes; ++index) {
        blueprint_fixture_put_u8(&value, 0U);
    }
    return value;
}

/** Dummy NamedFormat key callback that must not be reached by count bounds. */
uasset_status dummy_named_key_decode(void*, const std::uint8_t*, std::size_t, std::size_t*, uasset_string*,
                                 uasset_error*) {
    return UASSET_ERROR_MALFORMED_PROPERTY;
}

/** Runs one NamedFormat malformed-count case and checks transactional output. */
void check_named_format_case(std::int32_t count, std::size_t tail_bytes,
                             std::size_t max_container_elements, bool provide_hook,
                             const char* expected_message_fragment) {
    PackageOwner package = make_ftext_package(max_container_elements);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const blueprint_fixture_buf value = make_named_format_value(count, tail_bytes);
    uasset_ftext_named_format_hook hook{};
    hook.struct_size = sizeof(hook);
    hook.decode = &dummy_named_key_decode;
    uasset_ftext_decode_gates gates{};
    gates.struct_size = sizeof(gates);
    if (provide_hook) {
        gates.named_format_hook = &hook;
    }
    uasset_property_value* decoded = reinterpret_cast<uasset_property_value*>(0x1);
    uasset_property_value* const sentinel = decoded;
    std::size_t consumed = kSentinelValue;
    uasset_error error{};
    const uasset_status status = uasset_package_decode_ftext_value(package.get(), value.data, value.size,
                                                           &gates, &decoded, &consumed, &error);
    CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(decoded == sentinel);
    CHECK(consumed == kSentinelValue);
    CHECK(error.message[0] != '\0');
    if (expected_message_fragment != nullptr) {
        CHECK(std::strstr(error.message, expected_message_fragment) != nullptr);
    }
}

/** Verifies NamedFormat count negative, oversized, truncated and zero-boundary cases. */
void test_named_format_count_bounds() {
    check_named_format_case(kNegativeCount, 0U, 0U, true, "invalid");
    check_named_format_case(kTwoEntries, 0U, kOneEntry, true, "invalid");
    check_named_format_case(kTwoEntries, kNamedFormatShortTailBytes, 0U, true, "remaining bytes");

    PackageOwner package = make_ftext_package(0U);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const blueprint_fixture_buf value = make_named_format_value(kZeroCount, 0U);
    uasset_property_value* decoded = nullptr;
    std::size_t consumed = 0U;
    uasset_error error{};
    CHECK(uasset_package_decode_ftext_value(package.get(), value.data, value.size, nullptr, &decoded,
                                        &consumed, &error) == UASSET_OK);
    CHECK(decoded != nullptr && consumed == value.size);
    if (decoded != nullptr) {
        uasset_property_value_release(decoded);
    }
}

/** Verifies FieldPath count validation against container and value node limits. */
void test_field_path_count_bounds() {
    const libuasset::NameTable names = property_value_semantics::make_names();
    libuasset::Package package = property_value_semantics::make_package(names, false, kUe5Version);
    package.summary.custom_versions.set(libuasset::kReleaseObjectVersionKey, 30);
    package.limits.max_value_nodes = 1U;

    std::vector<std::uint8_t> null_owner_value;
    property_value_semantics::append_i32(null_owner_value, static_cast<std::int32_t>(kTwoEntries),
                                         false);
    property_value_semantics::append_name_ref(null_owner_value, 1U, false);
    property_value_semantics::append_name_ref(null_owner_value, 2U, false);
    property_value_semantics::append_i32(null_owner_value, 0, false);
    libuasset::value_detail::DecodeState null_owner_state(package, package.limits);
    libuasset::BinaryReader null_owner_reader(null_owner_value, false);
    libuasset::ValueResult<std::uint32_t> null_owner =
        libuasset::value_detail::decode_field_path_value(null_owner_state, null_owner_reader, 0U,
                                                         UASSET_VALUE_NO_INDEX, UASSET_VALUE_ROLE_ROOT);
    CHECK(null_owner.has_value());
    if (null_owner) {
        CHECK(*null_owner == 0U);
        CHECK(null_owner_state.doc.nodes.size() == 1U);
        CHECK(null_owner_state.doc.nodes[0].element_count == 0U);
        CHECK((null_owner_state.doc.nodes[0].flags & UASSET_VALUE_FLAG_NORMALIZED_EMPTY) != 0U);
    }

    std::vector<std::uint8_t> bounded_value;
    property_value_semantics::append_i32(bounded_value, static_cast<std::int32_t>(kTwoEntries),
                                         false);
    property_value_semantics::append_name_ref(bounded_value, 1U, false);
    property_value_semantics::append_name_ref(bounded_value, 2U, false);
    property_value_semantics::append_i32(bounded_value, 1, false);
    libuasset::value_detail::DecodeState bounded_state(package, package.limits);
    libuasset::BinaryReader bounded_reader(bounded_value, false);
    libuasset::ValueResult<std::uint32_t> bounded =
        libuasset::value_detail::decode_field_path_value(bounded_state, bounded_reader, 0U,
                                                         UASSET_VALUE_NO_INDEX, UASSET_VALUE_ROLE_ROOT);
    CHECK(!bounded.has_value());
    if (!bounded) {
        CHECK(bounded.error().category == libuasset::ErrorCategory::unsupported_operation);
        CHECK(bounded.error().message.find("FieldPath segment count") != std::string::npos);
    }

    std::vector<std::uint8_t> truncated_value;
    property_value_semantics::append_i32(truncated_value, static_cast<std::int32_t>(kTwoEntries),
                                         false);
    property_value_semantics::append_name_ref(truncated_value, 1U, false);
    libuasset::value_detail::DecodeState truncated_state(package, package.limits);
    libuasset::BinaryReader truncated_reader(truncated_value, false);
    libuasset::ValueResult<std::uint32_t> truncated =
        libuasset::value_detail::decode_field_path_value(truncated_state, truncated_reader, 0U,
                                                         UASSET_VALUE_NO_INDEX, UASSET_VALUE_ROLE_ROOT);
    CHECK(!truncated.has_value());
    if (!truncated) {
        CHECK(truncated.error().category == libuasset::ErrorCategory::malformed_property);
    }

    std::vector<std::uint8_t> negative_value;
    property_value_semantics::append_i32(negative_value, kNegativeCount, false);
    libuasset::value_detail::DecodeState negative_state(package, package.limits);
    libuasset::BinaryReader negative_reader(negative_value, false);
    libuasset::ValueResult<std::uint32_t> negative =
        libuasset::value_detail::decode_field_path_value(negative_state, negative_reader, 0U,
                                                         UASSET_VALUE_NO_INDEX, UASSET_VALUE_ROLE_ROOT);
    CHECK(!negative.has_value());
    if (!negative) {
        CHECK(negative.error().category == libuasset::ErrorCategory::malformed_property);
    }
}

/** Verifies shader-map count bounds and transactional block outputs. */
void test_shader_map_count_bounds() {
    std::vector<std::uint8_t> short_count;
    short_count.push_back(2U);
    short_count.push_back(0U);
    short_count.push_back(0U);
    short_count.push_back(0U);
    short_count.push_back(0U);
    short_count.push_back(0U);
    short_count.push_back(0U);
    short_count.push_back(0U);
    uasset_byte_range blocks[2] = {{kSentinelOffset, kSentinelSize}, {kSentinelOffset, kSentinelSize}};
    const uasset_byte_range first_sentinel = blocks[0];
    const uasset_byte_range second_sentinel = blocks[1];
    std::uint32_t count = kSentinelValue;
    std::uint64_t consumed = kSentinelValue;
    uasset_error error{};
    CHECK(uasset_material_shader_maps_decode(0U, short_count.data(), short_count.size(), blocks, 2U,
                                         &count, &consumed,
                                         &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(count == kSentinelValue && consumed == kSentinelValue);
    CHECK(blocks[0].offset == first_sentinel.offset && blocks[0].size == first_sentinel.size);
    CHECK(blocks[1].offset == second_sentinel.offset && blocks[1].size == second_sentinel.size);

    std::vector<std::uint8_t> incomplete_entries;
    incomplete_entries.push_back(2U);
    incomplete_entries.push_back(0U);
    incomplete_entries.push_back(0U);
    incomplete_entries.push_back(0U);
    incomplete_entries.push_back(kShaderBlockDataBytes);
    incomplete_entries.push_back(0U);
    incomplete_entries.push_back(0U);
    incomplete_entries.push_back(0U);
    incomplete_entries.push_back(0x41U);
    incomplete_entries.push_back(kShaderSecondBlockLength);
    incomplete_entries.push_back(0U);
    incomplete_entries.push_back(0U);
    incomplete_entries.push_back(0U);
    blocks[0] = first_sentinel;
    blocks[1] = second_sentinel;
    CHECK(uasset_material_shader_maps_decode(0U, incomplete_entries.data(), incomplete_entries.size(),
                                         blocks, 2U, &count, &consumed,
                                         &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(count == kSentinelValue && consumed == kSentinelValue);
    CHECK(blocks[0].offset == first_sentinel.offset && blocks[0].size == first_sentinel.size);
    CHECK(blocks[1].offset == second_sentinel.offset && blocks[1].size == second_sentinel.size);

    std::vector<std::uint8_t> negative_count;
    negative_count.push_back(0xFFU);
    negative_count.push_back(0xFFU);
    negative_count.push_back(0xFFU);
    negative_count.push_back(0xFFU);
    CHECK(uasset_material_shader_maps_decode(0U, negative_count.data(), negative_count.size(), blocks,
                                         2U, &count, &consumed,
                                         &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(count == kSentinelValue && consumed == kSentinelValue);
}

} // namespace

int main() {
    test_property_ids_count_bounds();
    test_metadata_array_count_bounds();
    test_named_format_count_bounds();
    test_field_path_count_bounds();
    test_shader_map_count_bounds();
    return GFailures != 0 ? 1 : 0;
}
