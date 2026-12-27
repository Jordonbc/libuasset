// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_registry.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/base64.h"
#include "format/binary_types.h"

namespace {

using Bytes = std::vector<std::uint8_t>;

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint8_t GCanary = 0x5AU;
constexpr std::size_t GWordBytes = 4U;
constexpr std::int32_t GKnownVersion = 273;
const char* const GClassActor = "/Script/Engine.Actor";
const char* const GClassOther = "/Script/Engine.OtherActor";

struct TagSpec {
    const char* key;
    const char* value;
};

/** Appends one little-endian 32-bit word to a raw byte vector. */
void append_uint32_le(Bytes& bytes, std::uint32_t value) {
    constexpr std::uint32_t GBitsPerByte = 8U;
    constexpr std::uint32_t GByteMask = 0xFFU;
    for (std::uint32_t index = 0U; index < GWordBytes; ++index) {
        bytes.push_back(static_cast<std::uint8_t>((value >> (GBitsPerByte * index)) & GByteMask));
    }
}

/** Encodes one ActorMetaData Base64 wrapper with little-endian version entries. */
std::string encode_metadata(const std::vector<libuasset::Guid>& keys,
                            const std::vector<std::int32_t>& versions, const Bytes& descriptor) {
    Bytes raw;
    append_uint32_le(raw, static_cast<std::uint32_t>(keys.size()));
    for (std::size_t index = 0U; index < keys.size(); ++index) {
        append_uint32_le(raw, keys[index].a);
        append_uint32_le(raw, keys[index].b);
        append_uint32_le(raw, keys[index].c);
        append_uint32_le(raw, keys[index].d);
        append_uint32_le(raw, static_cast<std::uint32_t>(versions[index]));
    }
    raw.insert(raw.end(), descriptor.begin(), descriptor.end());
    return libuasset::encode_base64(raw);
}

bool set_fstring(libuasset::FString& out, const char* text) {
    libuasset::ValueResult<libuasset::FString> parsed = libuasset::FString::from_ascii(text);
    if (!parsed) {
        return false;
    }
    out = std::move(*parsed);
    return true;
}

/** Appends one synthetic in-memory package-local registry object. */
void add_object(uasset_package& package, std::initializer_list<TagSpec> tags) {
    libuasset::RegistryObjectEntry entry;
    entry.tags.resize(tags.size());
    std::size_t index = 0U;
    for (const TagSpec& tag : tags) {
        CHECK(set_fstring(entry.tags[index].key, tag.key));
        CHECK(set_fstring(entry.tags[index].value, tag.value));
        ++index;
    }
    package.package.asset_registry.present = true;
    package.package.asset_registry.objects.push_back(std::move(entry));
}

std::string take_string(uasset_string& text) {
    if (text.data == nullptr) {
        return {};
    }
    std::string result(text.data, text.length);
    uasset_string_release(&text);
    return result;
}

void check_error_fields(const uasset_error& error, uasset_status expected, const char* section,
                        const char* expected_substring) {
    CHECK(error.struct_size == sizeof(error));
    CHECK(error.code == expected && error.severity == UASSET_SEVERITY_ERROR);
    CHECK(std::strcmp(error.section, section) == 0);
    CHECK(std::strstr(error.message, expected_substring) != nullptr);
    CHECK(error.category[0] != '\0' && error.no_output == 1U);
}

void test_discovery(bool swapped) {
    uasset_package package{};
    package.package.byte_swapped = swapped;
    package.package.summary.byte_swapped = swapped;
    const libuasset::Guid known_key{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU, 0x0DEAC7D6U};
    const std::string metadata_one =
        encode_metadata({known_key}, {GKnownVersion}, {0xAAU, 0xBBU, 0xCCU});
    const std::string metadata_two = encode_metadata({}, {}, {0x11U});

    add_object(package, {{"OtherTag", "Value"}});
    add_object(package, {{"ActorMetaDataClass", "/Script/Engine.PartialClass"}});
    add_object(package,
               {{"ActorMetaDataClass", GClassActor}, {"ActorMetaData", metadata_one.c_str()}});
    add_object(package,
               {{"ActorMetaDataClass", GClassOther}, {"ActorMetaData", metadata_two.c_str()}});
    add_object(package, {{"ActorMetaDataClass", GClassActor}, {"ActorMetaData", "not-base64!"}});
    add_object(package, {{"ActorMetaDataClass", GClassActor},
                         {"ActorMetaData", metadata_one.c_str()},
                         {"ActorMetaData", metadata_two.c_str()}});
    add_object(package, {{"ActorMetaData", metadata_one.c_str()}});
    add_object(package, {{"ActorMetaDataClass", GClassOther},
                         {"ActorMetaDataClass", GClassActor},
                         {"ActorMetaData", metadata_one.c_str()}});

    uasset_actor_registry_discovery* discovery = nullptr;
    CHECK(uasset_package_discover_actor_registry_metadata(&package, &discovery, nullptr) ==
          UASSET_OK);
    CHECK(discovery != nullptr);
    if (discovery == nullptr) {
        return;
    }
    CHECK(uasset_actor_registry_discovery_match_count(discovery) == 7U);
    CHECK(uasset_actor_registry_discovery_match_count(nullptr) == 0U);
    uasset_actor_registry_discovery_info summary{};
    CHECK(uasset_actor_registry_discovery_get_info(discovery, &summary, nullptr) == UASSET_OK);
    CHECK(summary.struct_size == sizeof(summary) && summary.registry_object_count == 8U &&
          summary.ignored_object_count == 1U && summary.match_count == 7U &&
          summary.valid_match_count == 2U && summary.error_count == 5U);

    struct Expected {
        std::uint32_t object_index;
        uasset_status status;
        std::uint8_t has_class_tag;
        std::uint8_t has_metadata_tag;
        std::uint8_t has_class_path;
        std::uint8_t has_metadata;
        const char* class_path;
    };
    const Expected expected[] = {
        {1U, UASSET_ERROR_MALFORMED_STRUCTURE, 1U, 0U, 1U, 0U, "/Script/Engine.PartialClass"},
        {2U, UASSET_OK, 1U, 1U, 1U, 1U, GClassActor},
        {3U, UASSET_OK, 1U, 1U, 1U, 1U, GClassOther},
        {4U, UASSET_ERROR_MALFORMED_STRUCTURE, 1U, 1U, 1U, 0U, GClassActor},
        {5U, UASSET_ERROR_MALFORMED_STRUCTURE, 1U, 1U, 1U, 0U, GClassActor},
        {6U, UASSET_ERROR_MALFORMED_STRUCTURE, 0U, 1U, 0U, 0U, ""},
        {7U, UASSET_ERROR_MALFORMED_STRUCTURE, 1U, 1U, 0U, 0U, ""},
    };
    for (std::uint32_t index = 0U; index < summary.match_count; ++index) {
        uasset_actor_registry_match_info info{};
        uasset_string class_path{};
        uasset_actor_metadata* metadata = nullptr;
        uasset_error match_error{};
        std::memset(&match_error, GCanary, sizeof(match_error));
        CHECK(uasset_actor_registry_discovery_get_match(discovery, index, &info, &class_path,
                                                        &metadata, &match_error,
                                                        nullptr) == UASSET_OK);
        const Expected& row = expected[index];
        CHECK(info.struct_size == sizeof(info) && info.object_index == row.object_index &&
              info.status == row.status && info.has_class_tag == row.has_class_tag &&
              info.has_metadata_tag == row.has_metadata_tag &&
              info.has_class_path == row.has_class_path && info.has_metadata == row.has_metadata &&
              info.has_error == (row.status != UASSET_OK ? 1U : 0U));
        CHECK(take_string(class_path) == row.class_path);
        if (row.has_metadata != 0U) {
            CHECK(metadata != nullptr && info.has_error == 0U);
            CHECK(match_error.struct_size == sizeof(match_error) && match_error.code == UASSET_OK &&
                  match_error.severity == UASSET_SEVERITY_INFO);
            if (metadata != nullptr) {
                CHECK(uasset_actor_metadata_version_count(metadata) == info.version_count);
                if (row.object_index == 2U) {
                    CHECK(info.version_count == 1U && info.descriptor_size == 3U);
                    uasset_actor_metadata_version version{};
                    CHECK(uasset_actor_metadata_get_version(metadata, 0U, &version, nullptr) ==
                          UASSET_OK);
                    CHECK(version.struct_size == sizeof(version) &&
                          version.key_words[0] == known_key.a &&
                          version.key_words[3] == known_key.d && version.version == GKnownVersion);
                    const uint8_t* descriptor = nullptr;
                    std::size_t descriptor_size = 0U;
                    CHECK(uasset_actor_metadata_get_descriptor(
                              metadata, &descriptor, &descriptor_size, nullptr) == UASSET_OK);
                    CHECK(descriptor != nullptr && descriptor_size == 3U &&
                          descriptor[0] == 0xAAU && descriptor[2] == 0xCCU);
                } else {
                    CHECK(info.version_count == 0U && info.descriptor_size == 1U);
                }
            }
        } else {
            CHECK(metadata == nullptr);
            CHECK(match_error.struct_size == sizeof(match_error) &&
                  match_error.code == row.status && match_error.severity == UASSET_SEVERITY_ERROR &&
                  match_error.section[0] != '\0' && match_error.message[0] != '\0');
            if (row.object_index == 1U || row.object_index == 6U) {
                check_error_fields(match_error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                   "world-partition-registry", "missing");
            } else if (row.object_index == 5U || row.object_index == 7U) {
                check_error_fields(match_error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                   "world-partition-registry", "duplicated");
            } else {
                check_error_fields(match_error, UASSET_ERROR_MALFORMED_STRUCTURE, "base64",
                                   "Base64");
            }
        }
        uasset_string_release(&class_path);
        uasset_actor_metadata_release(metadata);
    }

    /* Optional outputs may be omitted while match errors remain data, not API failures. */
    uasset_actor_registry_match_info only_info{};
    CHECK(uasset_actor_registry_discovery_get_match(discovery, 1U, &only_info, nullptr, nullptr,
                                                    nullptr, nullptr) == UASSET_OK &&
          only_info.status == UASSET_OK && only_info.object_index == 2U);

    /* Existing find-first API remains unchanged and selects the first valid pair. */
    std::uint8_t found = 0U;
    std::uint32_t found_index = 99U;
    uasset_string found_class{};
    uasset_actor_metadata* found_metadata = nullptr;
    CHECK(uasset_package_find_actor_registry_metadata(&package, &found, &found_index, &found_class,
                                                      &found_metadata, nullptr) == UASSET_OK);
    CHECK(found == 1U && found_index == 2U && found_metadata != nullptr &&
          take_string(found_class) == GClassActor);
    uasset_actor_metadata_release(found_metadata);
    uasset_actor_registry_discovery_release(discovery);
}

void test_find_first_preserved_on_error_entry() {
    uasset_package package{};
    const libuasset::Guid known_key{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU, 0x0DEAC7D6U};
    const std::string good = encode_metadata({known_key}, {GKnownVersion}, {0x22U});
    add_object(package, {{"ActorMetaDataClass", GClassActor}, {"ActorMetaData", "not-base64!"}});
    add_object(package, {{"ActorMetaDataClass", GClassOther}, {"ActorMetaData", good.c_str()}});
    std::uint8_t found = 9U;
    std::uint32_t object_index = 77U;
    uasset_string class_path{};
    uasset_actor_metadata* metadata = nullptr;
    CHECK(uasset_package_find_actor_registry_metadata(&package, &found, &object_index, &class_path,
                                                      &metadata,
                                                      nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(found == 9U && object_index == 77U && class_path.data == nullptr && metadata == nullptr);
    uasset_actor_registry_discovery* discovery = nullptr;
    CHECK(uasset_package_discover_actor_registry_metadata(&package, &discovery, nullptr) ==
          UASSET_OK);
    CHECK(discovery != nullptr && uasset_actor_registry_discovery_match_count(discovery) == 2U);
    if (discovery != nullptr) {
        uasset_actor_registry_match_info first{};
        uasset_actor_registry_match_info second{};
        CHECK(uasset_actor_registry_discovery_get_match(discovery, 0U, &first, nullptr, nullptr,
                                                        nullptr, nullptr) == UASSET_OK);
        CHECK(uasset_actor_registry_discovery_get_match(discovery, 1U, &second, nullptr, nullptr,
                                                        nullptr, nullptr) == UASSET_OK);
        CHECK(first.object_index == 0U && first.status == UASSET_ERROR_MALFORMED_STRUCTURE &&
              second.object_index == 1U && second.status == UASSET_OK && second.has_metadata == 1U);
        uasset_actor_registry_discovery_release(discovery);
    }
}

void test_empty_and_errors() {
    uasset_package package{};
    uasset_actor_registry_discovery* discovery = nullptr;
    CHECK(uasset_package_discover_actor_registry_metadata(&package, &discovery, nullptr) ==
          UASSET_OK);
    CHECK(discovery != nullptr);
    if (discovery != nullptr) {
        uasset_actor_registry_discovery_info info{};
        CHECK(uasset_actor_registry_discovery_get_info(discovery, &info, nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.registry_object_count == 0U &&
              info.ignored_object_count == 0U && info.match_count == 0U &&
              info.valid_match_count == 0U && info.error_count == 0U);
        uasset_actor_registry_match_info match{};
        std::memset(&match, GCanary, sizeof(match));
        CHECK(uasset_actor_registry_discovery_get_match(discovery, 0U, &match, nullptr, nullptr,
                                                        nullptr,
                                                        nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_actor_registry_discovery_release(discovery);
    }
    uasset_actor_registry_discovery* sentinel =
        reinterpret_cast<uasset_actor_registry_discovery*>(static_cast<std::uintptr_t>(1U));
    CHECK(uasset_package_discover_actor_registry_metadata(nullptr, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          sentinel ==
              reinterpret_cast<uasset_actor_registry_discovery*>(static_cast<std::uintptr_t>(1U)));
    CHECK(uasset_package_discover_actor_registry_metadata(&package, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_actor_registry_discovery_get_info(nullptr, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_actor_registry_discovery_release(nullptr);
}

} // namespace

int main() {
    test_discovery(false);
    test_discovery(true);
    test_find_first_preserved_on_error_entry();
    test_empty_and_errors();
    if (GFailures == 0) {
        std::printf("[PASS] unit.world_partition_registry_discovery\n");
        return 0;
    }
    std::fprintf(stderr, "%d world partition registry check(s) failed\n", GFailures);
    return 1;
}
