// SPDX-License-Identifier: MPL-2.0

#include "property/tagged_stream_writer.h"

#include <limits>

namespace libuasset {

namespace {

constexpr const char* GSection = "property-stream";
constexpr std::size_t GStepCountReserve = 4U;

Error stream_error(ErrorCategory category, const char* message) {
    return make_error(category, message, GSection);
}

std::uint64_t entry_end(const TaggedPropertyTag& tag) noexcept {
    return tag.has_value_bytes ? tag.value_offset + tag.value_size : tag.tag_offset + tag.tag_size;
}

Status validate_source_stream(const TaggedPropertyStream& stream) {
    if (stream.properties.empty() || !stream.properties.back().terminator) {
        return std::unexpected(
            stream_error(ErrorCategory::malformed_property, "Stream has no None terminator"));
    }
    const std::size_t count = stream.properties.size() - 1U;
    if (count > GMaximumTaggedStreamEntries) {
        return std::unexpected(
            stream_error(ErrorCategory::invalid_argument, "Tagged stream has too many entries"));
    }
    if (stream.raw.empty()) {
        return std::unexpected(
            stream_error(ErrorCategory::malformed_property, "Stream has no raw bytes"));
    }
    for (const TaggedPropertyTag& tag : stream.properties) {
        if (tag.terminator) {
            if (tag.tag_offset > stream.raw.size() ||
                tag.tag_size > stream.raw.size() - tag.tag_offset) {
                return std::unexpected(
                    stream_error(ErrorCategory::malformed_property, "Terminator lies outside raw"));
            }
            continue;
        }
        if (tag.tag_offset > stream.raw.size() ||
            tag.tag_size > stream.raw.size() - tag.tag_offset ||
            (tag.has_value_bytes && (tag.value_offset != tag.tag_offset + tag.tag_size ||
                                     tag.value_offset > stream.raw.size() ||
                                     tag.value_size > stream.raw.size() - tag.value_offset)) ||
            entry_end(tag) > stream.raw.size()) {
            return std::unexpected(
                stream_error(ErrorCategory::malformed_property, "Property entry lies outside raw"));
        }
    }
    return {};
}

Status append_checked(std::vector<std::uint8_t>& out, std::span<const std::uint8_t> bytes,
                      std::uint64_t& total) {
    if (total > std::numeric_limits<std::uint64_t>::max() - bytes.size() ||
        total + bytes.size() >
            static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()) ||
        out.max_size() - out.size() < bytes.size()) {
        return std::unexpected(
            stream_error(ErrorCategory::invalid_argument, "Reconstructed stream length overflows"));
    }
    out.insert(out.end(), bytes.begin(), bytes.end());
    total += bytes.size();
    return {};
}

std::span<const std::uint8_t> source_range(const TaggedPropertyStream& stream,
                                           const std::vector<TaggedPropertyTag>& tags,
                                           std::size_t first, std::size_t end) {
    if (first == end) {
        return {};
    }
    const std::uint64_t start = tags[first].tag_offset;
    const std::uint64_t finish = entry_end(tags[end - 1U]);
    return std::span<const std::uint8_t>(stream.raw.data() + start,
                                         static_cast<std::size_t>(finish - start));
}

} // namespace

Status rebuild_tagged_property_stream(const TaggedPropertyStream& stream,
                                      std::span<const PropertyStreamStep> steps,
                                      std::vector<std::uint8_t>& out) {
    const Status valid = validate_source_stream(stream);
    if (!valid) {
        return valid;
    }
    const std::size_t count = stream.properties.size() - 1U;
    if (steps.size() > GMaximumTaggedStreamEntries * 2U &&
        steps.size() > count + GMaximumTaggedStreamEntries) {
        return std::unexpected(
            stream_error(ErrorCategory::invalid_argument, "Too many stream reconstruction steps"));
    }
    const TaggedPropertyTag& terminator = stream.properties.back();
    const std::uint64_t prefix_end = stream.properties.front().tag_offset;
    if (prefix_end > stream.raw.size()) {
        return std::unexpected(
            stream_error(ErrorCategory::malformed_property, "Root prefix lies outside raw"));
    }
    const std::uint64_t terminator_end = terminator.tag_offset + terminator.tag_size;
    if (terminator_end > stream.raw.size()) {
        return std::unexpected(
            stream_error(ErrorCategory::malformed_property, "Terminator lies outside raw"));
    }
    const std::span<const std::uint8_t> prefix(stream.raw.data(),
                                               static_cast<std::size_t>(prefix_end));
    const std::span<const std::uint8_t> terminator_bytes(
        stream.raw.data() + terminator.tag_offset, static_cast<std::size_t>(terminator.tag_size));
    const std::span<const std::uint8_t> suffix(stream.raw.data() + terminator_end,
                                               stream.raw.size() -
                                                   static_cast<std::size_t>(terminator_end));

    std::vector<std::uint8_t> result;
    std::uint64_t total = 0U;
    Status status = append_checked(result, prefix, total);
    if (!status) {
        return status;
    }
    std::size_t next = 0U;
    for (const PropertyStreamStep& step : steps) {
        if (step.kind == StreamEditKind::insert) {
            if (step.first_ordinal != step.end_ordinal || step.first_ordinal != next ||
                next > count) {
                return std::unexpected(stream_error(ErrorCategory::invalid_argument,
                                                    "Insert step must address the next ordinal"));
            }
            status = append_checked(result, step.bytes, total);
            if (!status) {
                return status;
            }
            continue;
        }
        if (step.first_ordinal != next || step.end_ordinal < step.first_ordinal ||
            step.end_ordinal > count) {
            return std::unexpected(
                stream_error(ErrorCategory::invalid_argument,
                             "Step does not cover the next source ordinal range"));
        }
        if (step.kind == StreamEditKind::copy_source) {
            if (step.end_ordinal == step.first_ordinal) {
                return std::unexpected(stream_error(ErrorCategory::invalid_argument,
                                                    "Copy step must cover at least one entry"));
            }
            const std::span<const std::uint8_t> slice =
                source_range(stream, stream.properties, step.first_ordinal, step.end_ordinal);
            status = append_checked(result, slice, total);
            if (!status) {
                return status;
            }
        } else if (step.kind == StreamEditKind::replace) {
            if (step.end_ordinal == step.first_ordinal) {
                return std::unexpected(stream_error(ErrorCategory::invalid_argument,
                                                    "Replace step must cover at least one entry"));
            }
            status = append_checked(result, step.bytes, total);
            if (!status) {
                return status;
            }
        } else if (step.kind == StreamEditKind::skip) {
            if (step.end_ordinal == step.first_ordinal) {
                return std::unexpected(stream_error(ErrorCategory::invalid_argument,
                                                    "Skip step must cover at least one entry"));
            }
        } else {
            return std::unexpected(
                stream_error(ErrorCategory::invalid_argument, "Unknown stream edit step kind"));
        }
        next = step.end_ordinal;
    }
    if (next != count) {
        return std::unexpected(stream_error(ErrorCategory::invalid_argument,
                                            "Steps did not cover every source property entry"));
    }
    status = append_checked(result, terminator_bytes, total);
    if (!status) {
        return status;
    }
    status = append_checked(result, suffix, total);
    if (!status) {
        return status;
    }
    out.insert(out.end(), result.begin(), result.end());
    return {};
}

namespace {

Status require_context(const PropertyTagEncodingContext& context) {
    if (context.package == nullptr) {
        return std::unexpected(
            stream_error(ErrorCategory::invalid_argument, "Stream editing requires a package"));
    }
    return {};
}

Status require_stream_generation(const TaggedPropertyStream& stream, const Package& package) {
    if (stream.byte_swapped != package.byte_swapped) {
        return std::unexpected(stream_error(ErrorCategory::invalid_argument,
                                            "Stream byte order disagrees with package"));
    }
    const bool modern = select_tag_generation(package.summary.versions);
    for (const TaggedPropertyTag& tag : stream.properties) {
        if (tag.terminator) {
            continue;
        }
        if (tag.modern != modern) {
            return std::unexpected(stream_error(ErrorCategory::invalid_argument,
                                                "Stream tag generation disagrees with versions"));
        }
    }
    return {};
}

} // namespace

ValueResult<std::vector<std::uint8_t>>
replace_tagged_property_entry(const TaggedPropertyStream& stream, std::size_t ordinal,
                              const PropertyTagDescriptor& descriptor,
                              std::span<const std::uint8_t> value,
                              const PropertyTagEncodingContext& context) {
    const Status context_status = require_context(context);
    if (!context_status) {
        return std::unexpected(context_status.error());
    }
    const Status generation = require_stream_generation(stream, *context.package);
    if (!generation) {
        return std::unexpected(generation.error());
    }
    const Status valid = validate_source_stream(stream);
    if (!valid) {
        return std::unexpected(valid.error());
    }
    const std::size_t count = stream.properties.size() - 1U;
    if (ordinal >= count) {
        return std::unexpected(
            stream_error(ErrorCategory::invalid_argument, "Replacement ordinal is out of range"));
    }
    const Status value_status = validate_tagged_entry_value(*context.package, descriptor, value);
    if (!value_status) {
        return std::unexpected(value_status.error());
    }
    std::vector<std::uint8_t> entry;
    const ValueResult<PropertyTagLayout> encoded =
        encode_property_entry(descriptor, value, context, entry);
    if (!encoded) {
        return std::unexpected(encoded.error());
    }
    std::vector<PropertyStreamStep> steps;
    steps.reserve(GStepCountReserve);
    if (ordinal > 0U) {
        steps.push_back(PropertyStreamStep{StreamEditKind::copy_source, 0U, ordinal, {}});
    }
    steps.push_back(PropertyStreamStep{StreamEditKind::replace, ordinal, ordinal + 1U, entry});
    if (ordinal + 1U < count) {
        steps.push_back(PropertyStreamStep{StreamEditKind::copy_source, ordinal + 1U, count, {}});
    }
    std::vector<std::uint8_t> result;
    const Status rebuilt = rebuild_tagged_property_stream(stream, steps, result);
    if (!rebuilt) {
        return std::unexpected(rebuilt.error());
    }
    return result;
}

ValueResult<std::vector<std::uint8_t>>
insert_tagged_property_entry(const TaggedPropertyStream& stream, std::size_t ordinal,
                             const PropertyTagDescriptor& descriptor,
                             std::span<const std::uint8_t> value,
                             const PropertyTagEncodingContext& context) {
    const Status context_status = require_context(context);
    if (!context_status) {
        return std::unexpected(context_status.error());
    }
    Status generation = require_stream_generation(stream, *context.package);
    if (!generation) {
        return std::unexpected(generation.error());
    }
    const Status valid = validate_source_stream(stream);
    if (!valid) {
        return std::unexpected(valid.error());
    }
    const std::size_t count = stream.properties.size() - 1U;
    if (ordinal > count) {
        return std::unexpected(
            stream_error(ErrorCategory::invalid_argument, "Insertion ordinal is out of range"));
    }
    const Status value_status = validate_tagged_entry_value(*context.package, descriptor, value);
    if (!value_status) {
        return std::unexpected(value_status.error());
    }
    std::vector<std::uint8_t> entry;
    const ValueResult<PropertyTagLayout> encoded =
        encode_property_entry(descriptor, value, context, entry);
    if (!encoded) {
        return std::unexpected(encoded.error());
    }
    std::vector<PropertyStreamStep> steps;
    steps.reserve(GStepCountReserve);
    if (ordinal > 0U) {
        steps.push_back(PropertyStreamStep{StreamEditKind::copy_source, 0U, ordinal, {}});
    }
    steps.push_back(PropertyStreamStep{StreamEditKind::insert, ordinal, ordinal, entry});
    if (ordinal < count) {
        steps.push_back(PropertyStreamStep{StreamEditKind::copy_source, ordinal, count, {}});
    }
    std::vector<std::uint8_t> result;
    const Status rebuilt = rebuild_tagged_property_stream(stream, steps, result);
    if (!rebuilt) {
        return std::unexpected(rebuilt.error());
    }
    return result;
}

ValueResult<std::vector<std::uint8_t>>
remove_tagged_property_entry(const TaggedPropertyStream& stream, std::size_t ordinal) {
    const Status valid = validate_source_stream(stream);
    if (!valid) {
        return std::unexpected(valid.error());
    }
    const std::size_t count = stream.properties.size() - 1U;
    if (ordinal >= count) {
        return std::unexpected(
            stream_error(ErrorCategory::invalid_argument, "Removal ordinal is out of range"));
    }
    std::vector<PropertyStreamStep> steps;
    steps.reserve(GStepCountReserve);
    if (ordinal > 0U) {
        steps.push_back(PropertyStreamStep{StreamEditKind::copy_source, 0U, ordinal, {}});
    }
    steps.push_back(PropertyStreamStep{StreamEditKind::skip, ordinal, ordinal + 1U, {}});
    if (ordinal + 1U < count) {
        steps.push_back(PropertyStreamStep{StreamEditKind::copy_source, ordinal + 1U, count, {}});
    }
    std::vector<std::uint8_t> result;
    const Status rebuilt = rebuild_tagged_property_stream(stream, steps, result);
    if (!rebuilt) {
        return std::unexpected(rebuilt.error());
    }
    return result;
}

} // namespace libuasset
