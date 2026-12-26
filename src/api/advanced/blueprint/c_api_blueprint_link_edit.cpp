#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/package/name_types.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_encode_convert.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_decode.h"
#include "blueprint/blueprint_encode.h"
#include "blueprint/blueprint_wire.h"
#include "format/binary_io.h"
#include "package/package_tables.h"

namespace {

using libuasset::BlueprintFormat;
using libuasset::BlueprintPinRefKind;
using libuasset::DecodedBlueprintPin;
using libuasset::DecodedBlueprintPinRef;
using libuasset::DecodedBlueprintPinRefList;
using libuasset::Guid;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "blueprint-graph-write";
constexpr std::size_t GGuidBytes = 16U;
constexpr std::uint64_t GMaxPins = 65536U;

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return tagged_error(error, code, message, GSection);
}

libuasset::Error input_error(const char* message) {
    return libuasset::make_error(libuasset::ErrorCategory::invalid_argument, message, GSection);
}

libuasset::Error malformed_error(const char* message) {
    return libuasset::make_error(libuasset::ErrorCategory::malformed_property, message, GSection);
}

bool guid_zero(const Guid& guid) {
    return guid == Guid{};
}

struct Identity {
    std::int32_t owner = 0;
    Guid id;
};

bool same_identity(const Identity& left, const Identity& right) {
    return left.owner == right.owner && left.id == right.id;
}

struct MapEntry {
    Identity old_identity;
    Identity new_identity;
};

struct PinWork {
    bool is_null = false;
    DecodedBlueprintPin pin;
    std::span<const std::uint8_t> body;
    Identity identity;
    Identity final_identity;
};

bool contains_identity(const std::vector<Identity>& items, const Identity& value) {
    for (const Identity& item : items) {
        if (same_identity(item, value)) {
            return true;
        }
    }
    return false;
}

bool validate_ref(const libuasset::Package& package, std::int32_t index, const char* field,
                  libuasset::Error& out_error) {
    const libuasset::PackageIndexClassification classified =
        libuasset::classify_package_index(index, package.export_count(), package.import_count());
    if (!classified.valid) {
        out_error =
            libuasset::make_error(libuasset::ErrorCategory::invalid_argument,
                                  std::string(field) + " package index is out of range", GSection);
        return false;
    }
    return true;
}

ValueResult<Identity> read_identity(const libuasset::Package& package,
                                    const std::uint8_t pin_id[GGuidBytes], std::int32_t owning_node,
                                    const char* field) {
    libuasset::Error error =
        libuasset::make_error(libuasset::ErrorCategory::invalid_argument, "", GSection);
    if (!validate_ref(package, owning_node, field, error)) {
        return std::unexpected(error);
    }
    const Guid id = libuasset::c_api_blueprint_detail::load_guid_bytes(pin_id);
    if (guid_zero(id)) {
        return std::unexpected(input_error("Pin identity GUID must be nonzero"));
    }
    return Identity{owning_node, id};
}

ValueResult<Identity> map_identity(const Identity& source, const std::vector<MapEntry>& mapping) {
    for (const MapEntry& entry : mapping) {
        if (same_identity(entry.old_identity, source)) {
            return entry.new_identity;
        }
    }
    return source;
}

ValueResult<std::vector<PinWork>> parse_pins(const libuasset::Package& package,
                                             std::span<const std::uint8_t> data,
                                             const BlueprintFormat& format) {
    libuasset::BinaryReader reader(data, format.swapped);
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
        const libuasset::Status null_status =
            libuasset::blueprint_wire::read_bool_field(reader, "bNullPtr", is_null);
        if (!null_status) {
            return std::unexpected(null_status.error());
        }
        if (is_null) {
            work.is_null = true;
            entries.push_back(std::move(work));
            continue;
        }
        std::int32_t header_owner = 0;
        const libuasset::Status owner_status =
            libuasset::blueprint_wire::read_i32_field(reader, "OwningNode", header_owner);
        if (!owner_status) {
            return std::unexpected(owner_status.error());
        }
        libuasset::Error ref_error =
            libuasset::make_error(libuasset::ErrorCategory::invalid_argument, "", GSection);
        if (!validate_ref(package, header_owner, "OwningNode", ref_error)) {
            return std::unexpected(ref_error);
        }
        Guid header_guid;
        const libuasset::Status guid_status =
            libuasset::blueprint_wire::read_guid_field(reader, "PinId", header_guid);
        if (!guid_status) {
            return std::unexpected(guid_status.error());
        }
        const std::uint64_t body_start = reader.position();
        const std::span<const std::uint8_t> remaining =
            data.subspan(static_cast<std::size_t>(body_start));
        std::size_t consumed = 0U;
        ValueResult<DecodedBlueprintPin> decoded =
            libuasset::decode_blueprint_pin(package, remaining, format, consumed);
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
        work.identity = Identity{header_owner, header_guid};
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
uasset_status remap_link_ref(const libuasset::Package& package, DecodedBlueprintPinRef& ref,
                             const std::vector<MapEntry>& mapping,
                             const std::vector<Identity>& universe, const Identity& self) {
    if (ref.kind == BlueprintPinRefKind::null_reference) {
        return UASSET_OK;
    }
    if (ref.kind != BlueprintPinRefKind::record) {
        return fail(nullptr, UASSET_ERROR_INVALID_ARGUMENT, "Unsupported pin reference kind");
    }
    const Identity old_identity{ref.owning_node, ref.pin_id};
    if (guid_zero(old_identity.id)) {
        return fail(nullptr, UASSET_ERROR_INVALID_ARGUMENT, "Pin reference GUID must be nonzero");
    }
    libuasset::Error error =
        libuasset::make_error(libuasset::ErrorCategory::invalid_argument, "", GSection);
    if (!validate_ref(package, ref.owning_node, "PinReference", error)) {
        return fail(nullptr, UASSET_ERROR_INVALID_ARGUMENT, error.message.c_str());
    }
    const ValueResult<Identity> mapped = map_identity(old_identity, mapping);
    if (!mapped) {
        return fail(nullptr, UASSET_ERROR_INVALID_ARGUMENT, "Pin reference remap failed");
    }
    if (same_identity(*mapped, self)) {
        return fail(nullptr, UASSET_ERROR_INVALID_ARGUMENT, "Pin reference cannot target itself");
    }
    if (!contains_identity(universe, *mapped)) {
        return fail(nullptr, UASSET_ERROR_INVALID_ARGUMENT,
                    "Pin reference points to an absent graph pin");
    }
    ref.owning_node = mapped->owner;
    ref.pin_id = mapped->id;
    return UASSET_OK;
}

uasset_status remap_ref_list(const libuasset::Package& package, DecodedBlueprintPinRefList& list,
                             const std::vector<MapEntry>& mapping,
                             const std::vector<Identity>& universe, const Identity& self) {
    std::vector<Identity> seen;
    for (DecodedBlueprintPinRef& entry : list.entries) {
        const uasset_status status = remap_link_ref(package, entry, mapping, universe, self);
        if (status != UASSET_OK) {
            return status;
        }
        if (entry.kind != BlueprintPinRefKind::record) {
            continue;
        }
        const Identity current{entry.owning_node, entry.pin_id};
        if (contains_identity(seen, current)) {
            return fail(nullptr, UASSET_ERROR_INVALID_ARGUMENT, "Duplicate pin link reference");
        }
        seen.push_back(current);
    }
    return UASSET_OK;
}

bool contains_decoded_ref(const DecodedBlueprintPinRefList& list, const Identity& target) {
    for (const DecodedBlueprintPinRef& entry : list.entries) {
        if (entry.kind == BlueprintPinRefKind::record &&
            same_identity(Identity{entry.owning_node, entry.pin_id}, target)) {
            return true;
        }
    }
    return false;
}

libuasset::blueprint_encode::PinRef decoded_pin_ref(const DecodedBlueprintPinRef& ref) {
    libuasset::blueprint_encode::PinRef result;

    result.kind = static_cast<std::uint32_t>(ref.kind);
    result.owning_node = ref.kind == BlueprintPinRefKind::record ? ref.owning_node : 0;
    if (ref.kind == BlueprintPinRefKind::record) {
        result.pin_id = ref.pin_id;
    }
    return result;
}

uasset_status build_pin_desc(const PinWork& work, libuasset::blueprint_encode::PinDesc& desc,
                             std::vector<libuasset::blueprint_encode::PinRef>& linked_refs,
                             std::vector<libuasset::blueprint_encode::PinRef>& sub_refs) {
    const DecodedBlueprintPin& source = work.pin;
    desc = libuasset::blueprint_encode::PinDesc{};

    desc.struct_size_invalid = false;
    desc.owning_node = work.final_identity.owner;
    desc.pin_id = work.final_identity.id;

    desc.pin_name = source.pin_name_ref;
    desc.pin_name_text = {source.pin_name.data(), source.pin_name.size()};

    if (source.friendly_name.present) {
        if (source.friendly_name.offset > work.body.size() ||
            source.friendly_name.size > work.body.size() - source.friendly_name.offset) {
            return fail(nullptr, UASSET_ERROR_MALFORMED_PROPERTY,
                        "FriendlyName FText span exceeds pin body");
        }
        desc.friendly_name = libuasset::c_api_blueprint_detail::text_span(
            uasset_blueprint_text_span{source.friendly_name.offset,
                                       source.friendly_name.size,
                                       source.friendly_name.flags,
                                       source.friendly_name.history,
                                       1U,
                                       {0U, 0U}});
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
    if (!source.default_text_value.present) {
        return fail(nullptr, UASSET_ERROR_MALFORMED_PROPERTY, "DefaultTextValue span is absent");
    }
    if (source.default_text_value.offset > work.body.size() ||
        source.default_text_value.size > work.body.size() - source.default_text_value.offset) {
        return fail(nullptr, UASSET_ERROR_MALFORMED_PROPERTY,
                    "DefaultTextValue FText span exceeds pin body");
    }
    desc.default_text_value = libuasset::c_api_blueprint_detail::text_span(
        uasset_blueprint_text_span{source.default_text_value.offset,
                                   source.default_text_value.size,
                                   source.default_text_value.flags,
                                   source.default_text_value.history,
                                   1U,
                                   {0U, 0U}});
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
    desc.linked_to = std::span<const libuasset::blueprint_encode::PinRef>(linked_refs);

    desc.sub_pins = std::span<const libuasset::blueprint_encode::PinRef>(sub_refs);

    desc.parent_pin = decoded_pin_ref(source.parent_pin);
    desc.reference_pass_through_connection = decoded_pin_ref(source.reference_pass_through);
    if (source.has_persistent_guid) {
        desc.persistent_guid = source.persistent_guid;
    }
    desc.flags = source.flags;
    return UASSET_OK;
}

uasset_status publish(const std::vector<std::uint8_t>& bytes, std::uint8_t** out_data,
                      std::size_t* out_size, uasset_error* error) {
    std::uint8_t* buffer = static_cast<std::uint8_t*>(std::malloc(bytes.size()));
    if (buffer == nullptr) {
        return fail(error, UASSET_ERROR_INTERNAL, "Blueprint link edit output allocation failed");
    }
    std::memcpy(buffer, bytes.data(), bytes.size());
    *out_data = buffer;
    *out_size = bytes.size();
    return UASSET_OK;
}

} // namespace

uasset_status uasset_blueprint_pin_array_edit_links(
    const uasset_package* package, const uasset_blueprint_format* format,
    const std::uint8_t* pins_bytes, std::size_t pins_size,
    const uasset_blueprint_pin_identity* graph_pins, std::size_t graph_pin_count,
    const uasset_blueprint_link_update* updates, std::size_t update_count,
    const uasset_blueprint_link_identity* identity_map, std::size_t identity_count,
    std::uint8_t** out_data, std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || pins_bytes == nullptr ||
                pins_size == 0U || out_data == nullptr || out_size == nullptr ||
                (update_count > 0U && updates == nullptr) ||
                (identity_count > 0U && identity_map == nullptr) ||
                (graph_pin_count > 0U && graph_pins == nullptr)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format, pins bytes, update inputs and outputs are required");
            }
            if (graph_pin_count > GMaxPins || update_count > GMaxPins ||
                identity_count > GMaxPins) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Pin link edit input exceeds the entry cap");
            }
            const ValueResult<BlueprintFormat> parsed =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            const BlueprintFormat& fmt = *parsed;
            ValueResult<std::vector<PinWork>> parsed_pins =
                parse_pins(package->package, {pins_bytes, pins_size}, fmt);
            if (!parsed_pins) {
                return set_error(error, parsed_pins.error());
            }
            std::vector<PinWork>& work = *parsed_pins;
            std::vector<Identity> local_old;
            for (PinWork& pin : work) {
                if (pin.is_null) {
                    continue;
                }
                std::uint8_t id_bytes[GGuidBytes] = {};
                libuasset::c_api_blueprint_detail::store_guid_bytes(pin.identity.id, id_bytes);
                const ValueResult<Identity> identity =
                    read_identity(package->package, id_bytes, pin.identity.owner, "OwningNode");
                if (!identity) {
                    return set_error(error, identity.error());
                }
                if (contains_identity(local_old, *identity)) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Duplicate owning-node pin identity");
                }
                local_old.push_back(*identity);
            }
            std::vector<Identity> graph_old;
            if (graph_pin_count > 0U) {
                for (std::size_t index = 0U; index < graph_pin_count; ++index) {
                    const ValueResult<Identity> identity =
                        read_identity(package->package, graph_pins[index].pin_id,
                                      graph_pins[index].owning_node, "graph_pins");
                    if (!identity) {
                        return set_error(error, identity.error());
                    }
                    if (contains_identity(graph_old, *identity)) {
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Duplicate graph pin identity");
                    }
                    graph_old.push_back(*identity);
                }
                for (const Identity& local : local_old) {
                    if (!contains_identity(graph_old, local)) {
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Pins array contains a pin absent from graph_pins");
                    }
                }
            } else {
                graph_old = local_old;
            }
            std::vector<MapEntry> mapping;
            for (std::size_t index = 0U; index < identity_count; ++index) {
                const uasset_blueprint_link_identity& entry = identity_map[index];
                const ValueResult<Identity> old_identity = read_identity(
                    package->package, entry.old_pin_id, entry.old_owning_node, "identity_map");
                if (!old_identity) {
                    return set_error(error, old_identity.error());
                }
                const ValueResult<Identity> new_identity = read_identity(
                    package->package, entry.new_pin_id, entry.new_owning_node, "identity_map");
                if (!new_identity) {
                    return set_error(error, new_identity.error());
                }
                if (!contains_identity(graph_old, *old_identity)) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Identity map source is not a graph pin");
                }
                for (const MapEntry& existing : mapping) {
                    if (same_identity(existing.old_identity, *old_identity)) {
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Duplicate identity map source");
                    }
                    if (same_identity(existing.new_identity, *new_identity)) {
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Duplicate identity map target");
                    }
                }
                mapping.push_back(MapEntry{*old_identity, *new_identity});
            }
            for (const MapEntry& start : mapping) {
                Identity current = start.new_identity;
                for (std::size_t step = 0U; step <= mapping.size(); ++step) {
                    bool found = false;
                    for (const MapEntry& next : mapping) {
                        if (same_identity(current, next.old_identity)) {
                            if (same_identity(next.new_identity, start.old_identity) ||
                                step == mapping.size()) {
                                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                            "Cyclic pin identity map");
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
            std::vector<Identity> final_universe;
            for (const Identity& old_identity : graph_old) {
                const ValueResult<Identity> mapped = map_identity(old_identity, mapping);
                if (!mapped) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Pin identity map failed");
                }
                if (contains_identity(final_universe, *mapped)) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Pin identity remap produces duplicate identities");
                }
                final_universe.push_back(*mapped);
            }
            for (PinWork& pin : work) {
                if (pin.is_null) {
                    continue;
                }
                const ValueResult<Identity> mapped = map_identity(pin.identity, mapping);
                if (!mapped) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Pin identity map failed");
                }
                if (!contains_identity(final_universe, *mapped)) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Remapped pin identity is outside graph_pins");
                }
                pin.final_identity = *mapped;
            }
            for (PinWork& pin : work) {
                if (pin.is_null) {
                    continue;
                }
                const uasset_status linked_status =
                    remap_ref_list(package->package, pin.pin.linked_to, mapping, final_universe,
                                   pin.final_identity);
                if (linked_status != UASSET_OK) {
                    return linked_status;
                }
                const uasset_status sub_status =
                    remap_ref_list(package->package, pin.pin.sub_pins, mapping, final_universe,
                                   pin.final_identity);
                if (sub_status != UASSET_OK) {
                    return sub_status;
                }
                if (pin.pin.parent_pin.kind != BlueprintPinRefKind::null_reference) {
                    const uasset_status parent_status =
                        remap_link_ref(package->package, pin.pin.parent_pin, mapping,
                                       final_universe, pin.final_identity);
                    if (parent_status != UASSET_OK) {
                        return parent_status;
                    }
                }
                if (pin.pin.reference_pass_through.kind != BlueprintPinRefKind::null_reference) {
                    const uasset_status pass_status =
                        remap_link_ref(package->package, pin.pin.reference_pass_through, mapping,
                                       final_universe, pin.final_identity);
                    if (pass_status != UASSET_OK) {
                        return pass_status;
                    }
                }
            }
            std::vector<Identity> update_from;
            std::vector<Identity> update_to;
            for (std::size_t index = 0U; index < update_count; ++index) {
                const uasset_blueprint_link_update& update = updates[index];
                const ValueResult<Identity> from = read_identity(
                    package->package, update.from_pin_id, update.from_owning_node, "updates");
                if (!from) {
                    return set_error(error, from.error());
                }
                const ValueResult<Identity> to = read_identity(package->package, update.to_pin_id,
                                                               update.to_owning_node, "updates");
                if (!to) {
                    return set_error(error, to.error());
                }
                if (same_identity(*from, *to)) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Pin link update cannot target itself");
                }
                bool source_local = false;
                for (const PinWork& pin : work) {
                    if (!pin.is_null && same_identity(pin.final_identity, *from)) {
                        source_local = true;
                        break;
                    }
                }
                if (!source_local) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Pin link update source is absent from pins array");
                }
                if (!contains_identity(final_universe, *to)) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Pin link update target is dangling");
                }
                for (std::size_t prior = 0U; prior < index; ++prior) {
                    if (same_identity(update_from[prior], *from) &&
                        same_identity(update_to[prior], *to)) {
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Duplicate pin link update");
                    }
                }
                update_from.push_back(*from);
                update_to.push_back(*to);
                PinWork* source = nullptr;
                PinWork* mirrored = nullptr;
                for (PinWork& pin : work) {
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
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                                "Pin link update source is absent");
                }
                if (contains_decoded_ref(source->pin.linked_to, *to)) {
                    return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Duplicate pin link");
                }
                DecodedBlueprintPinRef new_ref;
                new_ref.kind = BlueprintPinRefKind::record;
                new_ref.owning_node = to->owner;
                new_ref.pin_id = to->id;
                source->pin.linked_to.entries.push_back(new_ref);
                if (mirrored != nullptr && !same_identity(mirrored->final_identity, *from) &&
                    !contains_decoded_ref(mirrored->pin.linked_to, *from)) {
                    DecodedBlueprintPinRef mirror_ref;
                    mirror_ref.kind = BlueprintPinRefKind::record;
                    mirror_ref.owning_node = from->owner;
                    mirror_ref.pin_id = from->id;
                    mirrored->pin.linked_to.entries.push_back(mirror_ref);
                }
            }
            std::vector<libuasset::blueprint_encode::PinDesc> descs(work.size());
            std::vector<std::vector<libuasset::blueprint_encode::PinRef>> linked(work.size());
            std::vector<std::vector<libuasset::blueprint_encode::PinRef>> sub(work.size());
            std::vector<libuasset::blueprint_encode::PinArrayEntry> entries(work.size());
            for (std::size_t index = 0U; index < work.size(); ++index) {
                entries[index] = libuasset::blueprint_encode::PinArrayEntry{};
                if (work[index].is_null) {
                    entries[index].is_null = true;
                    continue;
                }
                const uasset_status status =
                    build_pin_desc(work[index], descs[index], linked[index], sub[index]);
                if (status != UASSET_OK) {
                    return status;
                }
                entries[index].pin = &descs[index];
            }
            const ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::blueprint_encode::encode_pin_array(
                    package->package,
                    std::span<const libuasset::blueprint_encode::PinArrayEntry>(entries), fmt);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected Blueprint pin link edit failure");
}
