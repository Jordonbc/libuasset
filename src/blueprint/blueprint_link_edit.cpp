// SPDX-License-Identifier: MPL-2.0

#include "blueprint/blueprint_link_edit.h"

#include <string>
#include <utility>

#include "blueprint/blueprint_decode.h"
#include "blueprint/blueprint_encode.h"
#include "blueprint/blueprint_wire.h"
#include "format/binary_io.h"
#include "package/package_lookup.h"
#include "package/package_tables.h"

namespace libuasset::blueprint_link_edit {
namespace {

using blueprint_encode::PinArrayEntry;
using blueprint_encode::PinDesc;
using blueprint_encode::PinRef;

constexpr const char* GSection = "blueprint-graph-write";
constexpr std::uint64_t GMaxPins = 65536U;

Error input_error(const char* message) {
    return make_error(ErrorCategory::invalid_argument, message, GSection);
}

Error malformed_error(const char* message) {
    return make_error(ErrorCategory::malformed_property, message, GSection);
}

bool guid_zero(const Guid& guid) {
    return guid == Guid{};
}

bool same_identity(const PinIdentity& left, const PinIdentity& right) {
    return left.owning_node == right.owning_node && left.pin_id == right.pin_id;
}

struct MapEntry {
    PinIdentity old_identity;
    PinIdentity new_identity;
};

struct PinWork {
    bool is_null = false;
    DecodedBlueprintPin pin;
    std::span<const std::uint8_t> body;
    PinIdentity identity;
    PinIdentity final_identity;
};

bool contains_identity(const std::vector<PinIdentity>& items, const PinIdentity& value) {
    for (const PinIdentity& item : items) {
        if (same_identity(item, value)) {
            return true;
        }
    }
    return false;
}

bool validate_ref(const Package& package, std::int32_t index, const char* field, Error& out_error) {
    const PackageIndexClassification classified = classify_package_index_for(package, index);
    if (!classified.valid) {
        out_error = make_error(ErrorCategory::invalid_argument,
                               std::string(field) + " package index is out of range", GSection);
        return false;
    }
    return true;
}

ValueResult<PinIdentity> read_identity(const Package& package, const Guid& pin_id,
                                       std::int32_t owning_node, const char* field) {
    Error error = make_error(ErrorCategory::invalid_argument, "", GSection);
    if (!validate_ref(package, owning_node, field, error)) {
        return std::unexpected(error);
    }
    if (guid_zero(pin_id)) {
        return std::unexpected(input_error("Pin identity GUID must be nonzero"));
    }
    return PinIdentity{owning_node, pin_id};
}

ValueResult<PinIdentity> map_identity(const PinIdentity& source,
                                      const std::vector<MapEntry>& mapping) {
    for (const MapEntry& entry : mapping) {
        if (same_identity(entry.old_identity, source)) {
            return entry.new_identity;
        }
    }
    return source;
}

ValueResult<std::vector<PinWork>> parse_pins(const Package& package,
                                             std::span<const std::uint8_t> data,
                                             const BlueprintFormat& format) {
    BinaryReader reader(data, format.swapped);
    std::int32_t count = 0;
    if (!reader.read_i32(count)) {
        return std::unexpected(malformed_error("Pins array count is truncated"));
    }
    if (count < 0) {
        return std::unexpected(malformed_error("Pins array count is negative"));
    }
    const std::uint64_t count64 = static_cast<std::uint64_t>(count);
    if (count64 > GMaxPins || count64 > reader.remaining() / 4U) {
        return std::unexpected(malformed_error("Pins array count exceeds remaining bytes or cap"));
    }
    std::vector<PinWork> entries;
    entries.reserve(static_cast<std::size_t>(count64));
    for (std::int32_t index = 0; index < count; ++index) {
        PinWork work;
        bool is_null = false;
        const Status null_status = blueprint_wire::read_bool_field(reader, "bNullPtr", is_null);
        if (!null_status) {
            return std::unexpected(null_status.error());
        }
        if (is_null) {
            work.is_null = true;
            entries.push_back(std::move(work));
            continue;
        }
        std::int32_t header_owner = 0;
        const Status owner_status =
            blueprint_wire::read_i32_field(reader, "OwningNode", header_owner);
        if (!owner_status) {
            return std::unexpected(owner_status.error());
        }
        Error ref_error = make_error(ErrorCategory::invalid_argument, "", GSection);
        if (!validate_ref(package, header_owner, "OwningNode", ref_error)) {
            return std::unexpected(ref_error);
        }
        Guid header_guid;
        const Status guid_status = blueprint_wire::read_guid_field(reader, "PinId", header_guid);
        if (!guid_status) {
            return std::unexpected(guid_status.error());
        }
        const std::uint64_t body_start = reader.position();
        const std::span<const std::uint8_t> remaining =
            data.subspan(static_cast<std::size_t>(body_start));
        std::size_t consumed = 0U;
        ValueResult<DecodedBlueprintPin> decoded =
            decode_blueprint_pin(package, remaining, format, consumed);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        if (consumed == 0U || consumed > remaining.size()) {
            return std::unexpected(malformed_error("Pin body consumed an invalid byte count"));
        }
        if (decoded->owning_node != header_owner || !(decoded->pin_id == header_guid)) {
            return std::unexpected(malformed_error("Pin array header/body identities differ"));
        }
        work.is_null = false;
        work.pin = std::move(*decoded);
        work.body = remaining.first(consumed);
        work.identity = PinIdentity{header_owner, header_guid};
        entries.push_back(std::move(work));
        if (!reader.skip(consumed)) {
            return std::unexpected(malformed_error("Truncated pin body"));
        }
    }
    if (!reader.at_end()) {
        return std::unexpected(malformed_error("Trailing bytes after Pins array"));
    }
    return entries;
}

ValueResult<PinRef> remap_link_ref(const Package& package, const DecodedBlueprintPinRef& source,
                                   const std::vector<MapEntry>& mapping,
                                   const std::vector<PinIdentity>& universe,
                                   const PinIdentity& self) {
    if (source.kind == BlueprintPinRefKind::null_reference) {
        return PinRef{};
    }
    if (source.kind != BlueprintPinRefKind::record) {
        return std::unexpected(input_error("Unsupported pin reference kind"));
    }
    const PinIdentity old_identity{source.owning_node, source.pin_id};
    if (guid_zero(old_identity.pin_id)) {
        return std::unexpected(input_error("Pin reference GUID must be nonzero"));
    }
    Error error = make_error(ErrorCategory::invalid_argument, "", GSection);
    if (!validate_ref(package, source.owning_node, "PinReference", error)) {
        return std::unexpected(input_error(error.message.c_str()));
    }
    const ValueResult<PinIdentity> mapped = map_identity(old_identity, mapping);
    if (!mapped) {
        return std::unexpected(input_error("Pin reference remap failed"));
    }
    if (same_identity(*mapped, self)) {
        return std::unexpected(input_error("Pin reference cannot target itself"));
    }
    if (!contains_identity(universe, *mapped)) {
        return std::unexpected(input_error("Pin reference points to an absent graph pin"));
    }
    PinRef result;
    result.kind = static_cast<std::uint32_t>(BlueprintPinRefKind::record);
    result.owning_node = mapped->owning_node;
    result.pin_id = mapped->pin_id;
    return result;
}

ValueResult<std::vector<PinRef>> remap_ref_list(const Package& package,
                                                const DecodedBlueprintPinRefList& list,
                                                const std::vector<MapEntry>& mapping,
                                                const std::vector<PinIdentity>& universe,
                                                const PinIdentity& self) {
    std::vector<PinRef> result;
    result.reserve(list.entries.size());
    std::vector<PinIdentity> seen;
    for (const DecodedBlueprintPinRef& entry : list.entries) {
        const ValueResult<PinRef> remapped =
            remap_link_ref(package, entry, mapping, universe, self);
        if (!remapped) {
            return std::unexpected(remapped.error());
        }
        if (remapped->kind == static_cast<std::uint32_t>(BlueprintPinRefKind::record)) {
            const PinIdentity current{remapped->owning_node, remapped->pin_id};
            if (contains_identity(seen, current)) {
                return std::unexpected(input_error("Duplicate pin link reference"));
            }
            seen.push_back(current);
        }
        result.push_back(*remapped);
    }
    return result;
}

bool contains_decoded_ref(const DecodedBlueprintPinRefList& list, const PinIdentity& target) {
    for (const DecodedBlueprintPinRef& entry : list.entries) {
        if (entry.kind == BlueprintPinRefKind::record &&
            same_identity(PinIdentity{entry.owning_node, entry.pin_id}, target)) {
            return true;
        }
    }
    return false;
}

PinRef decoded_pin_ref(const DecodedBlueprintPinRef& ref) {
    PinRef result;
    result.kind = static_cast<std::uint32_t>(ref.kind);
    result.owning_node = ref.kind == BlueprintPinRefKind::record ? ref.owning_node : 0;
    if (ref.kind == BlueprintPinRefKind::record) {
        result.pin_id = ref.pin_id;
    }
    return result;
}

ValueResult<PinDesc> build_pin_desc(const PinWork& work, std::vector<PinRef>& linked_refs,
                                    std::vector<PinRef>& sub_refs) {
    const DecodedBlueprintPin& source = work.pin;
    PinDesc desc{};
    desc.struct_size_invalid = false;
    desc.owning_node = work.final_identity.owning_node;
    desc.pin_id = work.final_identity.pin_id;
    desc.pin_name = source.pin_name_ref;
    desc.pin_name_text = {source.pin_name.data(), source.pin_name.size()};
    if (source.friendly_name.present) {
        if (source.friendly_name.offset > work.body.size() ||
            source.friendly_name.size > work.body.size() - source.friendly_name.offset) {
            return std::unexpected(malformed_error("FriendlyName FText span exceeds pin body"));
        }
        desc.friendly_name.offset = source.friendly_name.offset;
        desc.friendly_name.size = source.friendly_name.size;
        desc.friendly_name.flags = source.friendly_name.flags;
        desc.friendly_name.history = source.friendly_name.history;
        desc.friendly_name.present = true;
        desc.friendly_name_bytes =
            work.body.subspan(static_cast<std::size_t>(source.friendly_name.offset),
                              static_cast<std::size_t>(source.friendly_name.size));
    }
    desc.source_index = source.source_index;
    desc.pin_tool_tip = {source.pin_tool_tip.data(), source.pin_tool_tip.size()};
    desc.direction = source.direction;
    desc.pin_type.pin_category = source.pin_type.pin_category_ref;
    desc.pin_type.pin_sub_category = source.pin_type.pin_sub_category_ref;
    desc.pin_type.pin_category_text = {source.pin_type.pin_category.data(),
                                       source.pin_type.pin_category.size()};
    desc.pin_type.pin_sub_category_text = {source.pin_type.pin_sub_category.data(),
                                           source.pin_type.pin_sub_category.size()};
    desc.pin_type.pin_sub_category_object = source.pin_type.pin_sub_category_object;
    desc.pin_type.container_type = source.pin_type.container_type;
    desc.pin_type.is_reference = source.pin_type.is_reference ? 1U : 0U;
    desc.pin_type.is_weak_pointer = source.pin_type.is_weak_pointer ? 1U : 0U;
    desc.pin_type.is_const = source.pin_type.is_const ? 1U : 0U;
    desc.pin_type.is_uobject_wrapper = source.pin_type.is_uobject_wrapper ? 1U : 0U;
    desc.pin_type.is_single_precision = source.pin_type.is_single_precision ? 1U : 0U;
    desc.pin_type.member_parent = source.pin_type.member_parent_ref;
    desc.pin_type.member_name = source.pin_type.member_name;
    desc.pin_type.member_guid = source.pin_type.member_guid;
    desc.pin_type.terminal.category = source.pin_type.terminal.category_ref;
    desc.pin_type.terminal.sub_category = source.pin_type.terminal.sub_category_ref;
    desc.pin_type.terminal.sub_category_object = source.pin_type.terminal.sub_category_object;
    desc.pin_type.terminal.is_const = source.pin_type.terminal.is_const ? 1U : 0U;
    desc.pin_type.terminal.is_weak_pointer = source.pin_type.terminal.is_weak_pointer ? 1U : 0U;
    desc.pin_type.terminal.is_uobject_wrapper =
        source.pin_type.terminal.is_uobject_wrapper ? 1U : 0U;
    desc.default_value = {source.default_value.data(), source.default_value.size()};
    desc.autogenerated_default_value = {source.autogenerated_default_value.data(),
                                        source.autogenerated_default_value.size()};
    desc.default_object = source.default_object;
    /* DefaultTextValue FText is unconditionally serialized in supported pin
       layouts (present is always true on decode); absence means malformed input. */
    if (!source.default_text_value.present) {
        return std::unexpected(malformed_error("DefaultTextValue span is absent"));
    }
    if (source.default_text_value.offset > work.body.size() ||
        source.default_text_value.size > work.body.size() - source.default_text_value.offset) {
        return std::unexpected(malformed_error("DefaultTextValue FText span exceeds pin body"));
    }
    desc.default_text_value.offset = source.default_text_value.offset;
    desc.default_text_value.size = source.default_text_value.size;
    desc.default_text_value.flags = source.default_text_value.flags;
    desc.default_text_value.history = source.default_text_value.history;
    desc.default_text_value.present = true;
    desc.default_text_value_bytes =
        work.body.subspan(static_cast<std::size_t>(source.default_text_value.offset),
                          static_cast<std::size_t>(source.default_text_value.size));
    linked_refs.clear();
    for (const DecodedBlueprintPinRef& ref : source.linked_to.entries) {
        linked_refs.push_back(decoded_pin_ref(ref));
    }
    sub_refs.clear();
    for (const DecodedBlueprintPinRef& ref : source.sub_pins.entries) {
        sub_refs.push_back(decoded_pin_ref(ref));
    }
    desc.linked_to = std::span<const PinRef>(linked_refs);
    desc.sub_pins = std::span<const PinRef>(sub_refs);
    desc.parent_pin = decoded_pin_ref(source.parent_pin);
    desc.reference_pass_through_connection = decoded_pin_ref(source.reference_pass_through);
    if (source.has_persistent_guid) {
        desc.persistent_guid = source.persistent_guid;
    }
    desc.flags = source.flags;
    return desc;
}

} // namespace

ValueResult<std::vector<std::uint8_t>>
edit_pin_links(const Package& package, std::span<const std::uint8_t> pins_bytes,
               const BlueprintFormat& format, std::span<const PinIdentity> graph_pins,
               std::span<const LinkUpdate> updates,
               std::span<const IdentityMapEntry> identity_map) {
    if (pins_bytes.empty()) {
        return std::unexpected(input_error("Pins bytes are required"));
    }
    if ((graph_pins.size() > 0U && graph_pins.data() == nullptr) ||
        (updates.size() > 0U && updates.data() == nullptr) ||
        (identity_map.size() > 0U && identity_map.data() == nullptr)) {
        return std::unexpected(input_error("Pin link edit inputs are required"));
    }
    if (graph_pins.size() > GMaxPins || updates.size() > GMaxPins ||
        identity_map.size() > GMaxPins) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Pin link edit input exceeds the entry cap", GSection));
    }
    ValueResult<std::vector<PinWork>> parsed_pins = parse_pins(package, pins_bytes, format);
    if (!parsed_pins) {
        return std::unexpected(parsed_pins.error());
    }
    std::vector<PinIdentity> local_old;
    for (const PinWork& pin : *parsed_pins) {
        if (pin.is_null) {
            continue;
        }
        const ValueResult<PinIdentity> identity =
            read_identity(package, pin.identity.pin_id, pin.identity.owning_node, "OwningNode");
        if (!identity) {
            return std::unexpected(identity.error());
        }
        if (contains_identity(local_old, *identity)) {
            return std::unexpected(input_error("Duplicate owning-node pin identity"));
        }
        local_old.push_back(*identity);
    }
    std::vector<PinIdentity> graph_old;
    if (graph_pins.size() > 0U) {
        for (const PinIdentity& graph_pin : graph_pins) {
            const ValueResult<PinIdentity> identity =
                read_identity(package, graph_pin.pin_id, graph_pin.owning_node, "graph_pins");
            if (!identity) {
                return std::unexpected(identity.error());
            }
            if (contains_identity(graph_old, *identity)) {
                return std::unexpected(input_error("Duplicate graph pin identity"));
            }
            graph_old.push_back(*identity);
        }
        for (const PinIdentity& local : local_old) {
            if (!contains_identity(graph_old, local)) {
                return std::unexpected(
                    input_error("Pins array contains a pin absent from graph_pins"));
            }
        }
    } else {
        graph_old = local_old;
    }
    std::vector<MapEntry> mapping;
    for (const IdentityMapEntry& entry : identity_map) {
        const ValueResult<PinIdentity> old_identity = read_identity(
            package, entry.old_identity.pin_id, entry.old_identity.owning_node, "identity_map");
        if (!old_identity) {
            return std::unexpected(old_identity.error());
        }
        const ValueResult<PinIdentity> new_identity = read_identity(
            package, entry.new_identity.pin_id, entry.new_identity.owning_node, "identity_map");
        if (!new_identity) {
            return std::unexpected(new_identity.error());
        }
        if (!contains_identity(graph_old, *old_identity)) {
            return std::unexpected(input_error("Identity map source is not a graph pin"));
        }
        for (const MapEntry& existing : mapping) {
            if (same_identity(existing.old_identity, *old_identity)) {
                return std::unexpected(input_error("Duplicate identity map source"));
            }
            if (same_identity(existing.new_identity, *new_identity)) {
                return std::unexpected(input_error("Duplicate identity map target"));
            }
        }
        mapping.push_back(MapEntry{*old_identity, *new_identity});
    }
    for (const MapEntry& start : mapping) {
        PinIdentity current = start.new_identity;
        for (std::size_t step = 0U; step <= mapping.size(); ++step) {
            bool found = false;
            for (const MapEntry& next : mapping) {
                if (same_identity(current, next.old_identity)) {
                    if (same_identity(next.new_identity, start.old_identity) ||
                        step == mapping.size()) {
                        return std::unexpected(input_error("Cyclic pin identity map"));
                    }
                    current = next.new_identity;
                    found = true;
                    break;
                }
            }
            if (!found) {
                break;
            }
        }
    }
    std::vector<PinIdentity> final_universe;
    for (const PinIdentity& old_identity : graph_old) {
        const ValueResult<PinIdentity> mapped = map_identity(old_identity, mapping);
        if (!mapped) {
            return std::unexpected(input_error("Pin identity map failed"));
        }
        if (contains_identity(final_universe, *mapped)) {
            return std::unexpected(input_error("Pin identity remap produces duplicate identities"));
        }
        final_universe.push_back(*mapped);
    }
    for (PinWork& pin : *parsed_pins) {
        if (pin.is_null) {
            continue;
        }
        const ValueResult<PinIdentity> mapped = map_identity(pin.identity, mapping);
        if (!mapped) {
            return std::unexpected(input_error("Pin identity map failed"));
        }
        if (!contains_identity(final_universe, *mapped)) {
            return std::unexpected(input_error("Remapped pin identity is outside graph_pins"));
        }
        pin.final_identity = *mapped;
    }
    for (PinWork& pin : *parsed_pins) {
        if (pin.is_null) {
            continue;
        }
        ValueResult<std::vector<PinRef>> linked =
            remap_ref_list(package, pin.pin.linked_to, mapping, final_universe, pin.final_identity);
        if (!linked) {
            return std::unexpected(linked.error());
        }
        ValueResult<std::vector<PinRef>> sub =
            remap_ref_list(package, pin.pin.sub_pins, mapping, final_universe, pin.final_identity);
        if (!sub) {
            return std::unexpected(sub.error());
        }
        pin.pin.linked_to.entries.clear();
        pin.pin.linked_to.entries.reserve(linked->size());
        for (const PinRef& ref : *linked) {
            pin.pin.linked_to.entries.push_back(DecodedBlueprintPinRef{
                static_cast<BlueprintPinRefKind>(ref.kind), ref.owning_node, ref.pin_id});
        }
        pin.pin.sub_pins.entries.clear();
        pin.pin.sub_pins.entries.reserve(sub->size());
        for (const PinRef& ref : *sub) {
            pin.pin.sub_pins.entries.push_back(DecodedBlueprintPinRef{
                static_cast<BlueprintPinRefKind>(ref.kind), ref.owning_node, ref.pin_id});
        }
        if (pin.pin.parent_pin.kind != BlueprintPinRefKind::null_reference) {
            ValueResult<PinRef> parent = remap_link_ref(package, pin.pin.parent_pin, mapping,
                                                        final_universe, pin.final_identity);
            if (!parent) {
                return std::unexpected(parent.error());
            }
        }
        if (pin.pin.reference_pass_through.kind != BlueprintPinRefKind::null_reference) {
            ValueResult<PinRef> pass = remap_link_ref(package, pin.pin.reference_pass_through,
                                                      mapping, final_universe, pin.final_identity);
            if (!pass) {
                return std::unexpected(pass.error());
            }
        }
    }
    std::vector<PinIdentity> update_from;
    std::vector<PinIdentity> update_to;
    for (const LinkUpdate& update : updates) {
        const ValueResult<PinIdentity> from =
            read_identity(package, update.from.pin_id, update.from.owning_node, "updates");
        if (!from) {
            return std::unexpected(from.error());
        }
        const ValueResult<PinIdentity> to =
            read_identity(package, update.to.pin_id, update.to.owning_node, "updates");
        if (!to) {
            return std::unexpected(to.error());
        }
        if (same_identity(*from, *to)) {
            return std::unexpected(input_error("Pin link update cannot target itself"));
        }
        bool source_local = false;
        for (const PinWork& pin : *parsed_pins) {
            if (!pin.is_null && same_identity(pin.final_identity, *from)) {
                source_local = true;
                break;
            }
        }
        if (!source_local) {
            return std::unexpected(input_error("Pin link update source is absent from pins array"));
        }
        if (!contains_identity(final_universe, *to)) {
            return std::unexpected(input_error("Pin link update target is dangling"));
        }
        for (std::size_t prior = 0U; prior < update_from.size(); ++prior) {
            if (same_identity(update_from[prior], *from) && same_identity(update_to[prior], *to)) {
                return std::unexpected(input_error("Duplicate pin link update"));
            }
        }
        update_from.push_back(*from);
        update_to.push_back(*to);
        PinWork* source = nullptr;
        PinWork* mirrored = nullptr;
        for (PinWork& pin : *parsed_pins) {
            if (pin.is_null) {
                continue;
            }
            if (same_identity(pin.final_identity, *from)) {
                source = &pin;
            }
            if (same_identity(pin.final_identity, *to)) {
                mirrored = &pin;
            }
        }
        if (source == nullptr) {
            return std::unexpected(input_error("Pin link update source is absent"));
        }
        if (contains_decoded_ref(source->pin.linked_to, *to)) {
            return std::unexpected(input_error("Duplicate pin link"));
        }
        DecodedBlueprintPinRef new_ref;
        new_ref.kind = BlueprintPinRefKind::record;
        new_ref.owning_node = to->owning_node;
        new_ref.pin_id = to->pin_id;
        source->pin.linked_to.entries.push_back(new_ref);
        if (mirrored != nullptr && !same_identity(mirrored->final_identity, *from) &&
            !contains_decoded_ref(mirrored->pin.linked_to, *from)) {
            DecodedBlueprintPinRef mirror_ref;
            mirror_ref.kind = BlueprintPinRefKind::record;
            mirror_ref.owning_node = from->owning_node;
            mirror_ref.pin_id = from->pin_id;
            mirrored->pin.linked_to.entries.push_back(mirror_ref);
        }
    }
    std::vector<PinDesc> descs(parsed_pins->size());
    std::vector<std::vector<PinRef>> linked(parsed_pins->size());
    std::vector<std::vector<PinRef>> sub(parsed_pins->size());
    std::vector<PinArrayEntry> entries(parsed_pins->size());
    for (std::size_t index = 0U; index < parsed_pins->size(); ++index) {
        entries[index] = PinArrayEntry{};
        if ((*parsed_pins)[index].is_null) {
            entries[index].is_null = true;
            continue;
        }
        ValueResult<PinDesc> desc =
            build_pin_desc((*parsed_pins)[index], linked[index], sub[index]);
        if (!desc) {
            return std::unexpected(desc.error());
        }
        descs[index] = std::move(*desc);
        entries[index].pin = &descs[index];
    }
    return blueprint_encode::encode_pin_array(package, std::span<const PinArrayEntry>(entries),
                                              format);
}

} // namespace libuasset::blueprint_link_edit
