#include <libuasset/advanced/objects/object_payload.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/tagged_stream_constants.h"

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "object-payload-write";
constexpr std::uint32_t GAllowedRuleFlags =
    UASSET_REFLECTED_RULE_TRANSIENT | UASSET_REFLECTED_RULE_OMIT_IF_EQUAL | UASSET_REFLECTED_RULE_SKIP_IF_EQUAL;

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

bool is_bool_byte(std::uint8_t value) noexcept {
    return value <= 1U;
}

bool all_zero_words(const std::uint32_t words[4]) noexcept {
    return words[0] == 0U && words[1] == 0U && words[2] == 0U && words[3] == 0U;
}

bool bytes_equal(const std::uint8_t* left, std::size_t left_size, const std::uint8_t* right,
                 std::size_t right_size) noexcept {
    if (left_size != right_size) {
        return false;
    }
    if (left_size == 0U) {
        return true;
    }
    if (left == nullptr || right == nullptr) {
        return false;
    }
    return std::memcmp(left, right, left_size) == 0;
}

bool checked_add(std::size_t left, std::size_t right, std::size_t& out) noexcept {
    if (right > std::numeric_limits<std::size_t>::max() - left) {
        return false;
    }
    out = left + right;
    return true;
}

bool valid_rule_flags(std::uint32_t flags) noexcept {
    if ((flags & ~GAllowedRuleFlags) != 0U) {
        return false;
    }
    if ((flags & UASSET_REFLECTED_RULE_TRANSIENT) != 0U &&
        (flags & (UASSET_REFLECTED_RULE_OMIT_IF_EQUAL | UASSET_REFLECTED_RULE_SKIP_IF_EQUAL)) != 0U) {
        return false;
    }
    if ((flags & UASSET_REFLECTED_RULE_OMIT_IF_EQUAL) != 0U &&
        (flags & UASSET_REFLECTED_RULE_SKIP_IF_EQUAL) != 0U) {
        return false;
    }
    return true;
}

} // namespace

uasset_status uasset_package_encode_object_payload(const uasset_package* package,
                                           const uasset_object_payload_compose_desc* desc,
                                           std::uint8_t** out_data, std::size_t* out_size,
                                           uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, compose descriptor and outputs are required");
            }
            if (desc->struct_size != sizeof(uasset_object_payload_compose_desc)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid object payload compose descriptor size");
            }
            if (desc->has_script > 2U || !is_bool_byte(desc->include_marker) ||
                !is_bool_byte(desc->has_lazy_guid) || desc->reserved != 0U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Invalid object payload compose script source or flags");
            }
            if ((desc->prefix_size > 0U && desc->prefix == nullptr) ||
                (desc->tail_size > 0U && desc->tail == nullptr)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Opaque prefix or tail bytes are missing");
            }
            if (desc->has_script == 1U && desc->stream == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "A script descriptor is required when has_script is 1");
            }
            if (desc->has_script != 1U && desc->stream != nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "A script descriptor is only valid when has_script is 1");
            }
            if (desc->has_script == 2U &&
                (desc->preencoded_script == nullptr || desc->preencoded_script_size == 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Preencoded script bytes are required when has_script is 2");
            }
            if (desc->has_script != 2U &&
                (desc->preencoded_script != nullptr || desc->preencoded_script_size != 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Preencoded script bytes are only valid when has_script is 2");
            }
            if (desc->has_lazy_guid != 0U) {
                if (desc->include_marker == 0U) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "A lazy GUID requires the lazy marker");
                }
                if (all_zero_words(desc->lazy_guid_words)) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "A present lazy GUID must be nonzero");
                }
            } else if (!all_zero_words(desc->lazy_guid_words)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Lazy GUID words must be zero when has_lazy_guid is zero");
            }
            if (desc->include_marker != 0U && desc->has_script == 0U && desc->prefix_size != 0U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "An exact UClass marker frame must start at payload byte zero");
            }

            std::uint8_t* allocated_script = nullptr;
            std::size_t script_size = 0U;
            const std::uint8_t* script_bytes = nullptr;
            if (desc->has_script == 1U) {
                const uasset_status encoded = uasset_package_encode_property_stream(
                    package, desc->stream, &allocated_script, &script_size, error);
                if (encoded != UASSET_OK) {
                    return encoded;
                }
                script_bytes = allocated_script;
            } else if (desc->has_script == 2U) {
                script_bytes = desc->preencoded_script;
                script_size = desc->preencoded_script_size;
            }
            const std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> script_owner(
                allocated_script, uasset_buffer_release);
            if (desc->has_script != 0U && script_size == 0U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Encoded property stream is empty");
            }
            const std::size_t marker_size =
                desc->include_marker == 0U ? 0U : (desc->has_lazy_guid != 0U ? 20U : 4U);
            std::size_t total = 0U;
            if (!checked_add(desc->prefix_size, script_size, total) ||
                !checked_add(total, marker_size, total) ||
                !checked_add(total, desc->tail_size, total)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Composed object payload size overflows");
            }
            std::vector<std::uint8_t> payload;
            payload.reserve(total);
            if (desc->prefix_size > 0U) {
                payload.insert(payload.end(), desc->prefix, desc->prefix + desc->prefix_size);
            }
            if (script_size > 0U) {
                payload.insert(payload.end(), script_bytes, script_bytes + script_size);
            }
            if (desc->include_marker != 0U) {
                const bool swapped = package->package.byte_swapped;
                for (std::uint32_t byte = 0U; byte < 4U; ++byte) {
                    const std::uint32_t shift = (swapped ? 3U - byte : byte) * 8U;
                    payload.push_back(
                        static_cast<std::uint8_t>((desc->has_lazy_guid != 0U ? 1U : 0U) >> shift));
                }
                if (desc->has_lazy_guid != 0U) {
                    for (std::size_t word = 0U; word < 4U; ++word) {
                        for (std::uint32_t byte = 0U; byte < 4U; ++byte) {
                            const std::uint32_t shift = (swapped ? 3U - byte : byte) * 8U;
                            payload.push_back(
                                static_cast<std::uint8_t>(desc->lazy_guid_words[word] >> shift));
                        }
                    }
                }
            }
            if (desc->tail_size > 0U) {
                payload.insert(payload.end(), desc->tail, desc->tail + desc->tail_size);
            }
            std::uint8_t* output = static_cast<std::uint8_t*>(std::malloc(payload.size()));
            if (output == nullptr) {
                return fail(error, UASSET_ERROR_INTERNAL, "Object payload allocation failed");
            }
            std::memcpy(output, payload.data(), payload.size());
            *out_data = output;
            *out_size = payload.size();
            return UASSET_OK;
        },
        GSection, "Unexpected object payload compose failure");
}

uasset_status uasset_package_encode_reflected_property_stream(const uasset_package* package,
                                                      const uasset_property_stream_desc* desc,
                                                      const uasset_reflected_property_rule* rules,
                                                      std::size_t rule_count,
                                                      std::uint8_t** out_data,
                                                      std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, property stream descriptor and outputs are required");
            }
            if (rules == nullptr && rule_count != 0U) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Missing reflected property filtering rules");
            }
            if (rules != nullptr && rule_count != desc->entry_count) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Reflected property rules must align with stream entries");
            }
            if (rules == nullptr) {
                return uasset_package_encode_property_stream(package, desc, out_data, out_size, error);
            }
            if (desc->entry_count > 0U && desc->entries == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing stream entries");
            }
            for (std::size_t index = 0U; index < rule_count; ++index) {
                const uasset_reflected_property_rule& rule = rules[index];
                if (!valid_rule_flags(rule.flags)) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Invalid reflected property rule flags");
                }
                if (rule.default_value_size > 0U && rule.default_value == nullptr) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Missing default value bytes for a reflected property rule");
                }
            }
            std::vector<uasset_property_tag_desc> tag_copies;
            tag_copies.reserve(desc->entry_count);
            std::vector<uasset_property_stream_entry> kept;
            kept.reserve(desc->entry_count);
            for (std::size_t index = 0U; index < desc->entry_count; ++index) {
                const uasset_property_stream_entry& entry = desc->entries[index];
                const uasset_reflected_property_rule& rule = rules[index];
                if ((rule.flags & UASSET_REFLECTED_RULE_TRANSIENT) != 0U) {
                    continue;
                }
                const bool equal = bytes_equal(entry.value, entry.value_size, rule.default_value,
                                               rule.default_value_size);
                if (equal && (rule.flags & UASSET_REFLECTED_RULE_OMIT_IF_EQUAL) != 0U) {
                    continue;
                }
                if (equal && (rule.flags & UASSET_REFLECTED_RULE_SKIP_IF_EQUAL) != 0U) {
                    if (entry.tag == nullptr) {
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing stream entry tag");
                    }
                    uasset_property_tag_desc copy = *entry.tag;
                    copy.skipped_serialize = 1U;
                    copy.bool_true = 0U;
                    copy.binary_or_native_serialize = 0U;
                    if (copy.flags != 0U) {
                        copy.flags =
                            static_cast<std::uint8_t>((copy.flags & ~libuasset::GTagFlagBoolTrue) |
                                                      libuasset::GTagFlagSkippedSerialize);
                    }
                    tag_copies.push_back(copy);
                    kept.push_back(uasset_property_stream_entry{&tag_copies.back(), nullptr, 0U});
                    continue;
                }
                kept.push_back(entry);
            }
            uasset_property_stream_desc filtered = *desc;
            filtered.entries = kept.empty() ? nullptr : kept.data();
            filtered.entry_count = kept.size();
            return uasset_package_encode_property_stream(package, &filtered, out_data, out_size, error);
        },
        GSection, "Unexpected reflected property stream encode failure");
}
