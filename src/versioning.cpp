#include "versioning.h"

#include <algorithm>
#include <limits>

namespace libuasset {

namespace {

constexpr std::uint32_t kHistoricalZeroOffsetRaw = 0x000000F7U;
constexpr std::uint32_t kHistoricalZeroOffsetRepaired = 0xFFFFFFF7U;
constexpr std::uint32_t kLowByteMask = 0xFFU;
constexpr std::uint32_t kPackedOffsetMask = 0x7FFFFFU;
constexpr std::uint32_t kPackedOffsetAllOnesHigh = 0xFFFFFFU;
constexpr std::int32_t kPackableLegacyMinimum = -256;
constexpr std::int32_t kPackableLegacyMaximum = -1;
constexpr std::uint32_t kPackedMarkerBit = 0x80000000U;
constexpr unsigned int kPackedOffsetShift = 8U;

bool is_guid_less(const CustomVersionEntry& left, const CustomVersionEntry& right) noexcept {
    return compare_guid(left.key, right.key) < 0;
}

} // namespace

const CustomVersionEntry* CustomVersionContainer::find(const Guid& key) const noexcept {
    for (const CustomVersionEntry& entry : entries_) {
        if (entry.key == key) {
            return &entry;
        }
    }
    return nullptr;
}

std::optional<std::int32_t> CustomVersionContainer::version(const Guid& key) const noexcept {
    const CustomVersionEntry* entry = find(key);
    if (entry == nullptr) {
        return std::nullopt;
    }
    return entry->version;
}

void CustomVersionContainer::set(const Guid& key, std::int32_t version) {
    for (CustomVersionEntry& entry : entries_) {
        if (entry.key == key) {
            entry.version = version;
            return;
        }
    }
    CustomVersionEntry added;
    added.key = key;
    added.version = version;
    entries_.push_back(added);
}

void CustomVersionContainer::add(CustomVersionEntry entry) { entries_.push_back(std::move(entry)); }

std::vector<CustomVersionEntry> CustomVersionContainer::sorted_entries() const {
    std::vector<CustomVersionEntry> sorted = entries_;
    std::stable_sort(sorted.begin(), sorted.end(), is_guid_less);
    return sorted;
}

Status CustomVersionContainer::read(BinaryReader& reader, std::int32_t legacy_file_version,
                                    const ParseLimits& limits) {
    entries_.clear();
    if (legacy_file_version == -1) {
        return {};
    }
    if (legacy_file_version > -2) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Custom version container is not present for legacy version " +
                std::to_string(legacy_file_version),
            "custom-versions", reader.position()));
    }
    std::int32_t count = 0;
    const Status count_status = reader.read_i32(count);
    if (!count_status) {
        return std::unexpected(count_status.error());
    }
    if (count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Custom version count is negative",
                                          "custom-versions", reader.position() - 4));
    }
    if (static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Custom version count exceeds configured limit",
                                          "custom-versions", reader.position() - 4));
    }
    const std::uint64_t count_u = static_cast<std::uint64_t>(count);
    if (legacy_file_version <= -6) {
        if (count_u > reader.remaining() / 20U) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Custom version entries exceed remaining input",
                                              "custom-versions", reader.position()));
        }
        entries_.reserve(static_cast<std::size_t>(count));
        for (std::int32_t index = 0; index < count; ++index) {
            CustomVersionEntry entry;
            Status status = reader.read_guid(entry.key);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = reader.read_i32(entry.version);
            if (!status) {
                return std::unexpected(status.error());
            }
            entries_.push_back(std::move(entry));
        }
        return {};
    }
    if (legacy_file_version == -2) {
        if (count_u > reader.remaining() / 8U) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Custom version entries exceed remaining input",
                                              "custom-versions", reader.position()));
        }
        entries_.reserve(static_cast<std::size_t>(count));
        for (std::int32_t index = 0; index < count; ++index) {
            std::uint32_t tag = 0;
            std::int32_t version = 0;
            Status status = reader.read_u32(tag);
            if (!status) {
                return std::unexpected(status.error());
            }
            status = reader.read_i32(version);
            if (!status) {
                return std::unexpected(status.error());
            }
            CustomVersionEntry entry;
            entry.key = Guid{0, 0, 0, tag};
            entry.version = version;
            entries_.push_back(std::move(entry));
        }
        return {};
    }
    // Legacy -3..-5: GUID + int32 + friendly-name FString.
    entries_.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        CustomVersionEntry entry;
        Status status = reader.read_guid(entry.key);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = reader.read_i32(entry.version);
        if (!status) {
            return std::unexpected(status.error());
        }
        ValueResult<FString> friendly = reader.read_fstring(limits);
        if (!friendly) {
            return std::unexpected(friendly.error());
        }
        entry.friendly_name = std::move(*friendly);
        entry.has_friendly_name = true;
        entries_.push_back(std::move(entry));
    }
    return {};
}

Status CustomVersionContainer::write(BinaryWriter& writer,
                                     std::int32_t legacy_file_version) const {
    if (legacy_file_version == -1) {
        return {};
    }
    if (legacy_file_version > -2) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Cannot serialize custom versions for legacy version " +
                                              std::to_string(legacy_file_version)));
    }
    const std::vector<CustomVersionEntry> sorted = sorted_entries();
    if (sorted.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Too many custom version entries"));
    }
    writer.write_i32(static_cast<std::int32_t>(sorted.size()));
    if (legacy_file_version <= -6) {
        for (const CustomVersionEntry& entry : sorted) {
            writer.write_guid(entry.key);
            writer.write_i32(entry.version);
        }
        return {};
    }
    if (legacy_file_version == -2) {
        for (const CustomVersionEntry& entry : sorted) {
            if (entry.key.a != 0 || entry.key.b != 0 || entry.key.c != 0) {
                return std::unexpected(make_error(
                    ErrorCategory::invalid_argument,
                    "Legacy -2 custom versions require GUID key with zero A/B/C words"));
            }
            writer.write_u32(entry.key.d);
            writer.write_i32(entry.version);
        }
        return {};
    }
    for (const CustomVersionEntry& entry : sorted) {
        writer.write_guid(entry.key);
        writer.write_i32(entry.version);
        const FString friendly =
            entry.has_friendly_name ? entry.friendly_name : FString::empty();
        const Status status = writer.write_fstring(friendly);
        if (!status) {
            return status;
        }
    }
    return {};
}

ValueResult<LegacyFileVersionUnpacked> unpack_legacy_file_version(std::int32_t raw_value) {
    LegacyFileVersionUnpacked result;
    std::uint32_t raw = static_cast<std::uint32_t>(raw_value);
    if (raw == kHistoricalZeroOffsetRaw) {
        // Historical zero-offset repair from Specifications/02-Package-Layout.md
        // section 5.1.
        raw = kHistoricalZeroOffsetRepaired;
    }
    if (static_cast<std::int32_t>(raw) >= 0) {
        result.legacy_file_version = static_cast<std::int32_t>(raw);
        result.offset_table_offset = 0;
        result.had_packed_offset = false;
        return result;
    }
    const std::uint32_t low_byte = raw & kLowByteMask;
    const std::uint32_t offset_bits = (raw >> kPackedOffsetShift) & kPackedOffsetMask;
    const bool all_ones_offset =
        (raw >> kPackedOffsetShift) == kPackedOffsetAllOnesHigh || offset_bits == kPackedOffsetMask;
    result.legacy_file_version = static_cast<std::int32_t>(static_cast<std::int8_t>(low_byte));
    if (all_ones_offset) {
        result.offset_table_offset = 0;
        result.had_packed_offset = false;
    } else {
        result.offset_table_offset = static_cast<std::int64_t>(offset_bits);
        result.had_packed_offset = offset_bits != 0;
    }
    return result;
}

ValueResult<std::int32_t> pack_legacy_file_version(std::int32_t legacy_file_version,
                                                   std::int64_t offset_table_offset) {
    if (offset_table_offset == 0) {
        return legacy_file_version;
    }
    if (legacy_file_version < kPackableLegacyMinimum ||
        legacy_file_version > kPackableLegacyMaximum) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "Packed offset-table location requires legacy file version in [-256, -1]"));
    }
    if (offset_table_offset < 0 || offset_table_offset >= kPackedOffsetMask) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "Offset-table location must be in [0, 0x7FFFFF) to fit packed encoding"));
    }
    const std::uint32_t packed =
        kPackedMarkerBit |
        (static_cast<std::uint32_t>(offset_table_offset) << kPackedOffsetShift) |
        static_cast<std::uint32_t>(legacy_file_version & kLowByteMask);
    return static_cast<std::int32_t>(packed);
}

const std::vector<RegisteredCustomVersion>& registered_custom_versions() {
    static const std::vector<RegisteredCustomVersion> registered = {
        {kCoreObjectVersionKey, "FCoreObjectVersion", custom_version::kCoreFProperties, true},
        {kEditorObjectVersionKey, "FEditorObjectVersion", 0, false},
        {kFortniteMainBranchObjectVersionKey, "FFortniteMainBranchObjectVersion",
         custom_version::kFortniteMainLatest, true},
        {kReleaseObjectVersionKey, "FReleaseObjectVersion", 0, false},
        {kBlueprintsObjectVersionKey, "FBlueprintsObjectVersion", 0, false},
        {kFortniteReleaseBranchCustomObjectVersionKey, "FFortniteReleaseBranchCustomObjectVersion",
         0, false},
    };
    return registered;
}

Status validate_custom_version_container(const CustomVersionContainer& container,
                                         Diagnostics& diagnostics) {
    for (const CustomVersionEntry& entry : container.entries()) {
        const RegisteredCustomVersion* matched = nullptr;
        for (const RegisteredCustomVersion& registered : registered_custom_versions()) {
            if (registered.key == entry.key) {
                matched = &registered;
                break;
            }
        }
        if (matched == nullptr) {
            diagnostics.warning(ErrorCategory::none,
                                "Unknown custom version GUID " + entry.key.to_string() +
                                    " version " + std::to_string(entry.version),
                                "custom-versions");
            continue;
        }
        if (matched->has_latest_supported) {
            if (entry.version < 0) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    std::string("Custom version ") + matched->name + " has negative value " +
                        std::to_string(entry.version),
                    "custom-versions"));
            }
            if (entry.version > matched->latest_supported) {
                return std::unexpected(make_error(
                    ErrorCategory::unsupported_version,
                    std::string("Custom version ") + matched->name + " is " +
                        std::to_string(entry.version) + ", newer than supported " +
                        std::to_string(matched->latest_supported),
                    "custom-versions"));
            }
        }
    }
    return {};
}

bool VersionView::custom_at_least(const Guid& key, std::int32_t threshold) const noexcept {
    const std::optional<std::int32_t> value = custom_version(key);
    return value.has_value() && *value >= threshold;
}

bool VersionView::field_path_owner_serialized() const noexcept {
    return custom_at_least(kFortniteMainBranchObjectVersionKey,
                           custom_version::kFortniteMainFieldPathOwnerSerialization) ||
           custom_at_least(kReleaseObjectVersionKey,
                           custom_version::kReleaseFieldPathOwnerSerialization);
}

bool VersionView::soft_object_path_utf8_subpaths() const noexcept {
    return custom_at_least(kFortniteMainBranchObjectVersionKey,
                           custom_version::kFortniteMainSoftObjectPathUtf8SubPaths);
}

bool VersionView::soft_object_path_trailing_nuls_maintained() const noexcept {
    return custom_at_least(kFortniteMainBranchObjectVersionKey,
                           custom_version::kFortniteMainSoftObjectPathTrailingNulsMaintained);
}

bool VersionView::add_dev_notes_to_ftext() const noexcept {
    return custom_at_least(kFortniteMainBranchObjectVersionKey,
                           custom_version::kFortniteMainAddDevNotesToFText);
}

std::int32_t VersionView::delegate_payload_version() const noexcept {
    const std::optional<std::int32_t> value =
        custom_version(kFortniteMainBranchObjectVersionKey);
    if (!value.has_value()) {
        return 0;
    }
    return *value;
}

} // namespace libuasset
