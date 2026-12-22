#include "c_api_tagged_internal.h"

#include <limits>
#include <memory>

using namespace libuasset;
using namespace libuasset::c_api_detail;

struct lu_tagged_property_list {
    std::vector<lu_tagged_property_info> entries;
};

ValueResult<ParsedTaggedExport>
libuasset::c_api_detail::parse_tagged_export(const Package& package,
                                             const lu_tagged_stream_range& range) {
    std::span<const uint8_t> payload;
    if (range.class_stream > 1 || !package.get_export_payload(range.export_index, payload) ||
        range.offset > payload.size() || range.length > payload.size() - range.offset) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid tagged stream range or export index"));
    }
    const std::span<const uint8_t> bytes = payload.subspan(static_cast<std::size_t>(range.offset),
                                                           static_cast<std::size_t>(range.length));
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    auto parsed =
        parse_tagged_property_stream(bytes, range.class_stream != 0, versions, package.names,
                                     ParseLimits{}, diagnostics, package.byte_swapped, false);
    if (!parsed)
        return std::unexpected(parsed.error());
    if (parsed->consumed_size != range.length) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Tagged stream length does not end at None"));
    }
    return ParsedTaggedExport{payload, std::move(*parsed)};
}

lu_status libuasset::c_api_detail::tagged_error(lu_error* error, lu_status code,
                                                const char* description,
                                                const char* section) noexcept {
    if (error != nullptr) {
        lu_error_clear(error);
        error->code = code;
        copy_c_string(error->category, sizeof(error->category), lu_status_name(code));
        copy_c_string(error->message, sizeof(error->message), description);
        copy_c_string(error->section, sizeof(error->section), section);
    }
    return code;
}

namespace {
lu_tagged_property_info metadata(const TaggedPropertyTag& tag, uint64_t base) {
    lu_tagged_property_info info{};
    info.struct_size = sizeof(info);
    info.name = {tag.name.index, tag.name.number};
    const NameRef& type = tag.modern ? tag.type_tree.front().name : tag.legacy_type;
    info.root_type = {type.index, type.number};
    info.tag_offset = base + tag.tag_offset;
    info.tag_size = tag.tag_size;
    if (tag.has_value_bytes) {
        info.value_offset = base + tag.value_offset;
        info.value_size = tag.value_size;
    }
    info.declared_size = tag.size;
    info.has_array_index = tag.has_array_index;
    info.array_index = tag.has_array_index ? tag.array_index : 0;
    info.has_value_bytes = tag.has_value_bytes;
    info.modern = tag.modern;
    info.flags = tag.flags;
    info.skipped_serialize = tag.skipped_serialize;
    info.binary_or_native_serialize = tag.has_binary_or_native_serialize;
    info.has_unknown_flags = tag.has_unknown_flags;
    info.bool_true = tag.bool_true;
    return info;
}
} // namespace

lu_status libuasset::c_api_detail::snapshot_tagged_properties(
    const TaggedPropertyStream& stream, std::uint64_t base,
    lu_tagged_property_list** out_list, lu_error* error) {
    const auto& tags = stream.properties;
    // The parser includes a validated None tag at the end.
    if (tags.empty() || tags.size() - 1 > std::numeric_limits<std::uint32_t>::max()) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Invalid number of parsed property tags");
    }
    const std::size_t count = tags.size() - 1;
    auto list = std::make_unique<lu_tagged_property_list>();
    list->entries.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        list->entries.push_back(metadata(tags[index], base));
    }
    *out_list = list.release();
    return LU_OK;
}

lu_status lu_package_read_tagged_properties(lu_package* package,
                                            const lu_tagged_stream_range* range,
                                            lu_tagged_property_list** out_list, lu_error* error) {
    return guard_tagged_operation(error, [&]() -> lu_status {
        if (!package || !range || !out_list)
            return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                "Missing package, range or output");
        const auto parsed = parse_tagged_export(package->package, *range);
        if (!parsed)
            return set_error(error, parsed.error());
        return snapshot_tagged_properties(parsed->stream, range->offset, out_list, error);
    });
}

uint32_t lu_tagged_property_list_count(const lu_tagged_property_list* list) {
    return list ? static_cast<uint32_t>(list->entries.size()) : 0U;
}

lu_status lu_tagged_property_list_get(const lu_tagged_property_list* list, uint32_t ordinal,
                                      lu_tagged_property_info* out, lu_error* error) {
    if (!list || !out || ordinal >= list->entries.size())
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid property index or output");
    if (error)
        lu_error_clear(error);
    *out = list->entries[ordinal];
    return LU_OK;
}

void lu_tagged_property_list_release(lu_tagged_property_list* list) {
    delete list;
}
