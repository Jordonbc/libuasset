#include "schema/class_schema.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>

#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "objects/object_payload.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "class-schema";
constexpr std::uint32_t GNoNode = UINT32_MAX;

Error malformed(const std::string& message, std::uint64_t offset) {
    return make_error(ErrorCategory::malformed_property, message, GSection, offset);
}

bool has_top_level_boundary(const ClassLayoutSpec& layout) noexcept {
    for (const ClassFieldSpec& field : layout.fields) {
        if (field.kind == UASSET_CLASS_FIELD_TAGGED_STREAM_BOUNDARY) {
            return true;
        }
    }
    return false;
}

bool is_supported_kind(uasset_class_field_kind kind) noexcept {
    return kind >= UASSET_CLASS_FIELD_UINT8 && kind <= UASSET_CLASS_FIELD_NESTED_LAYOUT;
}

class LayoutDecoder {
  public:
    LayoutDecoder(const Package& package, const ClassSchemaRegistry& registry,
                  std::span<const std::uint8_t> payload, const ObjectPayloadSnapshot& frame,
                  bool allow_opaque_prefix, bool allow_opaque_tail, std::uint32_t export_index)
        : package_(package), registry_(registry), payload_(payload),
          reader_(payload, package.byte_swapped), frame_(frame),
          allow_opaque_prefix_(allow_opaque_prefix), allow_opaque_tail_(allow_opaque_tail),
          export_index_(export_index) {}

    ValueResult<ClassDecodeSnapshot> decode(const ClassLayoutSpec& layout,
                                            const ClassRegistrationSpec& registration,
                                            std::string class_path) {
        ClassDecodeSnapshot snapshot;
        snapshot.info.struct_size = sizeof(snapshot.info);
        snapshot.info.export_index = export_index_;
        snapshot.info.class_ref = frame_.info.class_ref;
        snapshot.info.object_flags = frame_.info.object_flags;
        snapshot.info.family = frame_.info.family;
        snapshot.info.version_ue5 = static_cast<std::uint32_t>(package_.summary.versions.ue5);
        snapshot.info.min_ue5 = registration.min_ue5;
        snapshot.info.max_ue5 = registration.max_ue5;
        snapshot.info.payload_size = payload_.size();
        snapshot.info.script_offset = frame_.info.script_offset;
        snapshot.info.script_size = frame_.info.script_size;
        snapshot.info.native_tail_offset = frame_.info.native_tail_offset;
        snapshot.info.native_tail_size = frame_.info.native_tail_size;
        snapshot.info.has_script_block = frame_.info.has_script_block;
        snapshot.info.has_lazy_marker = frame_.info.has_lazy_marker;
        snapshot.info.has_lazy_guid = frame_.info.has_lazy_guid;
        snapshot.info.is_class_default_object = frame_.info.is_class_default_object;
        snapshot.info.allow_opaque_tail = allow_opaque_tail_ ? 1U : 0U;
        snapshot.info.allow_opaque_prefix = allow_opaque_prefix_ ? 1U : 0U;
        for (std::size_t index = 0U; index < 4U; ++index) {
            snapshot.info.lazy_guid_words[index] = frame_.info.lazy_guid_words[index];
        }
        snapshot.class_path = std::move(class_path);
        snapshot.layout_name = layout.name;
        result_ = &snapshot;

        const bool has_boundary = has_top_level_boundary(layout);
        limit_ = has_boundary ? frame_.info.prefix_size : payload_.size();
        if (limit_ > payload_.size()) {
            return std::unexpected(malformed("Native prefix size exceeds payload", 0U));
        }
        const Status status = decode_layout(layout, 0U, GNoNode);
        if (!status) {
            return std::unexpected(status.error());
        }
        const std::uint64_t end_position = reader_.position();
        if (end_position > payload_.size()) {
            return std::unexpected(malformed("Layout consumed beyond payload", end_position));
        }
        const std::uint64_t remaining = payload_.size() - end_position;
        snapshot.info.opaque_tail_offset = end_position;
        snapshot.info.opaque_tail_size = remaining;
        if (remaining != 0U && !allow_opaque_tail_) {
            return std::unexpected(
                malformed("Layout does not consume trailing payload bytes", end_position));
        }
        snapshot.info.field_count = static_cast<std::uint32_t>(snapshot.fields.size());
        result_ = nullptr;
        return snapshot;
    }

  private:
    Status read_failure(const Status& status, const char* field) {
        std::uint64_t offset = reader_.position();
        if (!status && status.error().has_offset) {
            offset = status.error().offset;
        }
        return std::unexpected(
            malformed(std::string(field) + " is truncated or malformed", offset));
    }

    Status add_node(uasset_class_decoded_field_info info, const std::string& name,
                    const std::string& string_value) {
        const std::size_t max_nodes =
            bounded_limit(effective_max_value_nodes(package_.limits), GClassMaxDecodedNodes);
        if (result_->fields.size() >= max_nodes) {
            return std::unexpected(libuasset::bounded_limit_error(
                ErrorCategory::malformed_property, "Decoded class field node budget exceeded",
                GSection, reader_.position(), "class.layout", max_nodes));
        }
        result_->fields.push_back(info);
        result_->field_names.push_back(name);
        result_->field_strings.push_back(string_value);
        return {};
    }

    Status decode_layout(const ClassLayoutSpec& layout, std::uint32_t depth,
                         std::uint32_t parent_node) {
        const std::size_t max_depth =
            bounded_limit(effective_max_nesting_depth(package_.limits), GClassMaxNestedDepth);
        if (depth > max_depth) {
            return std::unexpected(libuasset::bounded_limit_error(
                ErrorCategory::malformed_property, "Nested class layout depth exceeds limit",
                GSection, reader_.position(), "class.layout", max_depth));
        }
        for (std::uint32_t field_index = 0U; field_index < layout.fields.size(); ++field_index) {
            const ClassFieldSpec& field = layout.fields[field_index];
            if (field.kind == UASSET_CLASS_FIELD_TAGGED_STREAM_BOUNDARY) {
                if (depth != 0U || boundary_seen_) {
                    return std::unexpected(
                        malformed("Tagged stream boundary is invalid here", reader_.position()));
                }
                const std::uint64_t position = reader_.position();
                if (position > frame_.info.prefix_size) {
                    return std::unexpected(
                        malformed("Native prefix fields consumed beyond prefix size", position));
                }
                const std::uint64_t gap = frame_.info.prefix_size - position;
                if (gap != 0U && !allow_opaque_prefix_) {
                    return std::unexpected(malformed("Unexplained native prefix bytes", position));
                }
                result_->info.opaque_prefix_offset = position;
                result_->info.opaque_prefix_size = gap;
                const Status seek = reader_.seek(frame_.info.native_tail_offset);
                if (!seek) {
                    return std::unexpected(
                        malformed("Frame native tail offset is invalid", position));
                }
                boundary_seen_ = true;
                limit_ = payload_.size();
                continue;
            }
            if (!is_supported_kind(field.kind)) {
                return std::unexpected(
                    malformed("Unsupported class field kind", reader_.position()));
            }
            for (std::uint32_t repeat = 0U; repeat < field.repeat_count; ++repeat) {
                const Status status = decode_field(field, field_index, repeat, depth, parent_node);
                if (!status) {
                    return status;
                }
            }
        }
        return {};
    }

    Status decode_field(const ClassFieldSpec& field, std::uint32_t field_index,
                        std::uint32_t repeat_index, std::uint32_t depth,
                        std::uint32_t parent_node) {
        const std::uint64_t start = reader_.position();
        uasset_class_decoded_field_info info{};
        info.struct_size = static_cast<std::uint32_t>(sizeof(info));
        info.kind = static_cast<std::uint32_t>(field.kind);
        info.field_index = field_index;
        info.parent_field = parent_node;
        info.depth = depth;
        info.repeat_index = repeat_index;
        info.offset = start;
        std::string string_value;
        Status status;
        switch (field.kind) {
        case UASSET_CLASS_FIELD_UINT8: {
            std::uint8_t value = 0U;
            status = reader_.read_u8(value);
            info.unsigned_value = value;
            break;
        }
        case UASSET_CLASS_FIELD_INT8: {
            std::int8_t value = 0;
            status = reader_.read_i8(value);
            info.signed_value = value;
            break;
        }
        case UASSET_CLASS_FIELD_UINT16: {
            std::uint16_t value = 0U;
            status = reader_.read_u16(value);
            info.unsigned_value = value;
            break;
        }
        case UASSET_CLASS_FIELD_INT16: {
            std::int16_t value = 0;
            status = reader_.read_i16(value);
            info.signed_value = value;
            break;
        }
        case UASSET_CLASS_FIELD_UINT32: {
            std::uint32_t value = 0U;
            status = reader_.read_u32(value);
            info.unsigned_value = value;
            break;
        }
        case UASSET_CLASS_FIELD_INT32: {
            std::int32_t value = 0;
            status = reader_.read_i32(value);
            info.signed_value = value;
            break;
        }
        case UASSET_CLASS_FIELD_UINT64: {
            std::uint64_t value = 0U;
            status = reader_.read_u64(value);
            info.unsigned_value = value;
            break;
        }
        case UASSET_CLASS_FIELD_INT64: {
            std::int64_t value = 0;
            status = reader_.read_i64(value);
            info.signed_value = value;
            break;
        }
        case UASSET_CLASS_FIELD_FLOAT32: {
            float value = 0.0F;
            status = reader_.read_f32(value);
            info.floating_value = value;
            break;
        }
        case UASSET_CLASS_FIELD_FLOAT64: {
            double value = 0.0;
            status = reader_.read_f64(value);
            info.floating_value = value;
            break;
        }
        case UASSET_CLASS_FIELD_BOOL32: {
            bool value = false;
            status = reader_.read_bool32(value);
            info.bool_value = value ? 1U : 0U;
            info.unsigned_value = value ? 1U : 0U;
            break;
        }
        case UASSET_CLASS_FIELD_FNAME: {
            NameRef reference;
            status = reader_.read_name_ref(reference);
            if (status) {
                if (package_.names.get(reference.index) == nullptr) {
                    return std::unexpected(
                        malformed("FName field index is out of range", reader_.position() - 8U));
                }
                info.name_ref = {reference.index, reference.number};
                info.has_name_ref = 1U;
            }
            break;
        }
        case UASSET_CLASS_FIELD_FSTRING: {
            ValueResult<FString> value = reader_.read_fstring(package_.limits);
            if (!value) {
                std::uint64_t offset = reader_.position();
                if (value.error().has_offset) {
                    offset = value.error().offset;
                }
                return std::unexpected(malformed("FString field is malformed", offset));
            }
            string_value = value->to_utf8();
            info.has_string = 1U;
            status = {};
            break;
        }
        case UASSET_CLASS_FIELD_PACKAGE_REF: {
            std::int32_t reference = 0;
            status = reader_.read_i32(reference);
            if (status) {
                const PackageIndexClassification classified = classify_package_index(
                    reference, static_cast<std::int32_t>(package_.export_count()),
                    static_cast<std::int32_t>(package_.import_count()));
                if (!classified.valid) {
                    return std::unexpected(
                        malformed("Package reference is out of range", reader_.position() - 4U));
                }
                info.package_ref = reference;
                info.signed_value = reference;
                info.has_package_ref = 1U;
            }
            break;
        }
        case UASSET_CLASS_FIELD_NESTED_LAYOUT: {
            const ClassLayoutSpec* nested = registry_.find_layout(field.nested_layout_name);
            if (nested == nullptr) {
                return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                                  "Nested class layout is not registered", GSection,
                                                  start));
            }
            const Status parent = add_node(info, field.name, string_value);
            if (!parent) {
                return parent;
            }
            const std::uint32_t node_index =
                static_cast<std::uint32_t>(result_->fields.size() - 1U);
            const Status nested_status = decode_layout(*nested, depth + 1U, node_index);
            if (!nested_status) {
                return nested_status;
            }
            result_->fields[node_index].size = reader_.position() - start;
            if (reader_.position() > limit_) {
                return std::unexpected(
                    malformed("Nested layout exceeded field region", reader_.position()));
            }
            return {};
        }
        default:
            return std::unexpected(malformed("Unsupported class field kind", start));
        }
        if (!status) {
            return read_failure(status, "Class layout field");
        }
        if (reader_.position() > limit_) {
            return std::unexpected(
                malformed("Class layout field exceeds region limit", reader_.position()));
        }
        info.size = reader_.position() - start;
        return add_node(info, field.name, string_value);
    }

    const Package& package_;
    const ClassSchemaRegistry& registry_;
    std::span<const std::uint8_t> payload_;
    BinaryReader reader_;
    const ObjectPayloadSnapshot& frame_;
    bool allow_opaque_prefix_ = false;
    bool allow_opaque_tail_ = false;
    std::uint32_t export_index_ = 0U;
    std::uint64_t limit_ = 0U;
    bool boundary_seen_ = false;
    ClassDecodeSnapshot* result_ = nullptr;
};

} // namespace

const ClassLayoutSpec* ClassSchemaRegistry::find_layout(const std::string& name) const noexcept {
    for (const ClassLayoutSpec& layout : layouts) {
        if (layout.name == name) {
            return &layout;
        }
    }
    return nullptr;
}

ValueResult<ClassDecodeSnapshot> decode_class_layout(const Package& package,
                                                     const ClassSchemaRegistry& registry,
                                                     std::uint32_t export_index) {
    const std::vector<ExportEntry>& exports = package.exports.entries();
    if (export_index >= exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = exports[export_index];
    std::string class_path;
    if (entry.class_index == 0) {
        class_path = "/Script/CoreUObject.Class";
    } else {
        ValueResult<std::string> resolved = resolve_object_path(package, entry.class_index, {});
        if (!resolved) {
            return std::unexpected(resolved.error());
        }
        class_path = std::move(*resolved);
    }
    const std::int32_t version_ue5 = package.summary.versions.ue5;
    const ClassRegistrationSpec* selected = nullptr;
    for (const ClassRegistrationSpec& registration : registry.classes) {
        if (registration.class_path != class_path) {
            continue;
        }
        if (registration.min_ue5 > 0 && version_ue5 < registration.min_ue5) {
            continue;
        }
        if (registration.max_ue5 > 0 && version_ue5 > registration.max_ue5) {
            continue;
        }
        selected = &registration;
        break;
    }
    if (selected == nullptr) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "No registered class layout matches class path and FileVersionUE5", GSection));
    }
    const ClassLayoutSpec* layout = registry.find_layout(selected->layout_name);
    if (layout == nullptr) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Registered class layout is missing", GSection));
    }
    ValueResult<ObjectPayloadSnapshot> frame = decode_object_payload(package, export_index);
    if (!frame) {
        return std::unexpected(frame.error());
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Export payload is unavailable", GSection));
    }
    LayoutDecoder decoder(package, registry, payload, *frame, selected->allow_opaque_prefix,
                          selected->allow_opaque_tail, export_index);
    return decoder.decode(*layout, *selected, std::move(class_path));
}

} // namespace libuasset
