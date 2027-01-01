// SPDX-License-Identifier: MPL-2.0

#include "assets/audio_umg_input_conformance.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "format/binary_io.h"
#include "format/serialization_archive.h"

namespace libuasset {
namespace {

using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::LoadArchive;
using libuasset::ParseLimits;
using libuasset::SaveArchive;
using libuasset::SerializationContext;
using libuasset::Status;
using libuasset::ValueResult;

constexpr const char* GSection = "audio-umg-conformance";
constexpr std::size_t GMaxResidualEntries = 1U << 20;
constexpr std::uint32_t GNavCollisionMagic = 0xA237F237U;
constexpr std::uint8_t GStripAudioVisualBit = 0x02U;
constexpr std::int32_t GNneLatestVersion = 5;

SerializationContext conformance_context(const ParseLimits& limits = ParseLimits{}) {
    return SerializationContext(PackageFileVersion{}, limits);
}

Error fail(ErrorCategory category, std::string message, const char* section = GSection) {
    return make_error(category, std::move(message), section);
}

std::size_t max_entries(const ParseLimits& limits) {
    return effective_max_entries(limits, GMaxResidualEntries);
}

ValueResult<FString> utf8_fstring(std::string_view text, const char* section) {
    ValueResult<FString> value = FString::from_utf8(text);
    if (!value) {
        return std::unexpected(fail(value.error().category, value.error().message, section));
    }
    return value;
}

Status write_fstring_text(BinaryWriter& writer, std::string_view text, const char* section) {
    ValueResult<FString> value = utf8_fstring(text, section);
    if (!value) {
        return std::unexpected(value.error());
    }
    return writer.write_fstring(*value);
}

ValueResult<std::vector<std::string>>
read_string_list(LoadArchive& archive, const ParseLimits& limits, const char* section) {
    std::int32_t count = 0;
    const Status count_status = archive.bounded_count(count, 4U, max_entries(limits), section);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    std::vector<std::string> result;
    result.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        FString value;
        const Status status = archive.fstring(value);
        if (!status) {
            return std::unexpected(status.error());
        }
        result.push_back(value.to_utf8());
    }
    return result;
}

Status write_string_list(SaveArchive& archive, const std::vector<std::string>& values,
                         const ParseLimits& limits, const char* section) {
    const std::int32_t count = static_cast<std::int32_t>(values.size());
    Status status = archive.bounded_count(count, max_entries(limits), section);
    if (!status) {
        return status;
    }
    for (const std::string& text : values) {
        ValueResult<FString> value = utf8_fstring(text, section);
        if (!value) {
            return std::unexpected(value.error());
        }
        status = archive.fstring(*value);
        if (!status) {
            return status;
        }
    }
    return {};
}

ValueResult<std::vector<std::uint8_t>>
read_byte_array(LoadArchive& archive, bool size64, const ParseLimits& limits, const char* section) {
    std::uint64_t count = 0U;
    if (size64) {
        std::int64_t signed_count = 0;
        const Status status = archive.i64(signed_count);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (signed_count < 0 || static_cast<std::uint64_t>(signed_count) > max_entries(limits)) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "TArray64 byte count is invalid", section));
        }
        count = static_cast<std::uint64_t>(signed_count);
    } else {
        std::int32_t signed_count = 0;
        const Status status = archive.bounded_count(signed_count, 1U, max_entries(limits), section);
        if (!status) {
            return std::unexpected(status.error());
        }
        count = static_cast<std::uint64_t>(signed_count);
    }
    if (count > archive.remaining()) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "Byte array exceeds remaining input", section));
    }
    std::span<const std::uint8_t> borrowed;
    const Status status = archive.bytes(borrowed, count);
    if (!status) {
        return std::unexpected(status.error());
    }
    return std::vector<std::uint8_t>(borrowed.begin(), borrowed.end());
}

Status write_byte_array(SaveArchive& archive, std::span<const std::uint8_t> bytes, bool size64,
                        const ParseLimits& limits, const char* section) {
    if (bytes.size() > max_entries(limits)) {
        return std::unexpected(
            fail(ErrorCategory::invalid_argument, "Byte array count exceeds limits", section));
    }
    if (size64) {
        const Status status = archive.i64(static_cast<std::int64_t>(bytes.size()));
        if (!status) {
            return status;
        }
    } else {
        const Status status = archive.bounded_count(static_cast<std::int32_t>(bytes.size()),
                                                    max_entries(limits), section);
        if (!status) {
            return status;
        }
    }
    return archive.bytes(bytes);
}

ValueResult<std::vector<std::pair<std::string, std::vector<std::uint8_t>>>>
read_byte_map(LoadArchive& archive, bool size64, const ParseLimits& limits, const char* section) {
    std::int32_t count = 0;
    const Status count_status = archive.bounded_count(count, 4U, max_entries(limits), section);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> result;
    result.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        FString key;
        Status status = archive.fstring(key);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<std::vector<std::uint8_t>> value =
            read_byte_array(archive, size64, limits, section);
        if (!value) {
            return std::unexpected(value.error());
        }
        result.emplace_back(key.to_utf8(), std::move(*value));
    }
    return result;
}

Status write_byte_map(SaveArchive& archive,
                      const std::vector<std::pair<std::string, std::vector<std::uint8_t>>>& map,
                      bool size64, const ParseLimits& limits, const char* section) {
    const std::int32_t count = static_cast<std::int32_t>(map.size());
    Status status = archive.bounded_count(count, max_entries(limits), section);
    if (!status) {
        return status;
    }
    for (const std::pair<std::string, std::vector<std::uint8_t>>& entry : map) {
        ValueResult<FString> key = utf8_fstring(entry.first, section);
        if (!key) {
            return std::unexpected(key.error());
        }
        status = archive.fstring(*key);
        if (!status) {
            return status;
        }
        status = write_byte_array(archive, entry.second, size64, limits, section);
        if (!status) {
            return status;
        }
    }
    return {};
}

ValueResult<std::vector<NneModelDataItem>> read_model_items(LoadArchive& archive, bool v0_layout,
                                                            const ParseLimits& limits,
                                                            const char* section) {
    std::int32_t count = 0;
    const Status count_status =
        archive.bounded_count(count, v0_layout ? 8U : 16U, max_entries(limits), section);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    std::vector<NneModelDataItem> items;
    items.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        NneModelDataItem item;
        FString runtime_name;
        Status status = archive.fstring(runtime_name);
        if (!status) {
            return std::unexpected(status.error());
        }
        item.runtime_name = runtime_name.to_utf8();
        if (!v0_layout) {
            status = archive.u32(item.memory_alignment);
            if (!status) {
                return std::unexpected(status.error());
            }
            std::uint64_t size = 0U;
            status = archive.u64(size);
            if (!status) {
                return std::unexpected(status.error());
            }
            if (size > max_entries(limits) || size > archive.remaining()) {
                return std::unexpected(fail(ErrorCategory::malformed_structure,
                                            "NNE model data item size is invalid", section));
            }
            std::span<const std::uint8_t> borrowed;
            status = archive.bytes(borrowed, size);
            if (!status) {
                return std::unexpected(status.error());
            }
            item.data.assign(borrowed.begin(), borrowed.end());
        } else {
            ValueResult<std::vector<std::uint8_t>> data =
                read_byte_array(archive, false, limits, section);
            if (!data) {
                return std::unexpected(data.error());
            }
            item.data = std::move(*data);
        }
        items.push_back(std::move(item));
    }
    return items;
}

Status write_model_items(SaveArchive& archive, const std::vector<NneModelDataItem>& items,
                         const ParseLimits& limits, const char* section) {
    const std::int32_t count = static_cast<std::int32_t>(items.size());
    Status status = archive.bounded_count(count, max_entries(limits), section);
    if (!status) {
        return status;
    }
    for (const NneModelDataItem& item : items) {
        ValueResult<FString> runtime_name = utf8_fstring(item.runtime_name, section);
        if (!runtime_name) {
            return std::unexpected(runtime_name.error());
        }
        status = archive.fstring(*runtime_name);
        if (status)
            status = archive.u32(item.memory_alignment);
        if (status)
            status = archive.u64(static_cast<std::uint64_t>(item.data.size()));
        if (!status) {
            return status;
        }
        status = archive.bytes(item.data);
        if (!status) {
            return status;
        }
    }
    return {};
}

} // namespace

ValueResult<NneModelData> decode_nne_model_data(bool swapped, std::span<const std::uint8_t> bytes,
                                                std::int32_t version, bool cooked,
                                                bool from_cooked_package, const ParseLimits& limits,
                                                const char* section) {
    if (version < 0 || version > GNneLatestVersion) {
        return std::unexpected(fail(ErrorCategory::unsupported_version,
                                    "UNNEModelData custom version is unknown", section));
    }
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    NneModelData data;
    data.version = version;
    data.cooked = cooked;
    if (version == 0) {
        FString file_type;
        Status status = archive.fstring(file_type);
        if (!status) {
            return std::unexpected(status.error());
        }
        data.file_type = file_type.to_utf8();
        ValueResult<std::vector<std::uint8_t>> file_data =
            read_byte_array(archive, false, limits, section);
        if (!file_data) {
            return std::unexpected(file_data.error());
        }
        data.file_data = std::move(*file_data);
        status = archive.guid(data.file_id);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<std::vector<NneModelDataItem>> items =
            read_model_items(archive, true, limits, section);
        if (!items) {
            return std::unexpected(items.error());
        }
        data.model_data = std::move(*items);
        data.consumed = static_cast<std::size_t>(reader.position());
        return data;
    }
    if (version == 1) {
        if (!from_cooked_package) {
            ValueResult<std::vector<std::string>> runtimes =
                read_string_list(archive, limits, section);
            if (!runtimes) {
                return std::unexpected(runtimes.error());
            }
            data.target_runtimes = std::move(*runtimes);
            data.has_import_data_ref = true;
            const Status status = archive.i32(data.import_data_ref);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        FString file_type;
        Status status = archive.fstring(file_type);
        if (!status) {
            return std::unexpected(status.error());
        }
        data.file_type = file_type.to_utf8();
        ValueResult<std::vector<std::uint8_t>> file_data =
            read_byte_array(archive, false, limits, section);
        if (!file_data) {
            return std::unexpected(file_data.error());
        }
        data.file_data = std::move(*file_data);
        status = archive.guid(data.file_id);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<std::vector<NneModelDataItem>> items =
            read_model_items(archive, true, limits, section);
        if (!items) {
            return std::unexpected(items.error());
        }
        data.model_data = std::move(*items);
        data.consumed = static_cast<std::size_t>(reader.position());
        return data;
    }
    ValueResult<std::vector<std::string>> runtimes = read_string_list(archive, limits, section);
    if (!runtimes) {
        return std::unexpected(runtimes.error());
    }
    data.target_runtimes = std::move(*runtimes);
    FString file_type;
    Status status = archive.fstring(file_type);
    if (!status) {
        return std::unexpected(status.error());
    }
    data.file_type = file_type.to_utf8();
    const bool data64 = version >= 4;
    ValueResult<std::vector<std::uint8_t>> file_data =
        read_byte_array(archive, data64, limits, section);
    if (!file_data) {
        return std::unexpected(file_data.error());
    }
    data.file_data = std::move(*file_data);
    if (version >= 3) {
        ValueResult<std::vector<std::pair<std::string, std::vector<std::uint8_t>>>> additional =
            read_byte_map(archive, data64, limits, section);
        if (!additional) {
            return std::unexpected(additional.error());
        }
        data.additional_file_data = std::move(*additional);
    }
    if (version >= 5) {
        ValueResult<std::vector<std::pair<std::string, std::vector<std::uint8_t>>>> settings =
            read_byte_map(archive, true, limits, section);
        if (!settings) {
            return std::unexpected(settings.error());
        }
        data.runtime_settings = std::move(*settings);
    }
    status = archive.guid(data.file_id);
    if (!status) {
        return std::unexpected(status.error());
    }
    ValueResult<std::vector<NneModelDataItem>> items =
        read_model_items(archive, false, limits, section);
    if (!items) {
        return std::unexpected(items.error());
    }
    data.model_data = std::move(*items);
    data.consumed = static_cast<std::size_t>(reader.position());
    return data;
}

ValueResult<std::vector<std::uint8_t>> encode_nne_model_data(bool swapped, const NneModelData& data,
                                                             bool cooked, const ParseLimits& limits,
                                                             const char* section) {
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, conformance_context(limits));
    if (cooked) {
        const std::vector<std::string> empty_strings;
        const std::vector<std::pair<std::string, std::vector<std::uint8_t>>> empty_map;
        Status status = write_string_list(archive, empty_strings, limits, section);
        if (status) {
            ValueResult<FString> empty = utf8_fstring("", section);
            if (!empty) {
                return std::unexpected(empty.error());
            }
            status = archive.fstring(*empty);
        }
        if (status)
            status = write_byte_array(archive, {}, true, limits, section);
        if (status)
            status = write_byte_map(archive, empty_map, true, limits, section);
        if (status)
            status = write_byte_map(archive, empty_map, true, limits, section);
        if (status)
            status = archive.guid(Guid{});
        if (status)
            status = write_model_items(archive, data.model_data, limits, section);
        if (!status) {
            return std::unexpected(status.error());
        }
        return writer.take_bytes();
    }
    Status status = write_string_list(archive, data.target_runtimes, limits, section);
    if (status) {
        ValueResult<FString> file_type = utf8_fstring(data.file_type, section);
        if (!file_type) {
            return std::unexpected(file_type.error());
        }
        status = archive.fstring(*file_type);
    }
    if (status)
        status = write_byte_array(archive, data.file_data, true, limits, section);
    if (status)
        status = write_byte_map(archive, data.additional_file_data, true, limits, section);
    if (status)
        status = write_byte_map(archive, data.runtime_settings, true, limits, section);
    if (status)
        status = archive.guid(data.file_id);
    if (status)
        status = archive.i32(0);
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

ValueResult<SerializedAsString> decode_serialized_as_string(bool swapped,
                                                            std::span<const std::uint8_t> bytes,
                                                            const ParseLimits& limits,
                                                            const char* section) {
    BinaryReader reader(bytes, swapped);
    std::int32_t save_num = 0;
    if (!reader.read_i32(save_num)) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "SerializeAsString length is truncated", section));
    }
    SerializedAsString result;
    if (save_num == 0) {
        return result;
    }
    if (save_num > 0) {
        const std::size_t length = static_cast<std::size_t>(save_num);
        if (length > limits.max_string_characters || length > reader.remaining()) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "SerializeAsString ANSI payload is truncated", section));
        }
        std::span<const std::uint8_t> raw;
        if (!reader.read_bytes(length, raw)) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "SerializeAsString ANSI payload is truncated", section));
        }
        if (raw.back() != 0U) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "SerializeAsString ANSI payload lacks NUL", section));
        }
        result.text.assign(reinterpret_cast<const char*>(raw.data()), raw.size() - 1U);
        result.utf16 = false;
        return result;
    }
    if (save_num == std::numeric_limits<std::int32_t>::min()) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "SerializeAsString length is invalid", section));
    }
    const std::size_t units = static_cast<std::size_t>(-save_num);
    if (units > limits.max_string_characters || units * 2U > reader.remaining()) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "SerializeAsString UTF-16 payload is truncated", section));
    }
    std::vector<std::uint16_t> code_units(units);
    for (std::uint16_t& unit : code_units) {
        if (!reader.read_u16(unit)) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "SerializeAsString UTF-16 payload is truncated", section));
        }
    }
    if (code_units.back() != 0U) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "SerializeAsString UTF-16 payload lacks NUL", section));
    }
    std::u16string text;
    text.reserve(units - 1U);
    for (std::size_t index = 0U; index + 1U < units; ++index) {
        text.push_back(static_cast<char16_t>(code_units[index]));
    }
    result.text = utf16_to_utf8(text);
    result.utf16 = true;
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_serialized_as_string(bool swapped,
                                                                   const SerializedAsString& value,
                                                                   const ParseLimits& limits,
                                                                   const char* section) {
    BinaryWriter writer(swapped);
    if (!value.utf16) {
        if (value.text.size() + 1U > limits.max_string_characters ||
            value.text.size() + 1U >
                static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "SerializeAsString ANSI length exceeds limits", section));
        }
        writer.write_i32(static_cast<std::int32_t>(value.text.size() + 1U));
        writer.write_bytes(std::string_view(value.text));
        writer.write_u8(0U);
        return writer.take_bytes();
    }
    ValueResult<std::u16string> units = utf8_to_utf16(value.text);
    if (!units) {
        return std::unexpected(fail(units.error().category, units.error().message, section));
    }
    const std::size_t count = units->size() + 1U;
    if (count > limits.max_string_characters ||
        count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "SerializeAsString UTF-16 length exceeds limits", section));
    }
    writer.write_i32(-static_cast<std::int32_t>(count));
    for (char16_t unit : *units) {
        writer.write_u16(static_cast<std::uint16_t>(unit));
    }
    writer.write_u16(0U);
    return writer.take_bytes();
}

ValueResult<StringTableData> decode_string_table(bool swapped, std::span<const std::uint8_t> bytes,
                                                 bool editor_data_present, bool read_dev_notes,
                                                 const ParseLimits& limits, const char* section) {
    BinaryReader reader(bytes, swapped);
    std::size_t offset = 0U;
    const std::span<const std::uint8_t> all = bytes;
    {
        ValueResult<SerializedAsString> table_namespace =
            decode_serialized_as_string(swapped, all, limits, section);
        if (!table_namespace) {
            return std::unexpected(table_namespace.error());
        }
        /* Compute consumed bytes for the namespace by re-encoding in the same form is
         * insufficient for legacy zero-length; derive the width from the sign. */
        std::int32_t save_num = 0;
        BinaryReader probe(all, swapped);
        if (!probe.read_i32(save_num)) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "StringTable namespace length is truncated", section));
        }
        offset = 4U + (save_num > 0   ? static_cast<std::size_t>(save_num)
                       : save_num < 0 ? static_cast<std::size_t>(-save_num) * 2U
                                      : 0U);
        StringTableData data;
        data.table_namespace = std::move(*table_namespace);
        LoadArchive archive(reader, conformance_context(limits));
        const Status seek_status = reader.seek(offset);
        if (!seek_status) {
            return std::unexpected(seek_status.error());
        }
        data.has_editor_data = editor_data_present;
        if (editor_data_present) {
            /* shortcut: editor-only data version stamp width assumed int32; upgrade when 21.2 pins
             * it. */
            Status status = archive.i32(data.editor_data_version);
            if (!status) {
                return std::unexpected(status.error());
            }
            std::int32_t count = 0;
            const Status count_status =
                archive.bounded_count(count, 8U, max_entries(limits), section);
            if (!count_status) {
                return std::unexpected(count_status.error());
            }
            data.entries.reserve(static_cast<std::size_t>(count));
            for (std::int32_t index = 0; index < count; ++index) {
                StringTableEntry entry;
                const std::size_t key_start = static_cast<std::size_t>(reader.position());
                std::int32_t key_num = 0;
                const Status key_status = reader.read_i32(key_num);
                if (!key_status) {
                    return std::unexpected(fail(ErrorCategory::malformed_structure,
                                                "StringTable key length is truncated", section));
                }
                const std::size_t key_bytes =
                    4U + (key_num > 0   ? static_cast<std::size_t>(key_num)
                          : key_num < 0 ? static_cast<std::size_t>(-key_num) * 2U
                                        : 0U);
                ValueResult<SerializedAsString> key =
                    decode_serialized_as_string(swapped, all.subspan(key_start), limits, section);
                if (!key) {
                    return std::unexpected(key.error());
                }
                entry.key = std::move(*key);
                const Status key_seek = reader.seek(key_start + key_bytes);
                if (!key_seek) {
                    return std::unexpected(key_seek.error());
                }
                status = archive.fstring(entry.source_string);
                if (status && read_dev_notes) {
                    status = archive.fstring(entry.dev_notes);
                }
                if (!status) {
                    return std::unexpected(status.error());
                }
                entry.has_dev_notes = read_dev_notes;
                data.entries.push_back(std::move(entry));
            }
            std::int32_t map_count = 0;
            const Status map_status =
                archive.bounded_count(map_count, 8U, max_entries(limits), section);
            if (!map_status) {
                return std::unexpected(map_status.error());
            }
            data.metadata_map.reserve(static_cast<std::size_t>(map_count));
            for (std::int32_t index = 0; index < map_count; ++index) {
                FString key;
                status = archive.fstring(key);
                if (!status) {
                    return std::unexpected(status.error());
                }
                std::int32_t meta_count = 0;
                const Status meta_status =
                    archive.bounded_count(meta_count, 12U, max_entries(limits), section);
                if (!meta_status) {
                    return std::unexpected(meta_status.error());
                }
                std::vector<std::pair<NameRef, FString>> metadata;
                metadata.reserve(static_cast<std::size_t>(meta_count));
                for (std::int32_t meta_index = 0; meta_index < meta_count; ++meta_index) {
                    NameRef name{};
                    FString value;
                    status = archive.name_ref(name);
                    if (status)
                        status = archive.fstring(value);
                    if (!status) {
                        return std::unexpected(status.error());
                    }
                    metadata.emplace_back(name, std::move(value));
                }
                data.metadata_map.emplace_back(key.to_utf8(), std::move(metadata));
            }
        }
        data.consumed = static_cast<std::size_t>(reader.position());
        return data;
    }
}

ValueResult<std::vector<std::uint8_t>>
encode_string_table(bool swapped, const StringTableData& data, bool write_dev_notes,
                    const ParseLimits& limits, const char* section) {
    BinaryWriter writer(swapped);
    ValueResult<std::vector<std::uint8_t>> ns =
        encode_serialized_as_string(swapped, data.table_namespace, limits, section);
    if (!ns) {
        return std::unexpected(ns.error());
    }
    writer.write_bytes(*ns);
    if (!data.has_editor_data) {
        if (!data.entries.empty() || !data.metadata_map.empty()) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "StringTable without editor data forbids entries",
                                        section));
        }
        return writer.take_bytes();
    }
    writer.write_i32(data.editor_data_version);
    if (data.entries.size() > max_entries(limits)) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "StringTable entry count exceeds limits", section));
    }
    writer.write_i32(static_cast<std::int32_t>(data.entries.size()));
    for (const StringTableEntry& entry : data.entries) {
        ValueResult<std::vector<std::uint8_t>> key =
            encode_serialized_as_string(swapped, entry.key, limits, section);
        if (!key) {
            return std::unexpected(key.error());
        }
        writer.write_bytes(*key);
        Status status = writer.write_fstring(entry.source_string);
        if (status && write_dev_notes) {
            status = writer.write_fstring(entry.has_dev_notes ? entry.dev_notes : FString::empty());
        }
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (data.metadata_map.size() > max_entries(limits)) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "StringTable metadata map count exceeds limits", section));
    }
    writer.write_i32(static_cast<std::int32_t>(data.metadata_map.size()));
    for (const std::pair<std::string, std::vector<std::pair<NameRef, FString>>>& entry :
         data.metadata_map) {
        Status status = write_fstring_text(writer, entry.first, section);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (entry.second.size() > max_entries(limits)) {
            return std::unexpected(fail(ErrorCategory::invalid_argument,
                                        "StringTable metadata count exceeds limits", section));
        }
        writer.write_i32(static_cast<std::int32_t>(entry.second.size()));
        for (const std::pair<NameRef, FString>& pair : entry.second) {
            writer.write_name_ref(pair.first);
            status = writer.write_fstring(pair.second);
            if (!status) {
                return std::unexpected(status.error());
            }
        }
    }
    return writer.take_bytes();
}

ValueResult<MapBuildDataRegistryOuter>
decode_map_build_data_registry_outer(std::span<const std::uint8_t> bytes, const char* section) {
    if (bytes.empty()) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "MapBuildDataRegistry strip flags byte is truncated", section));
    }
    MapBuildDataRegistryOuter outer;
    outer.strip_flags = bytes.front();
    outer.audio_visual_stripped = (outer.strip_flags & GStripAudioVisualBit) != 0U;
    if (outer.audio_visual_stripped) {
        if (bytes.size() != 1U) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "Stripped MapBuildDataRegistry forbids payload bytes",
                                        section));
        }
        outer.consumed = 1U;
        return outer;
    }
    outer.opaque_payload_offset = 1U;
    outer.opaque_payload_size = bytes.size() - 1U;
    outer.has_opaque_payload = outer.opaque_payload_size != 0U;
    outer.consumed = bytes.size();
    return outer;
}

ValueResult<std::vector<std::uint8_t>>
encode_map_build_data_registry_outer(const MapBuildDataRegistryOuter& outer,
                                     std::span<const std::uint8_t> opaque_payload,
                                     const char* section) {
    if (outer.audio_visual_stripped && !opaque_payload.empty()) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "Stripped MapBuildDataRegistry forbids opaque payload",
                                    section));
    }
    std::vector<std::uint8_t> result;
    result.reserve(1U + opaque_payload.size());
    result.push_back(outer.strip_flags);
    result.insert(result.end(), opaque_payload.begin(), opaque_payload.end());
    return result;
}

ValueResult<FontCharRemap> decode_font_char_remap(bool swapped, std::span<const std::uint8_t> bytes,
                                                  const ParseLimits& limits, const char* section) {
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    std::int32_t count = 0;
    const Status count_status = archive.bounded_count(count, 4U, max_entries(limits), section);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    FontCharRemap remap;
    remap.entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        std::uint16_t key = 0U;
        std::uint16_t value = 0U;
        Status status = archive.u16(key);
        if (status)
            status = archive.u16(value);
        if (!status) {
            return std::unexpected(status.error());
        }
        remap.entries.emplace_back(key, value);
    }
    remap.consumed = static_cast<std::size_t>(reader.position());
    return remap;
}

ValueResult<std::vector<std::uint8_t>> encode_font_char_remap(bool swapped,
                                                              const FontCharRemap& remap,
                                                              const ParseLimits& limits,
                                                              const char* section) {
    if (remap.entries.size() > max_entries(limits)) {
        return std::unexpected(
            fail(ErrorCategory::invalid_argument, "Font CharRemap count exceeds limits", section));
    }
    BinaryWriter writer(swapped);
    writer.write_i32(static_cast<std::int32_t>(remap.entries.size()));
    for (const std::pair<std::uint16_t, std::uint16_t>& entry : remap.entries) {
        writer.write_u16(entry.first);
        writer.write_u16(entry.second);
    }
    return writer.take_bytes();
}

ValueResult<NavCollisionHeader> decode_nav_collision_header(bool swapped,
                                                            std::span<const std::uint8_t> bytes,
                                                            const ParseLimits& limits,
                                                            const char* section) {
    if (bytes.size() < 4U) {
        return std::unexpected(
            fail(ErrorCategory::malformed_structure, "UNavCollision header is truncated", section));
    }
    BinaryReader reader(bytes, swapped);
    NavCollisionHeader result;
    Status status = reader.read_i32(result.magic);
    if (!status) {
        return std::unexpected(
            fail(ErrorCategory::malformed_structure, "UNavCollision magic is truncated", section));
    }
    /* shortcut: mismatch fallback resets to offset 0 per 21.2 wording; upgrade if old branch is
     * pinned. */
    if (result.magic == static_cast<std::int32_t>(GNavCollisionMagic)) {
        if (!reader.read_i64(result.start_pos) || !reader.read_i32(result.my_magic)) {
            return std::unexpected(fail(ErrorCategory::malformed_structure,
                                        "UNavCollision magic preamble is truncated", section));
        }
        if (result.my_magic == static_cast<std::int32_t>(GNavCollisionMagic)) {
            result.magic_matched = true;
            LoadArchive archive(reader, conformance_context(limits));
            status = archive.i32(result.version);
            if (!status) {
                return std::unexpected(status.error());
            }
        } else {
            result.version = 1;
            const Status seek_status = reader.seek(0U);
            if (!seek_status) {
                return std::unexpected(seek_status.error());
            }
        }
    } else {
        result.version = 1;
        const Status seek_status = reader.seek(0U);
        if (!seek_status) {
            return std::unexpected(seek_status.error());
        }
    }
    LoadArchive archive(reader, conformance_context(limits));
    status = archive.guid(result.dummy_guid);
    if (status)
        status = archive.bool32(result.cooked);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (result.version >= 1) {
        const std::span<const std::uint8_t> remaining =
            bytes.subspan(static_cast<std::size_t>(reader.position()));
        ValueResult<FormatContainerInfo> container =
            decode_format_container(remaining, swapped, section);
        if (!container) {
            return std::unexpected(container.error());
        }
        const Status skipped = reader.skip(container->consumed);
        if (!skipped) {
            return std::unexpected(skipped.error());
        }
        result.cooked_format_data = std::move(*container);
    }
    if (result.version >= 2) {
        result.has_area_class = true;
        status = archive.i32(result.area_class_ref);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_nav_collision_header(bool swapped, const NavCollisionHeaderWrite& header,
                            const ParseLimits& limits, const char* section) {
    (void)limits;
    if (header.version < 1 || header.version > 4) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "UNavCollision version is out of range", section));
    }
    if (!header.use_magic_preamble && header.version != 1) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "UNavCollision legacy layout implies version 1", section));
    }
    if (header.version >= 2 && !header.has_area_class) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "UNavCollision version >= AreaClass requires AreaClass",
                                    section));
    }
    if (header.version < 2 && header.has_area_class) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "UNavCollision version < AreaClass forbids AreaClass",
                                    section));
    }
    BinaryWriter writer(swapped);
    if (header.use_magic_preamble) {
        writer.write_i32(static_cast<std::int32_t>(GNavCollisionMagic));
        writer.write_i64(0);
        writer.write_i32(static_cast<std::int32_t>(GNavCollisionMagic));
        writer.write_i32(header.version);
    }
    writer.write_guid(header.dummy_guid);
    writer.write_bool32(header.cooked);
    ValueResult<std::vector<std::uint8_t>> container =
        encode_format_container(swapped, header.format_entries, section);
    if (!container) {
        return std::unexpected(container.error());
    }
    writer.write_bytes(*container);
    if (header.version >= 2) {
        writer.write_i32(header.area_class_ref);
    }
    return writer.take_bytes();
}

ValueResult<ParametricSurfaceData>
decode_parametric_surface_data(bool swapped, std::span<const std::uint8_t> bytes,
                               bool legacy_early_return, const ParseLimits& limits,
                               const char* section) {
    ParametricSurfaceData data;
    if (legacy_early_return) {
        return data;
    }
    BinaryReader reader(bytes, swapped);
    LoadArchive archive(reader, conformance_context(limits));
    ValueResult<std::vector<std::uint8_t>> cad = read_byte_array(archive, false, limits, section);
    if (!cad) {
        return std::unexpected(cad.error());
    }
    ValueResult<std::vector<std::uint8_t>> tech = read_byte_array(archive, false, limits, section);
    if (!tech) {
        return std::unexpected(tech.error());
    }
    data.cad_kernel_raw_data = std::move(*cad);
    data.tech_soft_raw_data = std::move(*tech);
    data.consumed = static_cast<std::size_t>(reader.position());
    return data;
}

ValueResult<std::vector<std::uint8_t>>
encode_parametric_surface_data(bool swapped, const ParametricSurfaceData& data,
                               const ParseLimits& limits, const char* section) {
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, conformance_context(limits));
    Status status = write_byte_array(archive, data.cad_kernel_raw_data, false, limits, section);
    if (status) {
        status = write_byte_array(archive, data.tech_soft_raw_data, false, limits, section);
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

ValueResult<bool> decode_dialogue_wave_cooked(bool swapped, std::span<const std::uint8_t> bytes,
                                              bool cooked_required_platform, const char* section) {
    BinaryReader reader(bytes, swapped);
    bool cooked = false;
    if (!reader.read_bool32(cooked)) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "UDialogueWave bCooked bool is truncated", section));
    }
    if (!cooked && cooked_required_platform) {
        return std::unexpected(fail(ErrorCategory::unsupported_cooked,
                                    "Uncooked UDialogueWave is fatal on cooked-required platform",
                                    section));
    }
    return cooked;
}

std::vector<std::uint8_t> encode_dialogue_wave_cooked(bool swapped, bool cooked) {
    BinaryWriter writer(swapped);
    writer.write_bool32(cooked);
    return writer.take_bytes();
}

ValueResult<SkyAtmosphereStaticLightingGuid> decode_sky_atmosphere_static_lighting_guid(
    bool swapped, std::span<const std::uint8_t> bytes, bool is_loading,
    bool version_at_least_removed_atmospheric_fog, bool is_atmospheric_fog, const char* section) {
    const bool present =
        (is_loading && version_at_least_removed_atmospheric_fog && is_atmospheric_fog) ||
        (!is_loading && is_atmospheric_fog) || !is_atmospheric_fog;
    SkyAtmosphereStaticLightingGuid result;
    result.present = present;
    if (!present) {
        return result;
    }
    if (bytes.size() < 16U) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "USkyAtmosphereComponent static lighting GUID is truncated",
                                    section));
    }
    BinaryReader reader(bytes, swapped);
    const Status status = reader.read_guid(result.value);
    if (!status) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "USkyAtmosphereComponent static lighting GUID is invalid",
                                    section));
    }
    result.consumed = 16U;
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_sky_atmosphere_static_lighting_guid(
    bool swapped, const SkyAtmosphereStaticLightingGuid& value, bool is_loading,
    bool version_at_least_removed_atmospheric_fog, bool is_atmospheric_fog, const char* section) {
    const bool expected =
        (is_loading && version_at_least_removed_atmospheric_fog && is_atmospheric_fog) ||
        (!is_loading && is_atmospheric_fog) || !is_atmospheric_fog;
    if (value.present != expected) {
        return std::unexpected(fail(ErrorCategory::invalid_argument,
                                    "USkyAtmosphereComponent GUID presence disagrees with gate",
                                    section));
    }
    BinaryWriter writer(swapped);
    if (expected) {
        writer.write_guid(value.value);
    }
    return writer.take_bytes();
}

ValueResult<StaticMeshComponentMeshPaintTail>
decode_static_mesh_component_mesh_paint_tail(bool swapped, std::span<const std::uint8_t> bytes,
                                             const char* section) {
    BinaryReader reader(bytes, swapped);
    StaticMeshComponentMeshPaintTail tail;
    Status status = reader.read_bool32(tail.serialize_as_cooked_data);
    if (status)
        status = reader.read_i32(tail.texture_ref);
    if (!status) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "USceneComponent mesh-paint tail is truncated", section));
    }
    tail.consumed = 8U;
    return tail;
}

std::vector<std::uint8_t>
encode_static_mesh_component_mesh_paint_tail(bool swapped,
                                             const StaticMeshComponentMeshPaintTail& tail) {
    BinaryWriter writer(swapped);
    writer.write_bool32(tail.serialize_as_cooked_data);
    writer.write_i32(tail.texture_ref);
    return writer.take_bytes();
}

namespace {

struct JsonValue {
    enum class Kind { null_value, boolean, number, string, array, object };
    Kind kind = Kind::null_value;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<JsonValue> items;
    std::vector<std::string> keys;
    std::vector<JsonValue> values;

    const JsonValue* find(std::string_view key) const {
        for (std::size_t i = 0U; i < keys.size(); ++i) {
            if (keys[i] == key) {
                return &values[i];
            }
        }
        return nullptr;
    }
};

class JsonParser {
  public:
    JsonParser(std::string_view text, const ParseLimits& limits) : text_(text), limits_(limits) {}

    ValueResult<JsonValue> parse() {
        skip_space();
        ValueResult<JsonValue> value = parse_value(0U);
        if (!value) {
            return value;
        }
        skip_space();
        if (pos_ != text_.size()) {
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "FBX JSON has trailing characters"));
        }
        return value;
    }

  private:
    void skip_space() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    ValueResult<JsonValue> parse_value(std::size_t depth) {
        if (depth > static_cast<std::size_t>(limits_.max_nesting_depth)) {
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "FBX JSON nesting depth exceeded"));
        }
        skip_space();
        if (pos_ >= text_.size()) {
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "FBX JSON value is truncated"));
        }
        const char c = text_[pos_];
        if (c == '{')
            return parse_object(depth + 1U);
        if (c == '[')
            return parse_array(depth + 1U);
        if (c == '"')
            return parse_string_value();
        if (c == 't' || c == 'f')
            return parse_bool_literal();
        if (c == 'n')
            return parse_null_literal();
        if (c == '-' || (c >= '0' && c <= '9'))
            return parse_number();
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    "FBX JSON value has an invalid leading character"));
    }

    ValueResult<JsonValue> parse_object(std::size_t depth) {
        JsonValue object;
        object.kind = JsonValue::Kind::object;
        ++pos_;
        skip_space();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            return object;
        }
        while (true) {
            skip_space();
            ValueResult<JsonValue> key = parse_string_value();
            if (!key) {
                return key;
            }
            skip_space();
            if (pos_ >= text_.size() || text_[pos_] != ':') {
                return std::unexpected(
                    fail(ErrorCategory::malformed_structure, "FBX JSON object lacks colon"));
            }
            ++pos_;
            ValueResult<JsonValue> value = parse_value(depth);
            if (!value) {
                return value;
            }
            object.keys.push_back(std::move(key->string));
            object.values.push_back(std::move(*value));
            if (object.keys.size() > max_entries(limits_)) {
                return std::unexpected(fail(ErrorCategory::malformed_structure,
                                            "FBX JSON object member count exceeds limits"));
            }
            skip_space();
            if (pos_ >= text_.size()) {
                return std::unexpected(
                    fail(ErrorCategory::malformed_structure, "FBX JSON object is truncated"));
            }
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == '}') {
                ++pos_;
                return object;
            }
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "FBX JSON object lacks separator"));
        }
    }

    ValueResult<JsonValue> parse_array(std::size_t depth) {
        JsonValue array;
        array.kind = JsonValue::Kind::array;
        ++pos_;
        skip_space();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            return array;
        }
        while (true) {
            ValueResult<JsonValue> value = parse_value(depth);
            if (!value) {
                return value;
            }
            array.items.push_back(std::move(*value));
            if (array.items.size() > max_entries(limits_)) {
                return std::unexpected(fail(ErrorCategory::malformed_structure,
                                            "FBX JSON array count exceeds limits"));
            }
            skip_space();
            if (pos_ >= text_.size()) {
                return std::unexpected(
                    fail(ErrorCategory::malformed_structure, "FBX JSON array is truncated"));
            }
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == ']') {
                ++pos_;
                return array;
            }
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "FBX JSON array lacks separator"));
        }
    }

    ValueResult<JsonValue> parse_string_value() {
        if (pos_ >= text_.size() || text_[pos_] != '"') {
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "FBX JSON string expected"));
        }
        ++pos_;
        JsonValue value;
        value.kind = JsonValue::Kind::string;
        while (pos_ < text_.size()) {
            const char c = text_[pos_++];
            if (c == '"') {
                return value;
            }
            if (c != '\\') {
                value.string.push_back(c);
                continue;
            }
            if (pos_ >= text_.size()) {
                return std::unexpected(fail(ErrorCategory::malformed_structure,
                                            "FBX JSON string escape is truncated"));
            }
            const char escaped = text_[pos_++];
            switch (escaped) {
            case '"':
                value.string.push_back('"');
                break;
            case '\\':
                value.string.push_back('\\');
                break;
            case '/':
                value.string.push_back('/');
                break;
            case 'b':
                value.string.push_back('\b');
                break;
            case 'f':
                value.string.push_back('\f');
                break;
            case 'n':
                value.string.push_back('\n');
                break;
            case 'r':
                value.string.push_back('\r');
                break;
            case 't':
                value.string.push_back('\t');
                break;
            case 'u': {
                if (pos_ + 4U > text_.size()) {
                    return std::unexpected(fail(ErrorCategory::malformed_structure,
                                                "FBX JSON unicode escape is truncated"));
                }
                std::uint32_t code = 0U;
                for (int digit = 0; digit < 4; ++digit) {
                    const char hex = text_[pos_++];
                    code <<= 4U;
                    if (hex >= '0' && hex <= '9')
                        code |= static_cast<std::uint32_t>(hex - '0');
                    else if (hex >= 'a' && hex <= 'f')
                        code |= static_cast<std::uint32_t>(hex - 'a' + 10);
                    else if (hex >= 'A' && hex <= 'F')
                        code |= static_cast<std::uint32_t>(hex - 'A' + 10);
                    else
                        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                                    "FBX JSON unicode escape is invalid"));
                }
                if (code < 0x80U) {
                    value.string.push_back(static_cast<char>(code));
                } else if (code < 0x800U) {
                    value.string.push_back(static_cast<char>(0xC0U | (code >> 6U)));
                    value.string.push_back(static_cast<char>(0x80U | (code & 0x3FU)));
                } else {
                    value.string.push_back(static_cast<char>(0xE0U | (code >> 12U)));
                    value.string.push_back(static_cast<char>(0x80U | ((code >> 6U) & 0x3FU)));
                    value.string.push_back(static_cast<char>(0x80U | (code & 0x3FU)));
                }
                break;
            }
            default:
                return std::unexpected(fail(ErrorCategory::malformed_structure,
                                            "FBX JSON string escape is unsupported"));
            }
            if (value.string.size() > limits_.max_string_characters) {
                return std::unexpected(
                    fail(ErrorCategory::malformed_structure, "FBX JSON string exceeds limits"));
            }
        }
        return std::unexpected(
            fail(ErrorCategory::malformed_structure, "FBX JSON string is unterminated"));
    }

    ValueResult<JsonValue> parse_bool_literal() {
        JsonValue value;
        value.kind = JsonValue::Kind::boolean;
        if (text_.substr(pos_, 4U) == "true") {
            value.boolean = true;
            pos_ += 4U;
            return value;
        }
        if (text_.substr(pos_, 5U) == "false") {
            value.boolean = false;
            pos_ += 5U;
            return value;
        }
        return std::unexpected(
            fail(ErrorCategory::malformed_structure, "FBX JSON boolean literal is invalid"));
    }

    ValueResult<JsonValue> parse_null_literal() {
        if (text_.substr(pos_, 4U) != "null") {
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "FBX JSON null literal is invalid"));
        }
        pos_ += 4U;
        return JsonValue{};
    }

    ValueResult<JsonValue> parse_number() {
        const std::size_t start = pos_;
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' ||
                c == 'E') {
                ++pos_;
            } else {
                break;
            }
        }
        const std::string token(text_.substr(start, pos_ - start));
        char* end = nullptr;
        const double number = std::strtod(token.c_str(), &end);
        if (end == nullptr || static_cast<std::size_t>(end - token.c_str()) != token.size()) {
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "FBX JSON number literal is invalid"));
        }
        JsonValue value;
        value.kind = JsonValue::Kind::number;
        value.number = number;
        return value;
    }

    std::string_view text_;
    ParseLimits limits_;
    std::size_t pos_ = 0U;
};

const JsonValue* member_of(const JsonValue* object, std::string_view key) {
    return object != nullptr && object->kind == JsonValue::Kind::object ? object->find(key)
                                                                        : nullptr;
}

std::string string_field(const JsonValue* value, std::string fallback = {}) {
    if (value == nullptr)
        return fallback;
    if (value->kind == JsonValue::Kind::string)
        return value->string;
    return fallback;
}

bool bool_field(const JsonValue* value, bool fallback = false) {
    if (value == nullptr)
        return fallback;
    if (value->kind == JsonValue::Kind::boolean)
        return value->boolean;
    if (value->kind == JsonValue::Kind::string)
        return value->string == "true" || value->string == "1";
    if (value->kind == JsonValue::Kind::number)
        return value->number != 0.0;
    return fallback;
}

std::int64_t parse_i64_text(std::string_view text, bool& ok) {
    ok = false;
    if (text.empty())
        return 0;
    std::int64_t value = 0;
    const std::from_chars_result result =
        std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc() || result.ptr != text.data() + text.size())
        return 0;
    ok = true;
    return value;
}

std::uint64_t parse_u64_text(std::string_view text, bool& ok) {
    ok = false;
    if (text.empty())
        return 0U;
    std::uint64_t value = 0U;
    const std::from_chars_result result =
        std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc() || result.ptr != text.data() + text.size())
        return 0U;
    ok = true;
    return value;
}

std::int32_t int_field(const JsonValue* value, std::int32_t fallback = 0) {
    if (value == nullptr)
        return fallback;
    if (value->kind == JsonValue::Kind::number)
        return static_cast<std::int32_t>(value->number);
    if (value->kind == JsonValue::Kind::string) {
        bool ok = false;
        const std::int64_t parsed = parse_i64_text(value->string, ok);
        return ok ? static_cast<std::int32_t>(parsed) : fallback;
    }
    return fallback;
}

std::uint64_t uint64_field(const JsonValue* value, std::uint64_t fallback = 0U) {
    if (value == nullptr)
        return fallback;
    if (value->kind == JsonValue::Kind::string) {
        if (!value->string.empty() && value->string.front() == '-')
            return fallback;
        bool ok = false;
        const std::uint64_t parsed = parse_u64_text(value->string, ok);
        return ok ? parsed : fallback;
    }
    if (value->kind == JsonValue::Kind::number && value->number >= 0.0) {
        return static_cast<std::uint64_t>(value->number);
    }
    return fallback;
}

float float_field(const JsonValue* value, float fallback = 0.0F) {
    if (value == nullptr)
        return fallback;
    if (value->kind == JsonValue::Kind::number)
        return static_cast<float>(value->number);
    if (value->kind == JsonValue::Kind::string) {
        char* end = nullptr;
        const float parsed = std::strtof(value->string.c_str(), &end);
        if (end != nullptr &&
            static_cast<std::size_t>(end - value->string.c_str()) == value->string.size()) {
            return parsed;
        }
    }
    return fallback;
}

ValueResult<std::string> required_string(const JsonValue& object, const char* key,
                                         const char* section) {
    const JsonValue* value = member_of(&object, key);
    if (value == nullptr || value->kind != JsonValue::Kind::string) {
        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                    std::string("FBX JSON requires string field ") + key, section));
    }
    return value->string;
}

std::string quote_scalar(std::string_view text) {
    return "\"" + std::string(text) + "\"";
}

std::string quote_bool(bool value) {
    return value ? "\"true\"" : "\"false\"";
}

std::string quote_i32(std::int32_t value) {
    return quote_scalar(std::to_string(value));
}

std::string quote_u64(std::uint64_t value) {
    return quote_scalar(std::to_string(value));
}

std::string quote_float(float value) {
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%.6f", static_cast<double>(value));
    return quote_scalar(buffer);
}

void append_member(std::string& out, bool& first, std::string_view key, const std::string& value) {
    if (!first)
        out.push_back(',');
    first = false;
    out.push_back('"');
    out.append(key);
    out.append("\":");
    out.append(value);
}

const JsonValue* nested_member(const JsonValue& object, const char* nested, const char* key,
                               const char* flat) {
    const JsonValue* container = member_of(&object, nested);
    if (container != nullptr && container->kind == JsonValue::Kind::object) {
        return container->find(key);
    }
    return member_of(&object, flat);
}

} // namespace

ValueResult<FbxSceneImportData> decode_fbx_scene_import_json(std::string_view json,
                                                             const ParseLimits& limits,
                                                             const char* section) {
    FbxSceneImportData result;
    if (json.empty()) {
        return result;
    }
    JsonParser parser(json, limits);
    ValueResult<JsonValue> root = parser.parse();
    if (!root) {
        return std::unexpected(fail(root.error().category, root.error().message, section));
    }
    if (root->kind != JsonValue::Kind::array || root->items.size() != 1U ||
        root->items.front().kind != JsonValue::Kind::object) {
        return std::unexpected(
            fail(ErrorCategory::malformed_structure,
                 "UFbxSceneImportData JSON must be a one-element array of objects", section));
    }
    const JsonValue& object = root->items.front();
    result.import_scene = bool_field(member_of(&object, "bImportScene"));
    result.create_folder_hierarchy = bool_field(member_of(&object, "bCreateFolderHierarchy"));
    result.hierarchy_type = int_field(member_of(&object, "HierarchyType"));
    result.blueprint_full_name = string_field(member_of(&object, "BluePrintFullName"));
    result.force_front_x_axis = bool_field(member_of(&object, "bForceFrontXAxis"));

    const JsonValue* options = member_of(&object, "FbxOptions");
    if (options != nullptr) {
        if (options->kind != JsonValue::Kind::array) {
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "FbxOptions must be an array", section));
        }
        for (const JsonValue& option_object : options->items) {
            if (option_object.kind != JsonValue::Kind::object) {
                return std::unexpected(fail(ErrorCategory::malformed_structure,
                                            "FbxOptions entry must be an object", section));
            }
            const JsonValue* option_name = member_of(&option_object, "OptionName");
            if (option_name == nullptr || option_name->kind != JsonValue::Kind::string) {
                continue;
            }
            FbxSceneImportOption option;
            option.option_name = option_name->string;
            option.import_scene = bool_field(member_of(&option_object, "bImportScene"));
            option.import_materials = bool_field(member_of(&option_object, "bImportMaterials"));
            option.invert_normal_map = bool_field(member_of(&option_object, "bInvertNormalMap"));
            option.import_textures = bool_field(member_of(&option_object, "bImportTextures"));
            option.import_lod = bool_field(member_of(&option_object, "bImportLOD"));
            option.used_as_full_name = bool_field(member_of(&option_object, "bUsedAsFullName"));
            option.convert_scene = bool_field(member_of(&option_object, "bConvertScene"));
            option.force_front_x_axis = bool_field(member_of(&option_object, "bForceFrontXAxis"));
            option.convert_scene_unit = bool_field(member_of(&option_object, "bConvertSceneUnit"));
            option.remove_name_space = bool_field(member_of(&option_object, "bRemoveNameSpace"));
            option.import_translation[0] = float_field(
                nested_member(option_object, "ImportTranslation", "X", "ImportTranslationX"));
            option.import_translation[1] = float_field(
                nested_member(option_object, "ImportTranslation", "Y", "ImportTranslationY"));
            option.import_translation[2] = float_field(
                nested_member(option_object, "ImportTranslation", "Z", "ImportTranslationZ"));
            option.import_rotation[0] = float_field(
                nested_member(option_object, "ImportRotation", "Pitch", "ImportRotationPitch"));
            option.import_rotation[1] = float_field(
                nested_member(option_object, "ImportRotation", "Yaw", "ImportRotationYaw"));
            option.import_rotation[2] = float_field(
                nested_member(option_object, "ImportRotation", "Roll", "ImportRotationRoll"));
            option.import_uniform_scale =
                float_field(member_of(&option_object, "ImportUniformScale"), 1.0F);
            option.normal_import_method =
                int_field(member_of(&option_object, "NormalImportMethod"));
            option.normal_generation_method =
                int_field(member_of(&option_object, "NormalGenerationMethod"));
            option.transform_vertex_to_absolute =
                bool_field(member_of(&option_object, "bTransformVertexToAbsolute"));
            option.bake_pivot_in_vertex =
                bool_field(member_of(&option_object, "bBakePivotInVertex"));
            option.combine_to_single = bool_field(member_of(&option_object, "bCombineToSingle"));
            option.vertex_color_import_option =
                int_field(member_of(&option_object, "VertexColorImportOption"));
            const JsonValue* color = member_of(&option_object, "VertexOverrideColor");
            if (color != nullptr && color->kind == JsonValue::Kind::object) {
                option.vertex_override_color[0] =
                    static_cast<std::uint8_t>(int_field(color->find("R")));
                option.vertex_override_color[1] =
                    static_cast<std::uint8_t>(int_field(color->find("G")));
                option.vertex_override_color[2] =
                    static_cast<std::uint8_t>(int_field(color->find("B")));
                option.vertex_override_color[3] =
                    static_cast<std::uint8_t>(int_field(color->find("A")));
            }
            option.remove_degenerates = bool_field(member_of(&option_object, "bRemoveDegenerates"));
            option.build_reversed_index_buffer =
                bool_field(member_of(&option_object, "bBuildReversedIndexBuffer"));
            option.generate_lightmap_uvs =
                bool_field(member_of(&option_object, "bGenerateLightmapUVs"));
            option.one_convex_hull_per_ucx =
                bool_field(member_of(&option_object, "bOneConvexHullPerUCX"));
            option.auto_generate_collision =
                bool_field(member_of(&option_object, "bAutoGenerateCollision"));
            option.static_mesh_lod_group =
                string_field(member_of(&option_object, "StaticMeshLODGroup"));
            option.import_static_mesh_lods =
                bool_field(member_of(&option_object, "bImportStaticMeshLODs"));
            option.update_skeleton_reference_pose =
                bool_field(member_of(&option_object, "bUpdateSkeletonReferencePose"));
            /* Loader ignores bUseT0AsRefPose and hard-sets it false. */
            option.use_t0_as_ref_pose = false;
            option.preserve_smoothing_groups =
                bool_field(member_of(&option_object, "bPreserveSmoothingGroups"));
            option.keep_sections_separate =
                bool_field(member_of(&option_object, "bKeepSectionsSeparate"));
            option.import_meshes_in_bone_hierarchy =
                bool_field(member_of(&option_object, "bImportMeshesInBoneHierarchy"));
            option.import_morph_targets = bool_field(member_of(&option_object, "bImportMorph"));
            option.import_vertex_attributes =
                bool_field(member_of(&option_object, "bImportVertexAttributes"));
            const JsonValue* thresholds = member_of(&option_object, "OverlappingThresholds");
            if (thresholds != nullptr && thresholds->kind == JsonValue::Kind::object) {
                option.overlapping_thresholds[0] =
                    float_field(thresholds->find("ThresholdPosition"));
                option.overlapping_thresholds[1] =
                    float_field(thresholds->find("ThresholdTangentNormal"));
                option.overlapping_thresholds[2] = float_field(thresholds->find("ThresholdUV"));
                option.overlapping_thresholds[3] =
                    float_field(thresholds->find("MorphThresholdPosition"));
            }
            option.material_base_path = string_field(member_of(&option_object, "MaterialBasePath"));
            result.options.push_back(std::move(option));
        }
    }

    const JsonValue* meshes = member_of(&object, "MeshInfo");
    if (meshes != nullptr) {
        if (meshes->kind != JsonValue::Kind::array) {
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "MeshInfo must be an array", section));
        }
        for (const JsonValue& mesh_object : meshes->items) {
            if (mesh_object.kind != JsonValue::Kind::object) {
                return std::unexpected(fail(ErrorCategory::malformed_structure,
                                            "MeshInfo entry must be an object", section));
            }
            ValueResult<std::string> name = required_string(mesh_object, "Name", section);
            if (!name)
                return std::unexpected(name.error());
            ValueResult<std::string> unique = required_string(mesh_object, "UniqueId", section);
            if (!unique)
                return std::unexpected(unique.error());
            bool unique_ok = false;
            const std::uint64_t unique_id = parse_u64_text(*unique, unique_ok);
            if (!unique_ok) {
                return std::unexpected(fail(ErrorCategory::malformed_structure,
                                            "MeshInfo UniqueId is not a uint64", section));
            }
            FbxMeshInfo info;
            info.name = std::move(*name);
            info.unique_id = unique_id;
            info.import_attribute = bool_field(member_of(&mesh_object, "bImportAttribute"));
            info.option_name = string_field(member_of(&mesh_object, "OptionName"));
            info.is_skel_mesh = bool_field(member_of(&mesh_object, "bIsSkelMesh"));
            info.original_import_path = string_field(member_of(&mesh_object, "OriginalImportPath"));
            info.original_full_import_name =
                string_field(member_of(&mesh_object, "OriginalFullImportName"));
            info.override_path = bool_field(member_of(&mesh_object, "bOverridePath"));
            info.override_import_path = string_field(member_of(&mesh_object, "OverrideImportPath"));
            info.override_full_import_name =
                string_field(member_of(&mesh_object, "OverrideFullImportName"));
            info.pivot_node_uid = uint64_field(member_of(&mesh_object, "PivotNodeUid"));
            info.lod_group = string_field(member_of(&mesh_object, "LODGroup"));
            info.lod_level = int_field(member_of(&mesh_object, "LODLevel"));
            info.is_lod = bool_field(member_of(&mesh_object, "IsLod"));
            result.mesh_info.push_back(std::move(info));
        }
    }

    const JsonValue* hierarchy = member_of(&object, "Hierarchy");
    if (hierarchy != nullptr) {
        if (hierarchy->kind != JsonValue::Kind::array) {
            return std::unexpected(
                fail(ErrorCategory::malformed_structure, "Hierarchy must be an array", section));
        }
        for (const JsonValue& node_object : hierarchy->items) {
            if (node_object.kind != JsonValue::Kind::object) {
                return std::unexpected(fail(ErrorCategory::malformed_structure,
                                            "Hierarchy entry must be an object", section));
            }
            ValueResult<std::string> node_name = required_string(node_object, "NodeName", section);
            if (!node_name)
                return std::unexpected(node_name.error());
            ValueResult<std::string> unique = required_string(node_object, "UniqueId", section);
            if (!unique)
                return std::unexpected(unique.error());
            bool unique_ok = false;
            const std::uint64_t unique_id = parse_u64_text(*unique, unique_ok);
            if (!unique_ok) {
                return std::unexpected(fail(ErrorCategory::malformed_structure,
                                            "Hierarchy UniqueId is not a uint64", section));
            }
            FbxHierarchyNode node;
            node.node_name = std::move(*node_name);
            node.unique_id = unique_id;
            node.node_hierarchy_path = string_field(member_of(&node_object, "NodeHierarchyPath"));
            node.import_node = bool_field(member_of(&node_object, "bImportNode"));
            node.parent_unique_id = uint64_field(member_of(&node_object, "ParentUniqueId"));
            node.attribute_type = string_field(member_of(&node_object, "AttributeType"));
            node.attribute_unique_id = uint64_field(member_of(&node_object, "AttributeUniqueId"));
            const JsonValue* materials = member_of(&node_object, "Materials");
            if (materials != nullptr && materials->kind == JsonValue::Kind::array) {
                for (const JsonValue& material_object : materials->items) {
                    if (material_object.kind != JsonValue::Kind::object) {
                        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                                    "Material entry must be an object", section));
                    }
                    ValueResult<std::string> material_name =
                        required_string(material_object, "Name", section);
                    if (!material_name)
                        return std::unexpected(material_name.error());
                    ValueResult<std::string> material_unique =
                        required_string(material_object, "UniqueId", section);
                    if (!material_unique)
                        return std::unexpected(material_unique.error());
                    bool material_ok = false;
                    const std::uint64_t material_id = parse_u64_text(*material_unique, material_ok);
                    if (!material_ok) {
                        return std::unexpected(fail(ErrorCategory::malformed_structure,
                                                    "Material UniqueId is not a uint64", section));
                    }
                    FbxHierarchyMaterialInfo material;
                    material.name = std::move(*material_name);
                    material.hierarchy_path =
                        string_field(member_of(&material_object, "HierarchyPath"));
                    material.unique_id = material_id;
                    material.import_attribute =
                        bool_field(member_of(&material_object, "bImportAttribute"));
                    material.original_import_path =
                        string_field(member_of(&material_object, "OriginalImportPath"));
                    material.original_full_import_name =
                        string_field(member_of(&material_object, "OriginalFullImportName"));
                    material.override_path =
                        bool_field(member_of(&material_object, "bOverridePath"));
                    material.override_import_path =
                        string_field(member_of(&material_object, "OverrideImportPath"));
                    material.override_full_import_name =
                        string_field(member_of(&material_object, "OverrideFullImportName"));
                    node.materials.push_back(std::move(material));
                }
            }
            result.hierarchy.push_back(std::move(node));
        }
    }
    return result;
}

std::string encode_fbx_scene_import_json(const FbxSceneImportData& data) {
    std::string out = "[{";
    bool first = true;
    append_member(out, first, "bImportScene", quote_bool(data.import_scene));
    append_member(out, first, "bCreateFolderHierarchy", quote_bool(data.create_folder_hierarchy));
    append_member(out, first, "HierarchyType", quote_i32(data.hierarchy_type));
    append_member(out, first, "BluePrintFullName", quote_scalar(data.blueprint_full_name));
    append_member(out, first, "bForceFrontXAxis", quote_bool(data.force_front_x_axis));
    if (!data.options.empty()) {
        std::string options = "[";
        for (std::size_t index = 0; index < data.options.size(); ++index) {
            const FbxSceneImportOption& option = data.options[index];
            if (index != 0U)
                options.push_back(',');
            options.push_back('{');
            bool option_first = true;
            append_member(options, option_first, "OptionName", quote_scalar(option.option_name));
            append_member(options, option_first, "bImportScene", quote_bool(option.import_scene));
            append_member(options, option_first, "bImportMaterials",
                          quote_bool(option.import_materials));
            append_member(options, option_first, "bInvertNormalMap",
                          quote_bool(option.invert_normal_map));
            append_member(options, option_first, "bImportTextures",
                          quote_bool(option.import_textures));
            append_member(options, option_first, "bImportLOD", quote_bool(option.import_lod));
            append_member(options, option_first, "bUsedAsFullName",
                          quote_bool(option.used_as_full_name));
            append_member(options, option_first, "bConvertScene", quote_bool(option.convert_scene));
            append_member(options, option_first, "bForceFrontXAxis",
                          quote_bool(option.force_front_x_axis));
            append_member(options, option_first, "bConvertSceneUnit",
                          quote_bool(option.convert_scene_unit));
            append_member(options, option_first, "bRemoveNameSpace",
                          quote_bool(option.remove_name_space));
            append_member(options, option_first, "ImportTranslation",
                          "{\"X\":" + quote_float(option.import_translation[0]) +
                              ",\"Y\":" + quote_float(option.import_translation[1]) +
                              ",\"Z\":" + quote_float(option.import_translation[2]) + "}");
            append_member(options, option_first, "ImportRotation",
                          "{\"Pitch\":" + quote_float(option.import_rotation[0]) +
                              ",\"Yaw\":" + quote_float(option.import_rotation[1]) +
                              ",\"Roll\":" + quote_float(option.import_rotation[2]) + "}");
            append_member(options, option_first, "ImportUniformScale",
                          quote_float(option.import_uniform_scale));
            append_member(options, option_first, "NormalImportMethod",
                          quote_i32(option.normal_import_method));
            append_member(options, option_first, "NormalGenerationMethod",
                          quote_i32(option.normal_generation_method));
            append_member(options, option_first, "bTransformVertexToAbsolute",
                          quote_bool(option.transform_vertex_to_absolute));
            append_member(options, option_first, "bBakePivotInVertex",
                          quote_bool(option.bake_pivot_in_vertex));
            append_member(options, option_first, "bCombineToSingle",
                          quote_bool(option.combine_to_single));
            append_member(options, option_first, "VertexColorImportOption",
                          quote_i32(option.vertex_color_import_option));
            append_member(options, option_first, "VertexOverrideColor",
                          "{\"R\":" + quote_i32(option.vertex_override_color[0]) +
                              ",\"G\":" + quote_i32(option.vertex_override_color[1]) +
                              ",\"B\":" + quote_i32(option.vertex_override_color[2]) +
                              ",\"A\":" + quote_i32(option.vertex_override_color[3]) + "}");
            append_member(options, option_first, "bRemoveDegenerates",
                          quote_bool(option.remove_degenerates));
            append_member(options, option_first, "bBuildReversedIndexBuffer",
                          quote_bool(option.build_reversed_index_buffer));
            append_member(options, option_first, "bGenerateLightmapUVs",
                          quote_bool(option.generate_lightmap_uvs));
            append_member(options, option_first, "bOneConvexHullPerUCX",
                          quote_bool(option.one_convex_hull_per_ucx));
            append_member(options, option_first, "bAutoGenerateCollision",
                          quote_bool(option.auto_generate_collision));
            append_member(options, option_first, "StaticMeshLODGroup",
                          quote_scalar(option.static_mesh_lod_group));
            append_member(options, option_first, "bImportStaticMeshLODs",
                          quote_bool(option.import_static_mesh_lods));
            append_member(options, option_first, "bUpdateSkeletonReferencePose",
                          quote_bool(option.update_skeleton_reference_pose));
            append_member(options, option_first, "bUseT0AsRefPose",
                          quote_bool(option.use_t0_as_ref_pose));
            append_member(options, option_first, "bPreserveSmoothingGroups",
                          quote_bool(option.preserve_smoothing_groups));
            append_member(options, option_first, "bKeepSectionsSeparate",
                          quote_bool(option.keep_sections_separate));
            append_member(options, option_first, "bImportMeshesInBoneHierarchy",
                          quote_bool(option.import_meshes_in_bone_hierarchy));
            append_member(options, option_first, "bImportMorph",
                          quote_bool(option.import_morph_targets));
            append_member(options, option_first, "bImportVertexAttributes",
                          quote_bool(option.import_vertex_attributes));
            append_member(
                options, option_first, "OverlappingThresholds",
                "{\"ThresholdPosition\":" + quote_float(option.overlapping_thresholds[0]) +
                    ",\"ThresholdTangentNormal\":" + quote_float(option.overlapping_thresholds[1]) +
                    ",\"ThresholdUV\":" + quote_float(option.overlapping_thresholds[2]) +
                    ",\"MorphThresholdPosition\":" + quote_float(option.overlapping_thresholds[3]) +
                    "}");
            append_member(options, option_first, "MaterialBasePath",
                          quote_scalar(option.material_base_path));
            options.push_back('}');
        }
        options.push_back(']');
        append_member(out, first, "FbxOptions", options);
    }
    if (!data.mesh_info.empty()) {
        std::string meshes = "[";
        for (std::size_t index = 0; index < data.mesh_info.size(); ++index) {
            const FbxMeshInfo& info = data.mesh_info[index];
            if (index != 0U)
                meshes.push_back(',');
            meshes.push_back('{');
            bool mesh_first = true;
            append_member(meshes, mesh_first, "Name", quote_scalar(info.name));
            append_member(meshes, mesh_first, "UniqueId", quote_u64(info.unique_id));
            append_member(meshes, mesh_first, "bImportAttribute",
                          quote_bool(info.import_attribute));
            append_member(meshes, mesh_first, "OptionName", quote_scalar(info.option_name));
            append_member(meshes, mesh_first, "bIsSkelMesh", quote_bool(info.is_skel_mesh));
            append_member(meshes, mesh_first, "OriginalImportPath",
                          quote_scalar(info.original_import_path));
            append_member(meshes, mesh_first, "OriginalFullImportName",
                          quote_scalar(info.original_full_import_name));
            append_member(meshes, mesh_first, "bOverridePath", quote_bool(info.override_path));
            append_member(meshes, mesh_first, "OverrideImportPath",
                          quote_scalar(info.override_import_path));
            append_member(meshes, mesh_first, "OverrideFullImportName",
                          quote_scalar(info.override_full_import_name));
            append_member(meshes, mesh_first, "PivotNodeUid", quote_u64(info.pivot_node_uid));
            append_member(meshes, mesh_first, "LODGroup", quote_scalar(info.lod_group));
            append_member(meshes, mesh_first, "LODLevel", quote_i32(info.lod_level));
            append_member(meshes, mesh_first, "IsLod", quote_bool(info.is_lod));
            meshes.push_back('}');
        }
        meshes.push_back(']');
        append_member(out, first, "MeshInfo", meshes);
    }
    if (!data.hierarchy.empty()) {
        std::string nodes = "[";
        for (std::size_t index = 0; index < data.hierarchy.size(); ++index) {
            const FbxHierarchyNode& node = data.hierarchy[index];
            if (index != 0U)
                nodes.push_back(',');
            nodes.push_back('{');
            bool node_first = true;
            append_member(nodes, node_first, "NodeName", quote_scalar(node.node_name));
            append_member(nodes, node_first, "UniqueId", quote_u64(node.unique_id));
            append_member(nodes, node_first, "NodeHierarchyPath",
                          quote_scalar(node.node_hierarchy_path));
            append_member(nodes, node_first, "bImportNode", quote_bool(node.import_node));
            append_member(nodes, node_first, "ParentUniqueId", quote_u64(node.parent_unique_id));
            append_member(nodes, node_first, "AttributeType", quote_scalar(node.attribute_type));
            append_member(nodes, node_first, "AttributeUniqueId",
                          quote_u64(node.attribute_unique_id));
            std::string materials = "[";
            for (std::size_t material_index = 0; material_index < node.materials.size();
                 ++material_index) {
                const FbxHierarchyMaterialInfo& material = node.materials[material_index];
                if (material_index != 0U)
                    materials.push_back(',');
                materials.push_back('{');
                bool material_first = true;
                append_member(materials, material_first, "Name", quote_scalar(material.name));
                append_member(materials, material_first, "HierarchyPath",
                              quote_scalar(material.hierarchy_path));
                append_member(materials, material_first, "UniqueId", quote_u64(material.unique_id));
                append_member(materials, material_first, "bImportAttribute",
                              quote_bool(material.import_attribute));
                append_member(materials, material_first, "OriginalImportPath",
                              quote_scalar(material.original_import_path));
                append_member(materials, material_first, "OriginalFullImportName",
                              quote_scalar(material.original_full_import_name));
                append_member(materials, material_first, "bOverridePath",
                              quote_bool(material.override_path));
                append_member(materials, material_first, "OverrideImportPath",
                              quote_scalar(material.override_import_path));
                append_member(materials, material_first, "OverrideFullImportName",
                              quote_scalar(material.override_full_import_name));
                materials.push_back('}');
            }
            materials.push_back(']');
            append_member(nodes, node_first, "Materials", materials);
            nodes.push_back('}');
        }
        nodes.push_back(']');
        append_member(out, first, "Hierarchy", nodes);
    }
    out += "}]";
    return out;
}

} // namespace libuasset
