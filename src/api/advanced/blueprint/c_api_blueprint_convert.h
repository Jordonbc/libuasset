#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_decode.h"
#include "format/binary_types.h"
#include <libuasset/advanced/blueprint/blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>

namespace libuasset::c_api_blueprint_detail {

/** Stores FGuid words in little-endian bytes per word. */
inline void store_guid_bytes(const Guid& guid, std::uint8_t out[16]) {
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0; word < 4U; ++word) {
        for (std::size_t byte = 0; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>((words[word] >> (8U * byte)) & 0xFFU);
        }
    }
}

/** Reads FGuid words from little-endian bytes per word. */
inline Guid load_guid_bytes(const std::uint8_t in[16]) {
    Guid guid{};
    std::uint32_t* words[4] = {&guid.a, &guid.b, &guid.c, &guid.d};
    for (std::size_t index = 0; index < 4U; ++index) {
        std::uint32_t value = 0U;
        for (std::size_t byte = 0; byte < 4U; ++byte) {
            value |= static_cast<std::uint32_t>(in[index * 4U + byte]) << (8U * byte);
        }
        *words[index] = value;
    }
    return guid;
}

/** Allocates a public lu_string copy of a std::string. */
inline lu_status copy_string(const std::string& source, lu_string* target, lu_error* error) {
    return c_api_detail::make_lu_string(source, target, error);
}

/** Releases an owned public string unless ownership was transferred. */
class LuStringReleaseGuard {
  public:
    explicit LuStringReleaseGuard(lu_string& value) noexcept : value_(value) {}
    LuStringReleaseGuard(const LuStringReleaseGuard&) = delete;
    LuStringReleaseGuard& operator=(const LuStringReleaseGuard&) = delete;

    /** Releases the guarded string when still armed. */
    ~LuStringReleaseGuard() {
        if (armed_) {
            lu_string_release(&value_);
        }
    }

    /** Relinquishes ownership without releasing the guarded string. */
    void dismiss() noexcept {
        armed_ = false;
    }

  private:
    lu_string& value_;
    bool armed_ = true;
};

/** Releases a partially populated public pin type unless dismissed. */
class PinTypeReleaseGuard {
  public:
    explicit PinTypeReleaseGuard(lu_blueprint_pin_type& value) noexcept : value_(value) {}
    PinTypeReleaseGuard(const PinTypeReleaseGuard&) = delete;
    PinTypeReleaseGuard& operator=(const PinTypeReleaseGuard&) = delete;

    /** Releases the guarded pin type when still armed. */
    ~PinTypeReleaseGuard() {
        if (armed_) {
            lu_blueprint_pin_type_release(&value_);
        }
    }

    /** Relinquishes ownership without releasing the guarded pin type. */
    void dismiss() noexcept {
        armed_ = false;
    }

  private:
    lu_blueprint_pin_type& value_;
    bool armed_ = true;
};

/** Releases a partially populated public pin unless dismissed. */
class PinReleaseGuard {
  public:
    explicit PinReleaseGuard(lu_blueprint_pin& value) noexcept : value_(value) {}
    PinReleaseGuard(const PinReleaseGuard&) = delete;
    PinReleaseGuard& operator=(const PinReleaseGuard&) = delete;

    /** Releases the guarded pin when still armed. */
    ~PinReleaseGuard() {
        if (armed_) {
            lu_blueprint_pin_release(&value_);
        }
    }

    /** Relinquishes ownership without releasing the guarded pin. */
    void dismiss() noexcept {
        armed_ = false;
    }

  private:
    lu_blueprint_pin& value_;
    bool armed_ = true;
};

/** Releases a decoded Blueprint graph handle. */
struct GraphDeleter {
    void operator()(lu_blueprint_graph* value) const noexcept {
        lu_blueprint_graph_release(value);
    }
};

/** Releases an owned Blueprint pin list. */
struct PinListDeleter {
    void operator()(lu_blueprint_pin_list* value) const noexcept {
        lu_blueprint_pin_list_release(value);
    }
};

/** Releases a decoded Blueprint object handle. */
struct ObjectDeleter {
    void operator()(lu_blueprint_object* value) const noexcept {
        lu_blueprint_object_release(value);
    }
};

/** Releases a decoded Blueprint variable handle. */
struct VariableDeleter {
    void operator()(lu_blueprint_variable* value) const noexcept {
        lu_blueprint_variable_release(value);
    }
};

/** Releases a partially populated GUID map entry. */
class GuidEntryGuard {
  public:
    explicit GuidEntryGuard(lu_blueprint_guid_entry& value) noexcept : value_(value) {}
    GuidEntryGuard(const GuidEntryGuard&) = delete;
    GuidEntryGuard& operator=(const GuidEntryGuard&) = delete;

    /** Releases the wrapped entry. */
    ~GuidEntryGuard() {
        lu_blueprint_guid_entry_release(&value_);
    }

  private:
    lu_blueprint_guid_entry& value_;
};

/** Releases a partially populated reflected tag record. */
class TagInfoGuard {
  public:
    explicit TagInfoGuard(lu_blueprint_tag_info& value) noexcept : value_(value) {}
    TagInfoGuard(const TagInfoGuard&) = delete;
    TagInfoGuard& operator=(const TagInfoGuard&) = delete;

    /** Releases the wrapped tag record. */
    ~TagInfoGuard() {
        lu_blueprint_tag_info_release(&value_);
    }

  private:
    lu_blueprint_tag_info& value_;
};

/** Allocates strings in a public pin type and copies scalars. */
inline lu_status fill_pin_type(const DecodedBlueprintPinType& source, lu_blueprint_pin_type& target,
                               lu_error* error) {
    target = {};
    PinTypeReleaseGuard guard(target);
    const std::string* const strings[6] = {&source.pin_category,
                                           &source.pin_category_normalized,
                                           &source.pin_sub_category,
                                           &source.terminal.category,
                                           &source.terminal.category_normalized,
                                           &source.terminal.sub_category};
    lu_string* const outputs[6] = {&target.pin_category,
                                   &target.pin_category_normalized,
                                   &target.pin_sub_category,
                                   &target.terminal_category,
                                   &target.terminal_category_normalized,
                                   &target.terminal_sub_category};
    for (std::size_t index = 0; index < 6U; ++index) {
        const lu_status status = copy_string(*strings[index], outputs[index], error);
        if (status != LU_OK) {
            return status;
        }
    }
    target.pin_sub_category_object = source.pin_sub_category_object;
    target.has_pin_sub_category_object = source.has_pin_sub_category_object ? 1U : 0U;
    target.container_type = source.container_type;
    target.has_terminal_type = source.has_terminal_type ? 1U : 0U;
    target.pin_category_is_fname = source.pin_category_is_fname ? 1U : 0U;
    target.terminal_sub_category_object = source.terminal.sub_category_object;
    target.has_terminal_sub_category_object = source.terminal.has_sub_category_object ? 1U : 0U;
    target.terminal_is_const = source.terminal.is_const ? 1U : 0U;
    target.terminal_is_weak_pointer = source.terminal.is_weak_pointer ? 1U : 0U;
    target.terminal_is_uobject_wrapper = source.terminal.is_uobject_wrapper ? 1U : 0U;
    target.pin_is_reference = source.is_reference ? 1U : 0U;
    target.pin_is_weak_pointer = source.is_weak_pointer ? 1U : 0U;
    target.pin_is_const = source.is_const ? 1U : 0U;
    target.pin_is_uobject_wrapper = source.is_uobject_wrapper ? 1U : 0U;
    target.pin_is_single_precision = source.is_single_precision ? 1U : 0U;
    target.has_member_reference = source.has_member_reference ? 1U : 0U;
    target.member_parent_ref = source.member_parent_ref;
    target.member_name.index = source.member_name.index;
    target.member_name.number = source.member_name.number;
    store_guid_bytes(source.member_guid, target.member_guid);
    target.struct_size = static_cast<std::uint32_t>(sizeof(target));
    guard.dismiss();
    return LU_OK;
}

/** Reports an error with the blueprint section. */
inline lu_status fail(lu_error* error, lu_status code, const char* message) noexcept {
    return c_api_detail::tagged_error(error, code, message, "blueprint");
}

} // namespace libuasset::c_api_blueprint_detail
