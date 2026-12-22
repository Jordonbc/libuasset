#include "libuasset/libuasset_fstring.h"
#include "libuasset/libuasset_object_properties.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <utility>

#include "c_api_tagged_internal.h"
#include "numeric_types.h"
#include "package_writer.h"
#include "versioning.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

struct lu_fstring_value {
    uint32_t form = LU_FSTRING_EMPTY;
    std::vector<uint8_t> ansi;
    std::vector<uint16_t> utf16;
};

namespace {

constexpr const char* kSection = "fstring-property";

lu_status report(lu_error* error, lu_status status, const char* message) noexcept {
    return tagged_error(error, status, message, kSection);
}

ValueResult<FString> read_string(std::span<const uint8_t> wire, bool swapped) {
    BinaryReader reader(wire, swapped);
    auto value = reader.read_fstring(ParseLimits{});
    if (!value)
        return std::unexpected(value.error());
    if (reader.remaining() != 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "FString does not exactly consume the value", kSection,
                                          reader.position()));
    }
    return value;
}

std::unique_ptr<lu_fstring_value> own(const FString& value) {
    auto result = std::make_unique<lu_fstring_value>();
    if (!value.encoded_as_zero_length) {
        if (value.is_wide()) {
            result->form = LU_FSTRING_UTF16;
            result->utf16.assign(value.utf16.begin(), value.utf16.end());
        } else {
            result->form = LU_FSTRING_ANSI;
            result->ansi.resize(value.ansi.size());
            if (!value.ansi.empty())
                std::memcpy(result->ansi.data(), value.ansi.data(), value.ansi.size());
        }
    }
    return result;
}

ValueResult<std::vector<uint8_t>> encode(const lu_fstring_value& value, bool swapped) {
    FString input;
    input.encoded_as_zero_length = value.form == LU_FSTRING_EMPTY;
    if (value.form == LU_FSTRING_UTF16) {
        input.encoding = FString::Encoding::utf16;
        input.utf16.assign(value.utf16.begin(), value.utf16.end());
    } else if (!value.ansi.empty()) {
        input.ansi.assign(reinterpret_cast<const char*>(value.ansi.data()), value.ansi.size());
    }
    BinaryWriter writer(swapped);
    const auto status = writer.write_fstring(input);
    if (!status)
        return std::unexpected(status.error());
    return writer.take_bytes();
}

struct Field {
    std::span<const uint8_t> payload;
    size_t offset;
    size_t size;
    std::span<const uint8_t> wire() const noexcept {
        return payload.subspan(offset, size);
    }
};

/** Known plain leaf framing with no tagged native/override/external payload. */
bool is_standard_leaf(const TaggedPropertyTag& tag) {
    return tag.has_value_bytes && !tag.has_unknown_flags && !tag.has_binary_or_native_serialize &&
           !(tag.has_overridable_information && tag.experimental_overridable_logic) &&
           !(tag.has_external_objects && tag.experimental_external_objects) &&
           (tag.modern ? !tag.type_tree.empty() && tag.type_tree.front().children.empty() &&
                             tag.type_tree.front().name.number == 0
                       : tag.legacy_type.number == 0);
}

/** Restore just the selected export and its override if writer preflight fails. */
class ExportResizeTransaction {
  public:
    ExportResizeTransaction(Package& source, std::size_t index) noexcept
        : package_(source), index_(index), original_entry_(source.exports.entries()[index]),
          original_override_count_(source.export_payload_overrides.size()),
          original_modified_(source.modified) {
        if (index_ < original_override_count_) {
            original_override_ = std::move(package_.export_payload_overrides[index_]);
        }
    }

    ExportResizeTransaction(const ExportResizeTransaction&) = delete;
    ExportResizeTransaction& operator=(const ExportResizeTransaction&) = delete;

    ~ExportResizeTransaction() {
        if (committed_) {
            return;
        }
        package_.exports.entries()[index_] = original_entry_;
        package_.modified = original_modified_;
        if (index_ < original_override_count_) {
            package_.export_payload_overrides[index_] = std::move(original_override_);
        }
        if (package_.export_payload_overrides.size() > original_override_count_) {
            package_.export_payload_overrides.resize(original_override_count_);
        }
    }

    void commit() noexcept {
        committed_ = true;
    }

  private:
    Package& package_;
    std::size_t index_;
    ExportEntry original_entry_;
    std::size_t original_override_count_;
    bool original_modified_;
    std::optional<std::vector<std::uint8_t>> original_override_;
    bool committed_ = false;
};

/** Every sibling value must lack embedded offsets by its known, complete wire layout. */
Status verify_resize_siblings(const TaggedPropertyStream& stream,
                              std::span<const std::uint8_t> script, bool swapped) {
    if (stream.root_control_mask != 0U || stream.root_has_overridden_operation) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Cannot resize an overridden object stream", kSection));
    }
    for (const TaggedPropertyTag& tag : stream.properties) {
        if (tag.terminator) {
            continue;
        }
        if (!is_standard_leaf(tag) || tag.bool_true) {
            return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                              "A tag has unproved resize-safe framing", kSection));
        }
        if (tag.value_offset > script.size() || tag.value_size > script.size() - tag.value_offset) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Tag value exceeds the proved script", kSection));
        }
        if (tag.root_type_name == "StrProperty") {
            const ValueResult<FString> parsed =
                read_string(script.subspan(static_cast<std::size_t>(tag.value_offset),
                                           static_cast<std::size_t>(tag.value_size)),
                            swapped);
            if (!parsed) {
                return std::unexpected(parsed.error());
            }
        } else {
            const NumericType* type = numeric_type(tag.root_type_name);
            if (type == nullptr || type->width != tag.value_size) {
                return std::unexpected(make_error(
                    ErrorCategory::unsupported_operation,
                    "Sibling payload is not a proved fixed numeric field or FString", kSection));
            }
        }
    }
    return {};
}

ValueResult<Field> locate(const Package& package, const lu_tagged_stream_range& range,
                          uint32_t ordinal) {
    const auto parsed = parse_tagged_export(package, range);
    if (!parsed)
        return std::unexpected(parsed.error());
    const auto& tags = parsed->stream.properties;
    if (ordinal >= tags.size() || tags[ordinal].terminator)
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Invalid StrProperty ordinal", kSection));
    const auto& tag = tags[ordinal];
    if (tag.root_type_name != "StrProperty" || !is_standard_leaf(tag)) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tag is not a supported standard StrProperty", kSection));
    }
    return Field{parsed->payload, static_cast<size_t>(range.offset + tag.value_offset),
                 static_cast<size_t>(tag.value_size)};
}
} // namespace

lu_status lu_fstring_create(const lu_fstring_view* view, lu_fstring_value** out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!view || !out || view->form > LU_FSTRING_UTF16 ||
                view->units > ParseLimits{}.max_string_characters ||
                (view->form == LU_FSTRING_EMPTY && view->units != 0))
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Invalid FString form, count or output");
            auto value = std::make_unique<lu_fstring_value>();
            if (view->units != 0) {
                value->form = view->form;
                if (view->form == LU_FSTRING_ANSI && view->ansi)
                    value->ansi.assign(view->ansi, view->ansi + view->units);
                else if (view->form == LU_FSTRING_UTF16 && view->utf16)
                    value->utf16.assign(view->utf16, view->utf16 + view->units);
                else
                    return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing FString unit data");
            }
            *out = value.release();
            return LU_OK;
        },
        kSection);
}

lu_status lu_fstring_decode(uint8_t swapped, const uint8_t* data, size_t size,
                            lu_fstring_value** out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (swapped > 1 || !data || !out)
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Invalid FString byte order, input or output");
            const auto parsed = read_string({data, size}, swapped != 0);
            if (!parsed)
                return set_error(error, parsed.error());
            *out = own(*parsed).release();
            return LU_OK;
        },
        kSection);
}

lu_status lu_fstring_get_view(const lu_fstring_value* value, lu_fstring_view* out,
                              lu_error* error) {
    if (!value || !out)
        return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing FString value or view");
    const bool wide = value->form == LU_FSTRING_UTF16;
    *out = {value->form, wide ? value->utf16.size() : value->ansi.size(),
            value->ansi.empty() ? nullptr : value->ansi.data(),
            value->utf16.empty() ? nullptr : value->utf16.data()};
    if (error)
        lu_error_clear(error);
    return LU_OK;
}

lu_status lu_fstring_encode(const lu_fstring_value* value, uint8_t swapped, uint8_t** out_data,
                            size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!value || swapped > 1 || !out_data || !out_size)
                return report(error, LU_ERROR_INVALID_ARGUMENT,
                              "Invalid FString byte order, value or output");
            const auto bytes = encode(*value, swapped != 0);
            if (!bytes)
                return set_error(error, bytes.error());
            auto* data = static_cast<uint8_t*>(std::malloc(bytes->size()));
            if (!data)
                return report(error, LU_ERROR_INTERNAL, "FString output allocation failed");
            std::memcpy(data, bytes->data(), bytes->size());
            *out_data = data;
            *out_size = bytes->size();
            return LU_OK;
        },
        kSection);
}

void lu_fstring_release(lu_fstring_value* value) {
    delete value;
}

lu_status lu_package_get_fstring_property(lu_package* package, const lu_tagged_stream_range* range,
                                          uint32_t ordinal, lu_fstring_value** out,
                                          lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !out)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, range or output");
            const auto field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            const auto value = read_string(field->wire(), package->package.byte_swapped);
            if (!value)
                return set_error(error, value.error());
            *out = own(*value).release();
            return LU_OK;
        },
        kSection);
}

lu_status lu_package_set_fstring_property(lu_package* package, const lu_tagged_stream_range* range,
                                          uint32_t ordinal, const lu_fstring_value* value,
                                          lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (!package || !range || !value)
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package, range or value");
            const auto field = locate(package->package, *range, ordinal);
            if (!field)
                return set_error(error, field.error());
            const auto existing = read_string(field->wire(), package->package.byte_swapped);
            if (!existing)
                return set_error(error, existing.error());
            const auto bytes = encode(*value, package->package.byte_swapped);
            if (!bytes)
                return set_error(error, bytes.error());
            if (bytes->size() != field->size)
                return report(error, LU_ERROR_UNSUPPORTED_OPERATION,
                              "FString replacement would change the value length");
            if (std::equal(bytes->begin(), bytes->end(), field->wire().begin()))
                return LU_OK;
            std::vector<uint8_t> replacement(field->payload.begin(), field->payload.end());
            std::copy(bytes->begin(), bytes->end(),
                      replacement.begin() + static_cast<ptrdiff_t>(field->offset));
            const ExportEntry& entry = package->package.exports.entries()[range->export_index];
            const auto result = package->package.set_export_payload(
                range->export_index, replacement, entry.script_serialization_start_offset,
                entry.script_serialization_end_offset);
            return result ? LU_OK : set_error(error, result.error());
        },
        kSection);
}

lu_status lu_package_resize_fstring_property(lu_package* package, std::uint32_t export_index,
                                             std::uint32_t ordinal, const lu_fstring_value* value,
                                             lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || value == nullptr) {
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Missing package or FString value");
            }
            Package& source = package->package;
            if (!source.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
                return report(error, LU_ERROR_UNSUPPORTED_OPERATION,
                              "Resizing requires authoritative export script offsets");
            }
            lu_object_property_frame frame{};
            lu_tagged_property_list* list = nullptr;
            const lu_status frame_status =
                lu_package_read_export_properties(package, export_index, &frame, &list, error);
            const std::unique_ptr<lu_tagged_property_list,
                                  decltype(&lu_tagged_property_list_release)>
                properties(list, lu_tagged_property_list_release);
            if (frame_status != LU_OK) {
                return frame_status;
            }
            std::span<const std::uint8_t> payload;
            if (frame.stream.offset != 0 || frame.is_class_default_object != 0 ||
                frame.has_lazy_guid_marker == 0 ||
                !source.get_export_payload(export_index, payload) ||
                frame.native_tail_offset != payload.size() ||
                frame.stream.length > payload.size()) {
                return report(error, LU_ERROR_PRESERVATION,
                              "Resizing requires a complete ordinary UObject without opaque bytes");
            }

            ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(source, frame.stream);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            TaggedPropertyStream& stream = parsed->stream;
            if (ordinal >= stream.properties.size() || stream.properties[ordinal].terminator) {
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Invalid StrProperty ordinal");
            }
            const TaggedPropertyTag& tag = stream.properties[ordinal];
            if (tag.root_type_name != "StrProperty" || !is_standard_leaf(tag)) {
                return report(error, LU_ERROR_UNSUPPORTED_OPERATION,
                              "Tag is not a standard StrProperty");
            }
            const std::size_t script_size = static_cast<std::size_t>(frame.stream.length);
            const std::span<const std::uint8_t> script = payload.first(script_size);
            const Status verified = verify_resize_siblings(stream, script, source.byte_swapped);
            if (!verified) {
                return set_error(error, verified.error());
            }
            const ValueResult<std::vector<std::uint8_t>> bytes =
                encode(*value, source.byte_swapped);
            if (!bytes) {
                return set_error(error, bytes.error());
            }
            if (std::ranges::equal(*bytes,
                                   script.subspan(static_cast<std::size_t>(tag.value_offset),
                                                  static_cast<std::size_t>(tag.value_size)))) {
                return LU_OK;
            }
            // The generic writer treats an explicit export override as caller-authorized
            // relocation. This semantic edit only proves the selected export, not any other
            // pending replacement (a fixed-size edit could still contain opaque offsets).
            if (source.loaded_from_source && bytes->size() != tag.value_size) {
                for (std::size_t index = 0; index < source.export_payload_overrides.size();
                     ++index) {
                    if (index != export_index && source.export_payload_overrides[index]) {
                        return report(error, LU_ERROR_PRESERVATION,
                                      "Another export has a pending replacement; save and reopen "
                                      "before resizing");
                    }
                }
            }
            stream.raw.assign(script.begin(), script.end());
            ValueResult<std::vector<std::uint8_t>> replacement =
                replace_tagged_property_value(stream, ordinal, *bytes);
            if (!replacement) {
                return set_error(error, replacement.error());
            }
            const std::size_t script_end = replacement->size();
            const std::span<const std::uint8_t> annotation = payload.subspan(script_size);
            if (annotation.size() > replacement->max_size() - script_end ||
                script_end > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) ||
                annotation.size() >
                    static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) -
                        script_end) {
                return report(error, LU_ERROR_INVALID_ARGUMENT, "Resized export is too large");
            }
            replacement->insert(replacement->end(), annotation.begin(), annotation.end());

            ExportResizeTransaction transaction(source, export_index);
            const Status applied = source.set_export_payload(export_index, *replacement, 0,
                                                             static_cast<std::int64_t>(script_end));
            if (!applied) {
                return set_error(error, applied.error());
            }
            const ValueResult<WriteResult> proof = serialize_package(source);
            if (!proof) {
                return set_error(error, proof.error());
            }
            transaction.commit();
            return LU_OK;
        },
        kSection);
}
