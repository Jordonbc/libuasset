#include <libuasset/advanced/blueprint/blueprint_graph.h>
#include <libuasset/advanced/package/name_types.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_decode.h"
#include "blueprint/blueprint_encode.h"
#include "blueprint/blueprint_wire.h"
#include "format/binary_io.h"
#include "package/package_tables.h"

namespace {

using libuasset::BlueprintFormat;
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

Guid guid_from_bytes(const std::uint8_t bytes[GGuidBytes]) {
    std::uint32_t words[4] = {0U, 0U, 0U, 0U};
    for (std::size_t word = 0U; word < 4U; ++word) {
        std::uint32_t value = 0U;
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            value |= static_cast<std::uint32_t>(bytes[word * 4U + byte])
                     << static_cast<std::uint32_t>(8U * byte);
        }
        words[word] = value;
    }
    return Guid{words[0], words[1], words[2], words[3]};
}

std::vector<std::uint8_t> guid_bytes(const Guid& guid) {
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    std::vector<std::uint8_t> out(GGuidBytes);
    for (std::size_t word = 0U; word < 4U; ++word) {
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>((words[word] >> (8U * byte)) & 0xFFU);
        }
    }
    return out;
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
    const Guid id = guid_from_bytes(pin_id);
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
    if (ref.kind == UASSET_BLUEPRINT_PIN_REF_NULL) {
        return UASSET_OK;
    }
    if (ref.kind != UASSET_BLUEPRINT_PIN_REF_RECORD) {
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
        if (entry.kind != UASSET_BLUEPRINT_PIN_REF_RECORD) {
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
        if (entry.kind == UASSET_BLUEPRINT_PIN_REF_RECORD &&
            same_identity(Identity{entry.owning_node, entry.pin_id}, target)) {
            return true;
        }
    }
    return false;
}

uasset_blueprint_pin_ref public_ref(const DecodedBlueprintPinRef& ref) {
    uasset_blueprint_pin_ref result{};
    result.struct_size = static_cast<std::uint32_t>(sizeof(result));
    result.kind = ref.kind;
    result.owning_node = ref.kind == UASSET_BLUEPRINT_PIN_REF_RECORD ? ref.owning_node : 0;
    if (ref.kind == UASSET_BLUEPRINT_PIN_REF_RECORD) {
        const std::vector<std::uint8_t> bytes = guid_bytes(ref.pin_id);
        std::memcpy(result.pin_id, bytes.data(), GGuidBytes);
    }
    return result;
}

uasset_status build_pin_desc(const PinWork& work, const BlueprintFormat& format,
                         uasset_blueprint_pin_desc& desc,
                         std::vector<uasset_blueprint_pin_ref>& linked_refs,
                         std::vector<uasset_blueprint_pin_ref>& sub_refs) {
    const DecodedBlueprintPin& source = work.pin;
    desc = uasset_blueprint_pin_desc{};
    desc.struct_size = static_cast<std::uint32_t>(sizeof(desc));
    desc.owning_node = work.final_identity.owner;
    const std::vector<std::uint8_t> id_bytes = guid_bytes(work.final_identity.id);
    std::memcpy(desc.pin_id, id_bytes.data(), GGuidBytes);
    desc.pin_name = uasset_name_ref{source.pin_name_ref.index, source.pin_name_ref.number};
    desc.pin_name_text = source.pin_name.c_str();
    desc.pin_name_text_size = source.pin_name.size();
    if (source.friendly_name.present) {
        if (source.friendly_name.offset > work.body.size() ||
            source.friendly_name.size > work.body.size() - source.friendly_name.offset) {
            return fail(nullptr, UASSET_ERROR_MALFORMED_PROPERTY,
                        "FriendlyName FText span exceeds pin body");
        }
        desc.friendly_name = work.body.data() + source.friendly_name.offset;
        desc.friendly_name_size = static_cast<std::size_t>(source.friendly_name.size);
    }
    desc.source_index = source.source_index;
    desc.pin_tool_tip = source.pin_tool_tip.c_str();
    desc.pin_tool_tip_size = source.pin_tool_tip.size();
    desc.direction = source.direction;
    desc.pin_type.struct_size = static_cast<std::uint32_t>(sizeof(desc.pin_type));
    desc.pin_type.pin_category = uasset_name_ref{source.pin_type.pin_category_ref.index,
                                             source.pin_type.pin_category_ref.number};
    desc.pin_type.pin_sub_category = uasset_name_ref{source.pin_type.pin_sub_category_ref.index,
                                                 source.pin_type.pin_sub_category_ref.number};
    desc.pin_type.pin_category_text = source.pin_type.pin_category.c_str();
    desc.pin_type.pin_category_text_size = source.pin_type.pin_category.size();
    desc.pin_type.pin_sub_category_text = source.pin_type.pin_sub_category.c_str();
    desc.pin_type.pin_sub_category_text_size = source.pin_type.pin_sub_category.size();
    desc.pin_type.pin_sub_category_object = source.pin_type.pin_sub_category_object;
    desc.pin_type.container_type = source.pin_type.container_type;
    desc.pin_type.is_reference = source.pin_type.is_reference ? 1U : 0U;
    desc.pin_type.is_weak_pointer = source.pin_type.is_weak_pointer ? 1U : 0U;
    desc.pin_type.is_const = source.pin_type.is_const ? 1U : 0U;
    desc.pin_type.is_uobject_wrapper = source.pin_type.is_uobject_wrapper ? 1U : 0U;
    desc.pin_type.is_single_precision = source.pin_type.is_single_precision ? 1U : 0U;
    desc.pin_type.member_parent = source.pin_type.member_parent_ref;
    desc.pin_type.member_name =
        uasset_name_ref{source.pin_type.member_name.index, source.pin_type.member_name.number};
    const std::vector<std::uint8_t> member_bytes = guid_bytes(source.pin_type.member_guid);
    std::memcpy(desc.pin_type.member_guid, member_bytes.data(), GGuidBytes);
    desc.pin_type.terminal.category = uasset_name_ref{source.pin_type.terminal.category_ref.index,
                                                  source.pin_type.terminal.category_ref.number};
    desc.pin_type.terminal.sub_category =
        uasset_name_ref{source.pin_type.terminal.sub_category_ref.index,
                    source.pin_type.terminal.sub_category_ref.number};
    desc.pin_type.terminal.sub_category_object = source.pin_type.terminal.sub_category_object;
    desc.pin_type.terminal.is_const = source.pin_type.terminal.is_const ? 1U : 0U;
    desc.pin_type.terminal.is_weak_pointer = source.pin_type.terminal.is_weak_pointer ? 1U : 0U;
    desc.pin_type.terminal.is_uobject_wrapper =
        source.pin_type.terminal.is_uobject_wrapper ? 1U : 0U;
    desc.default_value = source.default_value.c_str();
    desc.default_value_size = source.default_value.size();
    desc.autogenerated_default_value = source.autogenerated_default_value.c_str();
    desc.autogenerated_default_value_size = source.autogenerated_default_value.size();
    desc.default_object = source.default_object;
    if (!source.default_text_value.present) {
        return fail(nullptr, UASSET_ERROR_MALFORMED_PROPERTY, "DefaultTextValue span is absent");
    }
    if (source.default_text_value.offset > work.body.size() ||
        source.default_text_value.size > work.body.size() - source.default_text_value.offset) {
        return fail(nullptr, UASSET_ERROR_MALFORMED_PROPERTY,
                    "DefaultTextValue FText span exceeds pin body");
    }
    desc.default_text_value = work.body.data() + source.default_text_value.offset;
    desc.default_text_value_size = static_cast<std::size_t>(source.default_text_value.size);
    linked_refs.clear();
    for (const DecodedBlueprintPinRef& ref : source.linked_to.entries) {
        linked_refs.push_back(public_ref(ref));
    }
    sub_refs.clear();
    for (const DecodedBlueprintPinRef& ref : source.sub_pins.entries) {
        sub_refs.push_back(public_ref(ref));
    }
    desc.linked_to = linked_refs.empty() ? nullptr : linked_refs.data();
    desc.linked_to_count = linked_refs.size();
    desc.sub_pins = sub_refs.empty() ? nullptr : sub_refs.data();
    desc.sub_pins_count = sub_refs.size();
    desc.parent_pin = public_ref(source.parent_pin);
    desc.reference_pass_through_connection = public_ref(source.reference_pass_through);
    if (source.has_persistent_guid) {
        const std::vector<std::uint8_t> persistent = guid_bytes(source.persistent_guid);
        std::memcpy(desc.persistent_guid, persistent.data(), GGuidBytes);
    }
    desc.flags = source.flags;
    (void)format;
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
    const uasset_package* package, const uasset_blueprint_format* format, const std::uint8_t* pins_bytes,
    std::size_t pins_size, const uasset_blueprint_pin_identity* graph_pins, std::size_t graph_pin_count,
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
            const ValueResult<BlueprintFormat> parsed = libuasset::parse_blueprint_format(*format);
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
                const std::vector<std::uint8_t> id_bytes = guid_bytes(pin.identity.id);
                const ValueResult<Identity> identity = read_identity(
                    package->package, id_bytes.data(), pin.identity.owner, "OwningNode");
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
                if (pin.pin.parent_pin.kind != UASSET_BLUEPRINT_PIN_REF_NULL) {
                    const uasset_status parent_status =
                        remap_link_ref(package->package, pin.pin.parent_pin, mapping,
                                       final_universe, pin.final_identity);
                    if (parent_status != UASSET_OK) {
                        return parent_status;
                    }
                }
                if (pin.pin.reference_pass_through.kind != UASSET_BLUEPRINT_PIN_REF_NULL) {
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
                        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Duplicate pin link update");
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
                new_ref.kind = UASSET_BLUEPRINT_PIN_REF_RECORD;
                new_ref.owning_node = to->owner;
                new_ref.pin_id = to->id;
                source->pin.linked_to.entries.push_back(new_ref);
                if (mirrored != nullptr && !same_identity(mirrored->final_identity, *from) &&
                    !contains_decoded_ref(mirrored->pin.linked_to, *from)) {
                    DecodedBlueprintPinRef mirror_ref;
                    mirror_ref.kind = UASSET_BLUEPRINT_PIN_REF_RECORD;
                    mirror_ref.owning_node = from->owner;
                    mirror_ref.pin_id = from->id;
                    mirrored->pin.linked_to.entries.push_back(mirror_ref);
                }
            }
            std::vector<uasset_blueprint_pin_desc> descs(work.size());
            std::vector<std::vector<uasset_blueprint_pin_ref>> linked(work.size());
            std::vector<std::vector<uasset_blueprint_pin_ref>> sub(work.size());
            std::vector<uasset_blueprint_pin_array_entry> entries(work.size());
            for (std::size_t index = 0U; index < work.size(); ++index) {
                entries[index] = uasset_blueprint_pin_array_entry{};
                if (work[index].is_null) {
                    entries[index].is_null = 1U;
                    continue;
                }
                const uasset_status status =
                    build_pin_desc(work[index], fmt, descs[index], linked[index], sub[index]);
                if (status != UASSET_OK) {
                    return status;
                }
                entries[index].pin = &descs[index];
            }
            const ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::blueprint_encode::encode_pin_array(
                    package->package, {entries.data(), entries.size()}, fmt);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish(*encoded, out_data, out_size, error);
        },
        GSection, "Unexpected Blueprint pin link edit failure");
}
