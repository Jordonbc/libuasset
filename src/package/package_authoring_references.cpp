// SPDX-License-Identifier: MPL-2.0

#include "package/package_authoring_references.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/package_format_constants.h"
#include "objects/object_payload_proof.h"
#include "package/package_object_class.h"
#include "property/object_flags_private.h"
#include "property/object_property_frame.h"
#include "property/properties.h"
#include "property/property_values.h"
#include "property/tagged_stream_writer.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "reference-remap";

/** Builds a preservation error for remap preconditions. */
Error preservation_error(std::string message) {
    Error error = make_error(ErrorCategory::preservation, std::move(message), GSection);
    error.no_output = true;
    return error;
}

/** Builds a malformed error for a bad supplied mapping. */
Error mapping_error(std::string message) {
    return make_error(ErrorCategory::invalid_argument, std::move(message), GSection);
}

/** Remaps one NameRef, failing when the old index was removed. */
Status remap_name_ref(const PackageReferenceMaps& maps, NameRef& reference, bool& changed) {
    if (reference.index < 0 || static_cast<std::size_t>(reference.index) >= maps.names.size()) {
        return std::unexpected(mapping_error("Name index is outside the old name table"));
    }
    const std::int32_t mapped = maps.names[static_cast<std::size_t>(reference.index)];
    if (mapped < 0) {
        return std::unexpected(
            preservation_error("A referenced name entry was removed (old index " +
                               std::to_string(reference.index) + ")"));
    }
    if (mapped != reference.index) {
        reference.index = mapped;
        changed = true;
    }
    return {};
}

/** True when an import target is a known native engine class dependency. */
bool is_native_import_target(const Package& package, std::size_t import_index) {
    if (import_index >= package.imports.size()) {
        return false;
    }
    const ImportEntry& entry = package.imports[import_index];
    const ValueResult<std::string> class_package = package.names.resolve_utf8(entry.class_package);
    if (!class_package) {
        return false;
    }
    return package_ascii_name_equal(*class_package, "/Script/CoreUObject") ||
           package_ascii_name_equal(*class_package, "/Script/Engine");
}

/** True when a reference target is eligible for DependsMap per spec 09 §3.2. */
bool is_dependency_eligible(const Package& package, std::int32_t raw) {
    if (raw > 0) {
        return true;
    }
    const std::int64_t index = -static_cast<std::int64_t>(raw) - 1;
    if (index < 0) {
        return false;
    }
    return !is_native_import_target(package, static_cast<std::size_t>(index));
}

/** Remaps one signed package index using export/import maps. */
Status remap_package_index(const PackageReferenceMaps& maps, std::int32_t& raw, bool& changed) {
    if (raw == 0) {
        return {};
    }
    if (raw > 0) {
        const std::size_t old_index = static_cast<std::size_t>(raw - 1);
        if (old_index >= maps.exports.size()) {
            return std::unexpected(
                mapping_error("Export package index is outside the old export table"));
        }
        const std::int32_t mapped = maps.exports[old_index];
        if (mapped < 0) {
            return std::unexpected(preservation_error("A referenced export was removed"));
        }
        const std::int32_t next = mapped + 1;
        if (next != raw) {
            raw = next;
            changed = true;
        }
        return {};
    }
    const std::int64_t old_index = -static_cast<std::int64_t>(raw) - 1;
    if (old_index < 0 || static_cast<std::size_t>(old_index) >= maps.imports.size()) {
        return std::unexpected(
            mapping_error("Import package index is outside the old import table"));
    }
    const std::int32_t mapped = maps.imports[static_cast<std::size_t>(old_index)];
    if (mapped < 0) {
        return std::unexpected(preservation_error("A referenced import was removed"));
    }
    const std::int32_t next = -mapped - 1;
    if (next != raw) {
        raw = next;
        changed = true;
    }
    return {};
}

/** Remaps a soft object path stored as structure fields. */
Status remap_soft_path(const PackageReferenceMaps& maps, SoftObjectPath& path, bool& changed) {
    switch (path.variant) {
    case SoftObjectPath::Variant::modern_direct: {
        const Status package = remap_name_ref(maps, path.package_name, changed);
        if (!package) {
            return package;
        }
        return remap_name_ref(maps, path.asset_name, changed);
    }
    case SoftObjectPath::Variant::legacy_fname_fstring:
        return remap_name_ref(maps, path.legacy_asset_path, changed);
    case SoftObjectPath::Variant::legacy_fstring_only:
        return {};
    }
    return {};
}

/** Remaps one bit array whose bit positions are old table indices. */
Status remap_bit_array(const std::vector<std::int32_t>& index_map, BitArray& bits,
                       std::int32_t new_count) {
    BitArray next;
    next.num_bits = new_count;
    const std::size_t words =
        (static_cast<std::size_t>(new_count) + kBitArrayWordMask) / kBitArrayWordBits;
    next.words.assign(words, 0U);
    for (std::int32_t bit = 0; bit < bits.num_bits; ++bit) {
        if (!bits.get(bit) || static_cast<std::size_t>(bit) >= index_map.size()) {
            continue;
        }
        const std::int32_t mapped = index_map[static_cast<std::size_t>(bit)];
        if (mapped < 0 || mapped >= new_count) {
            continue;
        }
        next.words[static_cast<std::size_t>(mapped) / kBitArrayWordBits] |=
            1U << (static_cast<unsigned>(mapped) & kBitArrayWordMask);
    }
    bits = std::move(next);
    return {};
}

/** Rewrites the package header model using the supplied maps. */
Status remap_package_header(Package& package, const PackageReferenceMaps& maps,
                            bool mark_modified_rows = false) {
    bool ignored = false;
    for (std::size_t index = 0; index < package.imports.size(); ++index) {
        ImportEntry& entry = package.imports[index];
        Status status = remap_name_ref(maps, entry.class_package, ignored);
        if (!status) {
            return status;
        }
        status = remap_name_ref(maps, entry.class_name, ignored);
        if (!status) {
            return status;
        }
        status = remap_name_ref(maps, entry.object_name, ignored);
        if (!status) {
            return status;
        }
        if (entry.has_package_name) {
            status = remap_name_ref(maps, entry.package_name, ignored);
            if (!status) {
                return status;
            }
        }
        status = remap_package_index(maps, entry.outer_index, ignored);
        if (!status) {
            return status;
        }
    }
    for (std::size_t index = 0; index < package.exports.size(); ++index) {
        ExportEntry& entry = package.exports[index];
        for (std::int32_t* reference :
             {&entry.class_index, &entry.super_index, &entry.template_index, &entry.outer_index}) {
            const Status status = remap_package_index(maps, *reference, ignored);
            if (!status) {
                return status;
            }
        }
        const Status name = remap_name_ref(maps, entry.object_name, ignored);
        if (!name) {
            return name;
        }
    }
    for (std::vector<std::int32_t>& row : package.depends_map.export_dependencies) {
        for (std::int32_t& dependency : row) {
            const Status status = remap_package_index(maps, dependency, ignored);
            if (!status) {
                return status;
            }
        }
        if (maps.has_removals) {
            std::vector<std::int32_t> deduplicated;
            for (std::int32_t value : row) {
                if (std::find(deduplicated.begin(), deduplicated.end(), value) ==
                    deduplicated.end()) {
                    deduplicated.push_back(value);
                }
            }
            row = std::move(deduplicated);
        }
    }
    for (std::int32_t& dependency : package.preload_dependencies) {
        const Status status = remap_package_index(maps, dependency, ignored);
        if (!status) {
            return status;
        }
    }
    for (SoftObjectPath& path : package.soft_object_paths.entries) {
        const Status status = remap_soft_path(maps, path, ignored);
        if (!status) {
            return status;
        }
    }
    for (NameRef& reference : package.soft_package_references.references) {
        const Status status = remap_name_ref(maps, reference, ignored);
        if (!status) {
            return status;
        }
    }
    for (SearchableNameEntry& entry : package.searchable_names.entries) {
        Status status = remap_package_index(maps, entry.package_index, ignored);
        if (!status) {
            return status;
        }
        for (NameRef& name : entry.names) {
            status = remap_name_ref(maps, name, ignored);
            if (!status) {
                return status;
            }
        }
    }
    for (MetadataObjectEntry& entry : package.metadata.object_entries) {
        Status status = remap_soft_path(maps, entry.object_path, ignored);
        if (!status) {
            return status;
        }
        if (entry.soft_object_path_index >= 0) {
            if (static_cast<std::size_t>(entry.soft_object_path_index) >= maps.soft_paths.size()) {
                return std::unexpected(mapping_error("Metadata soft path index is out of range"));
            }
            const std::int32_t mapped =
                maps.soft_paths[static_cast<std::size_t>(entry.soft_object_path_index)];
            if (mapped < 0) {
                return std::unexpected(
                    preservation_error("A metadata indexed soft path was removed"));
            }
            entry.soft_object_path_index = mapped;
        }
        for (MetadataTag& tag : entry.tags) {
            status = remap_name_ref(maps, tag.key, ignored);
            if (!status) {
                return status;
            }
        }
    }
    for (MetadataRootEntry& entry : package.metadata.root_entries) {
        const Status status = remap_name_ref(maps, entry.key, ignored);
        if (!status) {
            return status;
        }
    }
    for (ImportTypeHierarchyEntry& entry : package.import_type_hierarchies.entries) {
        Status status = remap_package_index(maps, entry.package_index, ignored);
        if (!status) {
            return status;
        }
        for (TypeResource& resource : entry.super_types) {
            for (NameRef* reference : {&resource.type_name, &resource.package_name,
                                       &resource.class_name, &resource.class_package_name}) {
                status = remap_name_ref(maps, *reference, ignored);
                if (!status) {
                    return status;
                }
            }
        }
    }
    RegistryDependencyData& dependency = package.asset_registry.dependency;
    if (dependency.present) {
        BitArray& imports = dependency.import_used_in_game;
        BitArray& soft = dependency.soft_package_used_in_game;
        const std::int32_t new_import_count = static_cast<std::int32_t>(package.imports.size());
        const std::int32_t new_soft_count =
            static_cast<std::int32_t>(package.soft_package_references.references.size());
        // Registry dependency bitsets track imports and soft package references.
        const Status import_bits = remap_bit_array(maps.imports, imports, new_import_count);
        if (!import_bits) {
            return import_bits;
        }
        // Soft-package bits are positionally aligned to soft package references,
        // not to the soft object path table. Preserve existing bits without
        // clearing valid state and extend to the new reference count.
        const std::int32_t old_soft_bits = soft.num_bits;
        std::vector<std::int32_t> soft_identity(
            static_cast<std::size_t>(std::max(0, old_soft_bits)));
        for (std::int32_t index = 0; index < old_soft_bits; ++index) {
            soft_identity[static_cast<std::size_t>(index)] = index;
        }
        const Status soft_bits = remap_bit_array(soft_identity, soft, new_soft_count);
        if (!soft_bits) {
            return soft_bits;
        }
        for (ExtraPackageDependency& extra : dependency.extra_package_dependencies) {
            const Status status = remap_name_ref(maps, extra.name, ignored);
            if (!status) {
                return status;
            }
        }
    }
    if (mark_modified_rows && package.reconstruction.present &&
        package.reconstruction.export_rows.size() == package.exports.size()) {
        for (ExportRowProvenance& row : package.reconstruction.export_rows) {
            if (row.origin == ExportRowOrigin::original) {
                row.origin = ExportRowOrigin::modified;
            }
        }
    }
    package.modified = true;
    return {};
}

/** Returns the raw signed word value at a byte offset. */
std::int32_t read_word(std::span<const std::uint8_t> bytes, std::size_t offset, bool swapped) {
    BinaryReader reader(bytes, swapped);
    std::int32_t value = 0;
    (void)reader.seek(offset);
    (void)reader.read_i32(value);
    return value;
}

/** Writes a raw signed word at a byte offset. */
void write_word(std::span<std::uint8_t> bytes, std::size_t offset, std::int32_t value,
                bool swapped) {
    BinaryWriter writer(swapped);
    writer.write_i32(value);
    const std::vector<std::uint8_t> encoded = writer.bytes();
    std::copy(encoded.begin(), encoded.end(), bytes.begin() + static_cast<std::ptrdiff_t>(offset));
}

/** Reads one NameRef from bytes at offset. */
NameRef read_name_ref_at(std::span<const std::uint8_t> bytes, std::size_t offset, bool swapped) {
    NameRef reference;
    reference.index = read_word(bytes, offset, swapped);
    reference.number = read_word(bytes, offset + sizeof(std::int32_t), swapped);
    return reference;
}

/** Writes one NameRef into bytes at offset. */
void write_name_ref_at(std::span<std::uint8_t> bytes, std::size_t offset, const NameRef& reference,
                       bool swapped) {
    write_word(bytes, offset, reference.index, swapped);
    write_word(bytes, offset + sizeof(std::int32_t), reference.number, swapped);
}

/** Deep-copies and remaps a modern type-name tree, propagating mapping errors. */
Status remap_type_tree(const PackageReferenceMaps& maps, const TypeNameNode& node, bool& changed,
                       TypeNameNode& out) {
    out = node;
    out.name_text.clear();
    Status status = remap_name_ref(maps, out.name, changed);
    if (!status) {
        return status;
    }
    out.inner_count = static_cast<std::int32_t>(out.children.size());
    for (TypeNameNode& child : out.children) {
        TypeNameNode mapped;
        status = remap_type_tree(maps, child, changed, mapped);
        if (!status) {
            return status;
        }
        child = std::move(mapped);
    }
    return {};
}

/** Builds a tag descriptor from a source tag with remapped names, propagating errors. */
Status build_descriptor(const PackageReferenceMaps& maps, const TaggedPropertyTag& tag,
                        bool& names_changed, PropertyTagDescriptor& descriptor) {
    descriptor = PropertyTagDescriptor{};
    descriptor.name = tag.name;
    Status status = remap_name_ref(maps, descriptor.name, names_changed);
    if (!status) {
        return status;
    }
    if (tag.modern) {
        status =
            remap_type_tree(maps, tag.type_tree.empty() ? TypeNameNode{} : tag.type_tree.front(),
                            names_changed, descriptor.type_tree);
        if (!status) {
            return status;
        }
    } else {
        descriptor.legacy_type = tag.legacy_type;
        status = remap_name_ref(maps, descriptor.legacy_type, names_changed);
        if (!status) {
            return status;
        }
        if (tag.has_legacy_inner_type) {
            descriptor.legacy_inner_type = tag.legacy_inner_type;
            status = remap_name_ref(maps, descriptor.legacy_inner_type, names_changed);
            if (!status) {
                return status;
            }
        }
        if (tag.has_legacy_value_type) {
            descriptor.legacy_value_type = tag.legacy_value_type;
            status = remap_name_ref(maps, descriptor.legacy_value_type, names_changed);
            if (!status) {
                return status;
            }
        }
        if (tag.has_legacy_struct_name) {
            descriptor.legacy_struct_name = tag.legacy_struct_name;
            status = remap_name_ref(maps, descriptor.legacy_struct_name, names_changed);
            if (!status) {
                return status;
            }
        }
        descriptor.legacy_struct_guid = tag.legacy_struct_guid;
        if (tag.has_legacy_enum_name) {
            descriptor.legacy_enum_name = tag.legacy_enum_name;
            status = remap_name_ref(maps, descriptor.legacy_enum_name, names_changed);
            if (!status) {
                return status;
            }
        }
    }
    descriptor.flags = tag.flags;
    descriptor.has_array_index = tag.has_array_index;
    descriptor.array_index = tag.array_index;
    descriptor.has_property_guid = tag.has_property_guid;
    descriptor.property_guid = tag.property_guid;
    descriptor.has_extensions = tag.has_extensions;
    descriptor.extension_mask = tag.extension_mask;
    descriptor.overridden_property_operation =
        tag.has_overridable_information ? tag.overridden_property_operation : 0U;
    descriptor.experimental_overridable_logic = tag.experimental_overridable_logic;
    descriptor.experimental_external_objects = tag.experimental_external_objects;
    descriptor.binary_or_native_serialize = tag.has_binary_or_native_serialize;
    descriptor.bool_true = tag.bool_true;
    descriptor.skipped_serialize = tag.skipped_serialize;
    return {};
}

/** True when old/new soft-path storage changes inline/indexed representation. */
bool soft_path_storage_changes(const Package& old_package, const Package& package) {
    return old_package.soft_object_paths.entries.size() != package.soft_object_paths.entries.size();
}

/** Rewrites the bytes of one decoded tag value according to typed node offsets. */
Status rewrite_tag_value(const Package& old_package, const Package& package,
                         const PackageReferenceMaps& maps, const TaggedPropertyTag& tag,
                         std::span<const std::uint8_t> old_value, bool names_change,
                         std::optional<SoftObjectPath>& out_path,
                         std::vector<std::uint8_t>& value) {
    value.assign(old_value.begin(), old_value.end());
    const bool swapped = old_package.byte_swapped;
    const bool requires_rewrite =
        !reference_maps_are_identity(maps) || soft_path_storage_changes(old_package, package);
    const ValueResult<DecodedPropertyValue> decoded =
        decode_tagged_property_value(old_package, tag, old_value, old_package.limits);
    if (!decoded) {
        if (requires_rewrite) {
            return std::unexpected(preservation_error(
                "An export property value cannot be decoded for typed reference remapping"));
        }
        return {};
    }
    for (const DecodedValueNode& node : decoded->nodes) {
        if (node.kind == GValueKindUnknown) {
            if (requires_rewrite) {
                return std::unexpected(preservation_error(
                    "An export property value contains opaque bytes; refusing remap"));
            }
            return {};
        }
    }
    for (std::size_t node_index = 0; node_index < decoded->nodes.size(); ++node_index) {
        const DecodedValueNode& node = decoded->nodes[node_index];
        const std::size_t offset = static_cast<std::size_t>(node.value_offset);
        const bool in_range = node.value_size <= value.size() && offset <= value.size() &&
                              node.value_size <= value.size() - offset;
        if (!in_range) {
            return std::unexpected(preservation_error("Decoded property node offset is invalid"));
        }
        const bool hard_reference =
            node.kind == GValueKindObjectRef || node.kind == GValueKindClassRef ||
            node.kind == GValueKindInterfaceRef || node.kind == GValueKindWeakObjectRef ||
            node.kind == GValueKindLazyObjectRef;
        if (hard_reference && node.has_package_index) {
            if (node.value_size < sizeof(std::int32_t)) {
                return std::unexpected(preservation_error("Reference node is too small"));
            }
            std::int32_t raw = read_word(value, offset, swapped);
            const Status status = remap_package_index(maps, raw, names_change);
            if (!status) {
                return status;
            }
            write_word(value, offset, raw, swapped);
            continue;
        }
        if (node.kind == GValueKindDelegate && node.has_package_index) {
            if (node.value_size < 12U) {
                return std::unexpected(preservation_error("Delegate node is too small"));
            }
            std::int32_t raw = read_word(value, offset, swapped);
            Status status = remap_package_index(maps, raw, names_change);
            if (!status) {
                return status;
            }
            write_word(value, offset, raw, swapped);
            NameRef function = read_name_ref_at(value, offset + 4U, swapped);
            status = remap_name_ref(maps, function, names_change);
            if (!status) {
                return status;
            }
            write_name_ref_at(value, offset + 4U, function, swapped);
            continue;
        }
        if (node.kind == GValueKindFieldPath && node.has_package_index) {
            // Decode normalizes an empty/NULL segment list to zero nodes, so use
            // the actual wire segment count at the value start rather than
            // element_count for owner-field placement.
            if (offset + 4U > value.size()) {
                return std::unexpected(preservation_error("FieldPath header is out of range"));
            }
            const std::int32_t wire_count = read_word(value, offset, swapped);
            if (wire_count < 0) {
                return std::unexpected(preservation_error("FieldPath segment count is negative"));
            }
            const std::size_t owner_offset =
                offset + 4U + static_cast<std::size_t>(wire_count) * 8U;
            if (owner_offset + 4U > value.size()) {
                return std::unexpected(preservation_error("FieldPath owner offset is invalid"));
            }
            // Remap every serialized segment FName, including segments the
            // decoder normalized away from decoded children.
            for (std::int32_t segment = 0; segment < wire_count; ++segment) {
                const std::size_t segment_offset =
                    offset + 4U + static_cast<std::size_t>(segment) * 8U;
                NameRef reference = read_name_ref_at(value, segment_offset, swapped);
                const Status name_status = remap_name_ref(maps, reference, names_change);
                if (!name_status) {
                    return name_status;
                }
                write_name_ref_at(value, segment_offset, reference, swapped);
            }
            std::int32_t owner = read_word(value, owner_offset, swapped);
            const Status status = remap_package_index(maps, owner, names_change);
            if (!status) {
                return status;
            }
            write_word(value, owner_offset, owner, swapped);
            continue;
        }
        if (node.kind == GValueKindSoftObjectRef || node.kind == GValueKindSoftClassRef) {
            const std::int32_t old_table_count =
                static_cast<std::int32_t>(old_package.soft_object_paths.entries.size());
            const std::int32_t new_table_count =
                static_cast<std::int32_t>(package.soft_object_paths.entries.size());
            const bool top_level_value = node_index == 0U;
            if (old_table_count > 0 && new_table_count == 0) {
                if (!top_level_value || tag.value_size != 4U) {
                    return std::unexpected(preservation_error(
                        "Nested or non-indexed soft path value cannot transition to inline"));
                }
                // Indexed -> inline transition.
                const std::int32_t old_index = read_word(value, offset, swapped);
                if (old_index < 0 || old_index >= old_table_count) {
                    return std::unexpected(preservation_error("Soft path index is out of range"));
                }
                SoftObjectPath path =
                    old_package.soft_object_paths.entries[static_cast<std::size_t>(old_index)];
                bool ignored = false;
                const Status remapped = remap_soft_path(maps, path, ignored);
                if (!remapped) {
                    return remapped;
                }
                out_path = path;
                BinaryWriter writer(package.byte_swapped);
                const VersionView versions(package.summary.versions,
                                           package.summary.custom_versions);
                const Status written = write_soft_object_path(writer, path, versions);
                if (!written) {
                    return std::unexpected(preservation_error(
                        "Cannot encode inline soft path during table transition"));
                }
                value = writer.take_bytes();
                continue;
            }
            if (old_table_count == 0 && new_table_count == 0) {
                // Inline -> inline: patch FName fields for complete modern direct form.
                if (!node.has_soft_path_names) {
                    if (names_change) {
                        return std::unexpected(preservation_error(
                            "Legacy inline soft path names cannot be remapped safely"));
                    }
                    continue;
                }
                if (node.value_size < 16U || offset + 16U > value.size()) {
                    return std::unexpected(preservation_error("Inline soft path is too small"));
                }
                NameRef package_name = read_name_ref_at(value, offset, swapped);
                NameRef asset_name = read_name_ref_at(value, offset + 8U, swapped);
                Status status = remap_name_ref(maps, package_name, names_change);
                if (!status) {
                    return status;
                }
                status = remap_name_ref(maps, asset_name, names_change);
                if (!status) {
                    return status;
                }
                write_name_ref_at(value, offset, package_name, swapped);
                write_name_ref_at(value, offset + 8U, asset_name, swapped);
                continue;
            }
            if (old_table_count > 0 && new_table_count > 0) {
                if (node.value_size != 4U) {
                    return std::unexpected(preservation_error(
                        "Indexed soft path value does not carry a four-byte index"));
                }
                std::int32_t old_index = read_word(value, offset, swapped);
                if (old_index < 0 ||
                    static_cast<std::size_t>(old_index) >= maps.soft_paths.size()) {
                    return std::unexpected(preservation_error("Soft path index is out of range"));
                }
                const std::int32_t mapped = maps.soft_paths[static_cast<std::size_t>(old_index)];
                if (mapped < 0) {
                    return std::unexpected(preservation_error("A soft path entry was removed"));
                }
                write_word(value, offset, mapped, swapped);
                continue;
            }
            if (old_table_count == 0 && new_table_count > 0) {
                // Inline -> indexed transition: locate the semantically equal path.
                if (!top_level_value) {
                    return std::unexpected(preservation_error(
                        "Nested inline soft path cannot transition to indexed storage"));
                }
                if (!node.has_soft_path_names) {
                    return std::unexpected(preservation_error(
                        "Legacy inline soft path cannot transition to indexed storage"));
                }
                SoftObjectPath path;
                path.variant = SoftObjectPath::Variant::modern_direct;
                const auto text = [&](ValueTextSpan span) -> std::string {
                    return std::string(decoded->text_pool.data() + span.offset, span.length);
                };
                NameRef pkg = node.soft_package_name;
                NameRef asset = node.soft_asset_name;
                bool ignored = false;
                Status status = remap_name_ref(maps, pkg, ignored);
                if (!status) {
                    return status;
                }
                status = remap_name_ref(maps, asset, ignored);
                if (!status) {
                    return status;
                }
                path.package_name = pkg;
                path.asset_name = asset;
                path.sub_path.bytes = text(node.sub_path);
                const ValueResult<std::string> pkg_text = package.names.resolve_utf8(pkg);
                const ValueResult<std::string> asset_text = package.names.resolve_utf8(asset);
                if (!pkg_text || !asset_text) {
                    return std::unexpected(preservation_error("Soft path name is invalid"));
                }
                std::int32_t found = -1;
                for (std::size_t index = 0; index < package.soft_object_paths.entries.size();
                     ++index) {
                    const SoftObjectPath& candidate = package.soft_object_paths.entries[index];
                    if (candidate.variant != SoftObjectPath::Variant::modern_direct) {
                        continue;
                    }
                    if (candidate.sub_path.bytes == path.sub_path.bytes &&
                        package.names.is_none(candidate.package_name) ==
                            package.names.is_none(pkg) &&
                        package.names.is_none(candidate.asset_name) ==
                            package.names.is_none(asset)) {
                        const ValueResult<std::string> cp =
                            package.names.resolve_utf8(candidate.package_name);
                        const ValueResult<std::string> ca =
                            package.names.resolve_utf8(candidate.asset_name);
                        if (cp && ca && *cp == *pkg_text && *ca == *asset_text) {
                            found = static_cast<std::int32_t>(index);
                            break;
                        }
                    }
                }
                if (found < 0) {
                    return std::unexpected(preservation_error(
                        "Inline soft path has no matching entry in the rebuilt soft path table"));
                }
                value.assign(4U, 0U);
                write_word(value, 0U, found, swapped);
                continue;
            }
            return std::unexpected(preservation_error(
                "Soft path value storage mixing is unsupported for this export"));
        }
        if (node.has_name_ref && (node.kind == GValueKindName || node.kind == GValueKindEnum) &&
            node.role != GValueRolePathSegment) {
            if (node.value_size < 8U) {
                return std::unexpected(preservation_error("Name node is too small"));
            }
            NameRef reference = read_name_ref_at(value, offset, swapped);
            const Status status = remap_name_ref(maps, reference, names_change);
            if (!status) {
                return status;
            }
            write_name_ref_at(value, offset, reference, swapped);
            continue;
        }
        if (node.kind == GValueKindText || node.kind == GValueKindStruct) {
            if (names_change) {
                return std::unexpected(preservation_error(
                    "A nested struct/text property may embed name indices; refusing name remap"));
            }
        }
    }
    return {};
}

/** Rebuilds a complete ordinary export script from per-tag rewritten values. */
ValueResult<std::vector<std::uint8_t>>
rewrite_script(const Package& old_package, const Package& package, const PackageReferenceMaps& maps,
               const ExportEntry& old_entry, std::span<const std::uint8_t> payload) {
    const VersionView old_versions(old_package.summary.versions,
                                   old_package.summary.custom_versions);
    if (!old_entry.has_script_offsets || old_entry.script_serialization_start_offset != 0 ||
        old_entry.script_serialization_end_offset < 0 ||
        static_cast<std::uint64_t>(old_entry.script_serialization_end_offset) > payload.size()) {
        return std::unexpected(
            preservation_error("Export does not have a complete proved ordinary frame"));
    }
    const bool cdo = (old_entry.object_flags &
                      object_flag_detail::kAuthorableObjectFlagClassDefaultObject) != 0U;
    const std::uint64_t end = static_cast<std::uint64_t>(old_entry.script_serialization_end_offset);
    if (end == 0U) {
        if (!cdo || !old_entry.object_name.is_none_index()) {
            return std::unexpected(preservation_error(
                "Scriptless export cannot be proved reference-free for typed remap"));
        }
        return std::vector<std::uint8_t>();
    }
    const std::span<const std::uint8_t> script = payload.first(static_cast<std::size_t>(end));
    Diagnostics diagnostics;
    const ValueResult<TaggedPropertyStream> parsed = parse_tagged_property_stream(
        script, true, old_versions, old_package.names, old_package.limits, diagnostics,
        old_package.byte_swapped, true);
    if (!parsed || parsed->consumed_size != script.size()) {
        return std::unexpected(
            preservation_error("Export script is not a complete parsed tagged stream"));
    }
    const bool name_map_changes = !reference_name_maps_identity(maps);
    std::vector<PropertyStreamStep> steps;
    std::vector<std::vector<std::uint8_t>> encoded_by_ordinal(parsed->properties.size());
    bool anything_changed = false;
    for (std::size_t index = 0; index < parsed->properties.size(); ++index) {
        const TaggedPropertyTag& tag = parsed->properties[index];
        if (tag.terminator) {
            if (name_map_changes && !tag.name.is_none_index()) {
                return std::unexpected(preservation_error(
                    "Nonzero None terminator name index cannot be remapped safely"));
            }
            continue;
        }
        if (tag.has_unknown_flags) {
            return std::unexpected(
                preservation_error("Export property tag has unknown flags; refusing remap"));
        }
        const std::size_t value_start = static_cast<std::size_t>(tag.value_offset);
        const std::size_t value_size = static_cast<std::size_t>(tag.value_size);
        if (value_start > script.size() || value_size > script.size() - value_start) {
            return std::unexpected(preservation_error("Property value is outside script bounds"));
        }
        std::vector<std::uint8_t> new_value;
        if (tag.has_value_bytes) {
            std::optional<SoftObjectPath> ignored;
            const Status rewritten = rewrite_tag_value(old_package, package, maps, tag,
                                                       script.subspan(value_start, value_size),
                                                       name_map_changes, ignored, new_value);
            if (!rewritten) {
                return std::unexpected(rewritten.error());
            }
        }
        bool names_changed = false;
        PropertyTagDescriptor descriptor;
        const Status descriptor_status = build_descriptor(maps, tag, names_changed, descriptor);
        if (!descriptor_status) {
            return std::unexpected(descriptor_status.error());
        }
        const bool value_changed =
            !tag.has_value_bytes
                ? false
                : new_value.size() != value_size ||
                      !std::equal(new_value.begin(), new_value.end(),
                                  script.begin() + static_cast<std::ptrdiff_t>(value_start));
        if (!names_changed && !value_changed) {
            continue;
        }
        anything_changed = true;
        PropertyTagEncodingContext context;
        context.package = &package;
        std::vector<std::uint8_t> entry;
        const ValueResult<PropertyTagLayout> encoded =
            encode_property_entry(descriptor, new_value, context, entry);
        if (!encoded) {
            return std::unexpected(
                preservation_error(std::string("Cannot re-encode property tag for remap: ") +
                                   encoded.error().message));
        }
        encoded_by_ordinal[index] = std::move(entry);
    }
    if (!anything_changed) {
        return std::vector<std::uint8_t>(script.begin(), script.end());
    }
    const std::size_t non_term_count =
        parsed->properties.size() - (parsed->properties.empty() ? 0U : 1U);
    std::size_t cursor = 0;
    std::size_t ordinal = 0;
    while (ordinal < non_term_count) {
        if (encoded_by_ordinal[ordinal].empty()) {
            ++ordinal;
            continue;
        }
        const std::size_t start = ordinal;
        if (cursor < start) {
            steps.push_back(PropertyStreamStep{StreamEditKind::copy_source, cursor, start, {}});
        }
        const std::span<const std::uint8_t> bytes(encoded_by_ordinal[ordinal]);
        steps.push_back(PropertyStreamStep{StreamEditKind::replace, ordinal, ordinal + 1, bytes});
        cursor = ordinal + 1;
        ++ordinal;
    }
    if (cursor < non_term_count) {
        steps.push_back(
            PropertyStreamStep{StreamEditKind::copy_source, cursor, non_term_count, {}});
    }
    std::vector<std::uint8_t> output;
    const Status rebuilt = rebuild_tagged_property_stream(*parsed, steps, output);
    if (!rebuilt) {
        return std::unexpected(rebuilt.error());
    }
    return output;
}

/** True when any mapped package/name/soft-path index changes. */
bool payload_remap_required(const PackageReferenceMaps& maps) {
    return !reference_name_maps_identity(maps) || !reference_package_maps_identity(maps) ||
           !reference_soft_path_maps_identity(maps);
}

/** Rewrites all export payloads with the supplied maps. */
Status rewrite_payloads(const Package& old_package, Package& package,
                        const PackageReferenceMaps& maps,
                        std::span<const std::int64_t> old_row_indices) {
    if (!payload_remap_required(maps) && !soft_path_storage_changes(old_package, package)) {
        return {};
    }
    // Export payload mapping: for each new export row, find its old payload and
    // old entry. Candidate rows whose provenance is absent are mapped by index.
    for (std::size_t index = 0; index < package.exports.size(); ++index) {
        ExportEntry& entry = package.exports[index];
        std::span<const std::uint8_t> payload;
        if (!package.get_export_payload(static_cast<std::uint32_t>(index), payload)) {
            return std::unexpected(preservation_error("Export payload is unavailable"));
        }
        if (payload.empty()) {
            continue;
        }
        if (!old_row_indices.empty()) {
            if (index >= old_row_indices.size()) {
                return std::unexpected(preservation_error("Old row provenance is incomplete"));
            }
            if (old_row_indices[index] < 0) {
                // A newly appended row has no old frame context; its authoring
                // API validated semantic payload construction separately.
                continue;
            }
        }
        std::size_t old_index = index;
        if (!old_row_indices.empty()) {
            old_index = static_cast<std::size_t>(old_row_indices[index]);
        } else if (package.reconstruction.present &&
                   index < package.reconstruction.export_rows.size()) {
            const ExportRowProvenance& provenance = package.reconstruction.export_rows[index];
            if (provenance.origin != ExportRowOrigin::appended) {
                old_index = provenance.original_index;
            }
        } else if (old_index >= old_package.exports.size()) {
            return std::unexpected(preservation_error(
                "An export payload has no old frame context for typed reference remapping"));
        }
        if (old_index >= old_package.exports.size()) {
            return std::unexpected(preservation_error(
                "An export payload has no old frame context for typed reference remapping"));
        }
        ExportEntry old_entry = old_package.exports[old_index];
        const ValueResult<std::vector<std::uint8_t>> script =
            rewrite_script(old_package, package, maps, old_entry, payload);
        if (!script) {
            return std::unexpected(script.error());
        }
        const std::size_t script_start =
            entry.has_script_offsets
                ? static_cast<std::size_t>(entry.script_serialization_start_offset)
                : 0U;
        const std::uint64_t old_end =
            old_entry.has_script_offsets
                ? static_cast<std::uint64_t>(old_entry.script_serialization_end_offset)
                : 0U;
        if (script_start > payload.size() || old_end > payload.size()) {
            return std::unexpected(preservation_error("Export script framing is invalid"));
        }
        std::vector<std::uint8_t> rewritten;
        rewritten.reserve(payload.size() + script->size());
        rewritten.insert(rewritten.end(), payload.begin(),
                         payload.begin() + static_cast<std::ptrdiff_t>(script_start));
        rewritten.insert(rewritten.end(), script->begin(), script->end());
        rewritten.insert(rewritten.end(), payload.begin() + static_cast<std::ptrdiff_t>(old_end),
                         payload.end());
        if (entry.has_script_offsets) {
            const std::uint64_t new_end = script_start + script->size();
            if (new_end > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
                return std::unexpected(preservation_error("Export script is too large"));
            }
            entry.script_serialization_end_offset = static_cast<std::int64_t>(new_end);
        }
        if (rewritten.size() != payload.size() ||
            !std::equal(rewritten.begin(), rewritten.end(), payload.begin())) {
            const Status grounded = prove_authoring_grounded_payload(package, entry, rewritten);
            if (!grounded) {
                return std::unexpected(preservation_error(
                    "Rewritten export payload is not grounded offset-independent data: " +
                    grounded.error().message));
            }
            std::vector<std::optional<std::vector<std::uint8_t>>> overrides =
                package.export_payload_overrides;
            if (overrides.size() < package.exports.size()) {
                overrides.resize(package.exports.size());
            }
            overrides[index] = std::move(rewritten);
            package.export_payload_overrides = std::move(overrides);
            entry.serial_size =
                static_cast<std::int64_t>(package.export_payload_overrides[index]->size());
            package.modified = true;
        }
    }
    return {};
}

/** Builds a decoded scan and dependency targets for one payload. */
struct DecodedPayload {
    bool decoded = false;
    std::vector<std::int32_t> hard_references;
    std::size_t name_references = 0U;
    std::size_t soft_path_references = 0U;
    std::vector<std::int32_t> soft_path_indices;
    std::vector<std::uint32_t> lazy_reference_targets;
    Error error{};
};

/** Decodes one export payload under the package's current tables. */
DecodedPayload decode_payload_references(const Package& package, const ExportEntry& entry,
                                         std::span<const std::uint8_t> payload) {
    DecodedPayload result;
    const bool cdo =
        (entry.object_flags & object_flag_detail::kAuthorableObjectFlagClassDefaultObject) != 0U;
    if (!entry.has_script_offsets || entry.script_serialization_start_offset < 0 ||
        entry.script_serialization_start_offset != 0 || entry.script_serialization_end_offset < 0 ||
        static_cast<std::uint64_t>(entry.script_serialization_end_offset) > payload.size()) {
        result.error = preservation_error("Export frame is not complete ordinary typed data");
        return result;
    }
    const std::uint64_t end = static_cast<std::uint64_t>(entry.script_serialization_end_offset);
    if (end == 0U) {
        if (!cdo || !entry.object_name.is_none_index()) {
            result.error = preservation_error("Scriptless export is not typed-covered");
            return result;
        }
        result.decoded = true;
        return result;
    }
    const std::span<const std::uint8_t> script = payload.first(static_cast<std::size_t>(end));
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    const ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(script, true, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, false);
    if (!parsed || parsed->consumed_size != script.size()) {
        result.error = preservation_error("Export script is not a complete tagged stream");
        return result;
    }
    if (!cdo) {
        const std::span<const std::uint8_t> annotation =
            payload.subspan(static_cast<std::size_t>(end));
        BinaryReader reader(annotation, package.byte_swapped);
        bool has_guid = false;
        if (!reader.read_bool32(has_guid)) {
            result.error = preservation_error("Export lazy GUID marker is missing");
            return result;
        }
        if (has_guid) {
            Guid guid;
            if (!reader.read_guid(guid) || guid.is_zero()) {
                result.error = preservation_error("Export lazy GUID is invalid");
                return result;
            }
        }
        if (!reader.at_end()) {
            result.error = preservation_error("Export has an untyped native tail");
            return result;
        }
    } else if (payload.size() != end) {
        result.error = preservation_error("Class default object has an untyped native tail");
        return result;
    }
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.size());
    for (const TaggedPropertyTag& tag : parsed->properties) {
        if (tag.terminator) {
            continue;
        }
        if (tag.has_unknown_flags) {
            result.error = preservation_error("Property tag has unknown flags");
            return result;
        }
        result.name_references += 1U;
        result.name_references += tag.type_tree.size();
        if (tag.modern) {
            for (const TypeNameNode& node : tag.type_tree) {
                result.name_references += node.children.size();
            }
        }
        result.name_references += tag.has_legacy_inner_type ? 1U : 0U;
        result.name_references += tag.has_legacy_value_type ? 1U : 0U;
        result.name_references += tag.has_legacy_struct_name ? 1U : 0U;
        result.name_references += tag.has_legacy_enum_name ? 1U : 0U;
        if (!tag.has_value_bytes) {
            continue;
        }
        const std::size_t value_start = static_cast<std::size_t>(tag.value_offset);
        const std::size_t value_size = static_cast<std::size_t>(tag.value_size);
        if (value_start > script.size() || value_size > script.size() - value_start) {
            result.error = preservation_error("Property value is outside script bounds");
            return result;
        }
        const std::span<const std::uint8_t> value = script.subspan(value_start, value_size);
        const ValueResult<DecodedPropertyValue> decoded =
            decode_tagged_property_value(package, tag, value, package.limits);
        if (!decoded) {
            result.error =
                preservation_error("A property value cannot be decoded as known typed data: " +
                                   decoded.error().message);
            return result;
        }
        for (const DecodedValueNode& node : decoded->nodes) {
            if (node.kind == GValueKindUnknown) {
                result.error = preservation_error("Property value contains opaque bytes");
                return result;
            }
            if (node.has_name_ref) {
                ++result.name_references;
            }
            const bool hard = node.kind == GValueKindObjectRef || node.kind == GValueKindClassRef ||
                              node.kind == GValueKindInterfaceRef ||
                              node.kind == GValueKindWeakObjectRef ||
                              node.kind == GValueKindLazyObjectRef ||
                              (node.kind == GValueKindDelegate && node.has_package_index) ||
                              (node.kind == GValueKindFieldPath && node.has_package_index);
            if (hard && node.has_package_index) {
                if (!validate_package_index(node.package_index, export_count, import_count,
                                            "property reference", node.value_offset)) {
                    result.error = preservation_error("Property package reference is invalid");
                    return result;
                }
                if (node.package_index != 0 &&
                    is_dependency_eligible(package, node.package_index)) {
                    result.hard_references.push_back(node.package_index);
                }
            }
            if (node.kind == GValueKindSoftObjectRef || node.kind == GValueKindSoftClassRef) {
                ++result.soft_path_references;
                if (node.table_index >= 0) {
                    result.soft_path_indices.push_back(node.table_index);
                }
            }
            if (node.kind == GValueKindLazyObjectRef && node.has_package_index &&
                node.package_index > 0) {
                result.lazy_reference_targets.push_back(
                    static_cast<std::uint32_t>(node.package_index - 1));
            }
        }
    }
    std::sort(result.hard_references.begin(), result.hard_references.end());
    result.hard_references.erase(
        std::unique(result.hard_references.begin(), result.hard_references.end()),
        result.hard_references.end());
    result.decoded = true;
    return result;
}

} // namespace

PackageReferenceMaps make_identity_reference_maps(const Package& package) {
    PackageReferenceMaps maps;
    maps.names.resize(package.names.size());
    maps.imports.resize(package.imports.size());
    maps.exports.resize(package.exports.size());
    maps.soft_paths.resize(package.soft_object_paths.entries.size());
    for (std::size_t index = 0; index < maps.names.size(); ++index) {
        maps.names[index] = static_cast<std::int32_t>(index);
    }
    for (std::size_t index = 0; index < maps.imports.size(); ++index) {
        maps.imports[index] = static_cast<std::int32_t>(index);
    }
    for (std::size_t index = 0; index < maps.exports.size(); ++index) {
        maps.exports[index] = static_cast<std::int32_t>(index);
    }
    for (std::size_t index = 0; index < maps.soft_paths.size(); ++index) {
        maps.soft_paths[index] = static_cast<std::int32_t>(index);
    }
    return maps;
}

bool reference_maps_are_identity(const PackageReferenceMaps& maps) noexcept {
    return reference_name_maps_identity(maps) && reference_package_maps_identity(maps) &&
           reference_soft_path_maps_identity(maps);
}

bool reference_name_maps_identity(const PackageReferenceMaps& maps) noexcept {
    for (std::size_t index = 0; index < maps.names.size(); ++index) {
        if (maps.names[index] != static_cast<std::int32_t>(index)) {
            return false;
        }
    }
    return true;
}

bool reference_package_maps_identity(const PackageReferenceMaps& maps) noexcept {
    for (std::size_t index = 0; index < maps.imports.size(); ++index) {
        if (maps.imports[index] != static_cast<std::int32_t>(index)) {
            return false;
        }
    }
    for (std::size_t index = 0; index < maps.exports.size(); ++index) {
        if (maps.exports[index] != static_cast<std::int32_t>(index)) {
            return false;
        }
    }
    return true;
}

bool reference_soft_path_maps_identity(const PackageReferenceMaps& maps) noexcept {
    for (std::size_t index = 0; index < maps.soft_paths.size(); ++index) {
        if (maps.soft_paths[index] != static_cast<std::int32_t>(index)) {
            return false;
        }
    }
    return true;
}

ValueResult<PackageReferenceCoverage> scan_package_reference_coverage(const Package& package) {
    PackageReferenceCoverage coverage;
    coverage.payloads_covered = true;
    coverage.payloads_fully_covered = true;
    for (std::size_t index = 0; index < package.exports.size(); ++index) {
        std::span<const std::uint8_t> payload;
        if (!package.get_export_payload(static_cast<std::uint32_t>(index), payload)) {
            coverage.payloads_covered = false;
            coverage.payloads_fully_covered = false;
            coverage.undecoded_exports.push_back(static_cast<std::uint32_t>(index));
            continue;
        }
        const DecodedPayload decoded =
            decode_payload_references(package, package.exports[index], payload);
        if (!decoded.decoded) {
            coverage.payloads_covered = false;
            coverage.payloads_fully_covered = false;
            coverage.undecoded_exports.push_back(static_cast<std::uint32_t>(index));
            continue;
        }
        coverage.hard_reference_count += decoded.hard_references.size();
        coverage.name_reference_count += decoded.name_references;
        coverage.soft_path_reference_count += decoded.soft_path_references;
        coverage.lazy_reference_targets.insert(coverage.lazy_reference_targets.end(),
                                               decoded.lazy_reference_targets.begin(),
                                               decoded.lazy_reference_targets.end());
    }
    coverage.undecoded_payload_count = coverage.undecoded_exports.size();
    return coverage;
}

Status remap_package_references(const Package& old_package, Package& package,
                                const PackageReferenceMaps& maps) {
    if (maps.names.size() != old_package.names.size() ||
        maps.imports.size() != old_package.imports.size() ||
        maps.soft_paths.size() != old_package.soft_object_paths.entries.size()) {
        return std::unexpected(mapping_error("Reference maps do not match the old table sizes"));
    }
    if (maps.exports.size() != old_package.exports.size()) {
        return std::unexpected(mapping_error("Export map does not match the old export table"));
    }
    if (!payload_remap_required(maps) && !soft_path_storage_changes(old_package, package)) {
        return {};
    }
    if (!package.exports.empty()) {
        const Status payloads = rewrite_payloads(old_package, package, maps, {});
        if (!payloads) {
            return payloads;
        }
    }
    return remap_package_header(package, maps);
}

Status remap_package_references_with_rows(const Package& old_package, Package& package,
                                          const PackageReferenceMaps& maps,
                                          std::span<const std::int64_t> old_row_indices) {
    if (maps.names.size() != old_package.names.size() ||
        maps.imports.size() != old_package.imports.size() ||
        maps.soft_paths.size() != old_package.soft_object_paths.entries.size() ||
        maps.exports.size() != old_package.exports.size()) {
        return std::unexpected(mapping_error("Reference maps do not match the old table sizes"));
    }
    if (!payload_remap_required(maps) && !soft_path_storage_changes(old_package, package)) {
        return {};
    }
    if (!package.exports.empty()) {
        const Status payloads = rewrite_payloads(old_package, package, maps, old_row_indices);
        if (!payloads) {
            return payloads;
        }
    }
    return remap_package_header(package, maps, true);
}

Status rewrite_export_payload_references(const Package& old_package, const Package& package,
                                         const ExportEntry& old_entry,
                                         std::span<const std::uint8_t> payload,
                                         const PackageReferenceMaps& maps,
                                         std::uint64_t& out_script_end,
                                         std::vector<std::uint8_t>& out_bytes) {
    const ValueResult<std::vector<std::uint8_t>> script =
        rewrite_script(old_package, package, maps, old_entry, payload);
    if (!script) {
        return std::unexpected(script.error());
    }
    const std::size_t script_start =
        old_entry.has_script_offsets
            ? static_cast<std::size_t>(old_entry.script_serialization_start_offset)
            : 0U;
    const std::uint64_t old_end =
        old_entry.has_script_offsets
            ? static_cast<std::uint64_t>(old_entry.script_serialization_end_offset)
            : 0U;
    if (script_start > payload.size() || old_end > payload.size()) {
        return std::unexpected(preservation_error("Export script framing is invalid"));
    }
    out_bytes.clear();
    out_bytes.reserve(payload.size() + script->size());
    out_bytes.insert(out_bytes.end(), payload.begin(),
                     payload.begin() + static_cast<std::ptrdiff_t>(script_start));
    out_bytes.insert(out_bytes.end(), script->begin(), script->end());
    out_bytes.insert(out_bytes.end(), payload.begin() + static_cast<std::ptrdiff_t>(old_end),
                     payload.end());
    out_script_end = script_start + script->size();
    return {};
}

Status refresh_export_dependency_row(Package& package, std::uint32_t export_index) {
    if (export_index >= package.exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(preservation_error("Export payload is unavailable"));
    }
    const DecodedPayload decoded =
        decode_payload_references(package, package.exports[export_index], payload);
    if (!decoded.decoded) {
        return std::unexpected(decoded.error);
    }
    if (!package.depends_map.present) {
        package.depends_map.present = true;
    }
    if (package.depends_map.export_dependencies.size() < package.exports.size()) {
        package.depends_map.export_dependencies.resize(package.exports.size());
    }
    package.depends_map.export_dependencies[export_index] = decoded.hard_references;
    package.modified = true;
    return {};
}

Status refresh_all_dependency_rows(Package& package) {
    for (std::uint32_t index = 0; index < package.exports.size(); ++index) {
        const Status status = refresh_export_dependency_row(package, index);
        if (!status) {
            return status;
        }
    }
    return {};
}

} // namespace libuasset
