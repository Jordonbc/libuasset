// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/kismet.h>

#include <algorithm>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/kismet_bytecode.h"
#include "blueprint/kismet_codec.h"
#include "format/binary_io.h"
#include <libuasset/advanced/objects/native_object.h>

/** Owned Kismet bytecode framing snapshot. */
struct uasset_kismet_bytecode {
    /** Export table index. */
    uint32_t export_index = 0U;
    /** Native object kind. */
    uint32_t native_kind = 0U;
    /** Stored ScriptBytecodeSize. */
    uint32_t script_bytecode_size = 0U;
    /** Stored SerializedScriptSize. */
    uint32_t serialized_script_size = 0U;
    /** Nonzero when a bytecode section was present. */
    uint8_t has_script_bytecode = 0U;
    /** Copied bytecode bytes. */
    std::vector<uint8_t> bytes;
    /** Nonzero when offsets were derived and verified against the payload. */
    uint8_t offset_known = 0U;
    /** Verified payload-relative ScriptBytecodeSize field offset. */
    uint64_t sizes_offset = 0U;
    /** Verified payload-relative bytecode start offset. */
    uint64_t bytecode_offset = 0U;
    /** Verified payload-relative bytecode end offset. */
    uint64_t bytecode_end_offset = 0U;
};

/** One flattened instruction with its pre-order depth. */
struct FlatInstruction {
    /** Pointer into uasset_kismet_script::decoded. */
    const libuasset::blueprint_kismet::ExprNode* node = nullptr;
    /** Pre-order nesting depth. */
    uint8_t depth = 0U;
};

/** Owned decoded Kismet expression script. */
struct uasset_kismet_script {
    /** Decoded expression tree. */
    libuasset::blueprint_kismet::DecodedScript decoded;
    /** Options used to decode the script. */
    libuasset::blueprint_kismet::ScriptCodecOptions options;
    /** Flattened pre-order instruction list. */
    std::vector<FlatInstruction> instructions;
};

namespace {

using libuasset::blueprint_kismet::BytecodeErrorClass;
using libuasset::blueprint_kismet::CodecResult;
using libuasset::blueprint_kismet::DecodedScript;
using libuasset::blueprint_kismet::ExprNode;
using libuasset::blueprint_kismet::ExprToken;
using libuasset::blueprint_kismet::ScriptCodecOptions;
using libuasset::c_api_detail::guard_tagged_operation;

constexpr const char* GSection = "kismet";
constexpr std::uint64_t GSizesFieldBytes = 8U;
constexpr std::int32_t GMaxInt32 = 2147483647;

/** Releases an owned decoded native object handle. */
struct NativeObjectDeleter {
    void operator()(uasset_native_object* value) const noexcept {
        uasset_native_object_release(value);
    }
};

uasset_status fail(uasset_error* error, uasset_status code, const char* message) noexcept {
    return libuasset::c_api_detail::tagged_error(error, code, message, GSection);
}

/** Maps the codec's distinguished error class to a public status code. */
uasset_status status_for_class(BytecodeErrorClass error_class) noexcept {
    switch (error_class) {
    case BytecodeErrorClass::none:
        return UASSET_OK;
    case BytecodeErrorClass::invalid_argument:
        return UASSET_ERROR_INVALID_ARGUMENT;
    case BytecodeErrorClass::unsupported:
        return UASSET_ERROR_UNSUPPORTED_VERSION;
    case BytecodeErrorClass::malformed:
    case BytecodeErrorClass::script_size_mismatch:
    case BytecodeErrorClass::archive_size_mismatch:
    case BytecodeErrorClass::boundary_mismatch:
        return UASSET_ERROR_MALFORMED_PROPERTY;
    }
    return UASSET_ERROR_INTERNAL;
}

/** Maps the codec's distinguished error class to the public enum. */
uint32_t public_error_class(BytecodeErrorClass error_class) noexcept {
    switch (error_class) {
    case BytecodeErrorClass::none:
        return UASSET_KISMET_ERROR_NONE;
    case BytecodeErrorClass::invalid_argument:
        return UASSET_KISMET_ERROR_INVALID_ARGUMENT;
    case BytecodeErrorClass::unsupported:
        return UASSET_KISMET_ERROR_UNSUPPORTED;
    case BytecodeErrorClass::malformed:
        return UASSET_KISMET_ERROR_MALFORMED;
    case BytecodeErrorClass::script_size_mismatch:
        return UASSET_KISMET_ERROR_SCRIPT_SIZE_MISMATCH;
    case BytecodeErrorClass::archive_size_mismatch:
        return UASSET_KISMET_ERROR_ARCHIVE_SIZE_MISMATCH;
    case BytecodeErrorClass::boundary_mismatch:
        return UASSET_KISMET_ERROR_BOUNDARY_MISMATCH;
    }
    return UASSET_KISMET_ERROR_MALFORMED;
}

/** Builds a tagged failure with the codec message. */
uasset_status codec_failure(uasset_error* error, const CodecResult& result) {
    return libuasset::c_api_detail::tagged_error(error, status_for_class(result.error_class),
                                                 result.message.c_str(), GSection);
}

/** Converts public native object info into the private layout summary. */
libuasset::NativeObjectInfo layout_info(const uasset_native_object_info& info) noexcept {
    libuasset::NativeObjectInfo result{};
    result.kind = static_cast<libuasset::NativeObjectKind>(info.kind);
    result.native_tail_offset = info.native_tail_offset;
    result.trailing_offset = info.trailing_offset;
    result.script_bytecode_size = info.script_bytecode_size;
    result.serialized_script_size = info.serialized_script_size;
    result.func_map_count = info.func_map_count;
    result.interface_count = info.interface_count;
    result.has_struct_flags = info.has_struct_flags != 0U;
    result.has_rep_offset = info.has_rep_offset != 0U;
    result.has_event_graph = info.has_event_graph != 0U;
    result.has_is_cooked = info.has_is_cooked != 0U;
    return result;
}

/** Validates a public options struct's struct_size and boolean/reserved fields. */
uasset_status validate_options(const uasset_kismet_codec_options* options) {
    if (options == nullptr) {
        return UASSET_OK;
    }
    const std::uint32_t minimum_size =
        static_cast<std::uint32_t>(sizeof(uasset_kismet_codec_options));
    if (options->struct_size != 0U && options->struct_size < minimum_size) {
        return UASSET_ERROR_INVALID_ARGUMENT;
    }
    if (options->byte_swapped > 1U || options->legacy_set_array_field_ref > 1U ||
        options->script_buffer_image > 1U || options->preserve_breakpoint > 1U ||
        options->recompute_serialized_size > 1U || options->field_path_owner_serialized > 2U) {
        return UASSET_ERROR_INVALID_ARGUMENT;
    }
    if (options->reserved[0] != 0U || options->reserved[1] != 0U || options->reserved[2] != 0U) {
        return UASSET_ERROR_INVALID_ARGUMENT;
    }
    if (options->load_mode > UASSET_KISMET_LOAD_DEFER) {
        return UASSET_ERROR_INVALID_ARGUMENT;
    }
    return UASSET_OK;
}

/** Applies the public options on top of a default script codec option set. */
void apply_public_options(const uasset_kismet_codec_options& source, ScriptCodecOptions& target) {
    target.byte_swapped = source.byte_swapped != 0U;
    target.legacy_set_array_field_ref = source.legacy_set_array_field_ref != 0U;
    target.script_buffer_image = source.script_buffer_image != 0U;
    target.preserve_breakpoint = source.preserve_breakpoint != 0U;
    target.recompute_serialized_size = source.recompute_serialized_size != 0U;
    target.owner_gate_override = source.field_path_owner_serialized == 1U;
    target.versions.ue4 = source.file_version_ue4;
    target.versions.ue5 = source.file_version_ue5;
    target.versions.licensee = source.file_version_licensee;
    target.script_bytecode_size = 0U;
    target.serialized_script_size = 0U;
}

/** True when public versions were left at zero and should come from the package. */
bool versions_unset(const uasset_kismet_codec_options& source) noexcept {
    return source.file_version_ue4 == 0 && source.file_version_ue5 == 0 &&
           source.file_version_licensee == 0;
}

/** Defaults script codec options to current UE 5.9 versions when no package is present. */
ScriptCodecOptions default_options() {
    ScriptCodecOptions options;
    options.versions.ue4 = libuasset::kCurrentUE4Version;
    options.versions.ue5 = libuasset::kCurrentUE5Version;
    options.versions.licensee = libuasset::kCurrentLicenseeVersion;
    return options;
}

/** Resolves the stored package FFieldPath owner gate while the package is alive. */
bool package_field_path_owner_serialized(const libuasset::Package& package) noexcept {
    const libuasset::VersionView versions(package.summary.versions,
                                          package.summary.custom_versions);
    return versions.field_path_owner_serialized();
}

/** Loads package-derived versions and resolves the FFieldPath owner gate into a bool. */
void apply_package_versions(const libuasset::Package& package,
                            const uasset_kismet_codec_options* source, ScriptCodecOptions& target) {
    if (source == nullptr || versions_unset(*source)) {
        target.versions = package.summary.versions;
    }
    if (source != nullptr && source->field_path_owner_serialized == 1U) {
        target.owner_gate_override = true;
    } else if (source != nullptr && source->field_path_owner_serialized == 2U) {
        target.owner_gate_override = false;
    } else {
        target.owner_gate_override = package_field_path_owner_serialized(package);
    }
}

/** Reads the two int32 framing fields from a framed script block. */
CodecResult read_framing(std::span<const std::uint8_t> data, bool swapped,
                         std::uint32_t& script_size, std::uint32_t& serialized_size,
                         std::uint64_t& span_offset) {
    if (data.size() < GSizesFieldBytes) {
        return {false,
                BytecodeErrorClass::archive_size_mismatch,
                "Framed script block is shorter than the two int32 size fields",
                0U,
                0U,
                0U};
    }
    std::int32_t buffer_size = 0;
    std::int32_t stored_size = 0;
    libuasset::BinaryReader reader(data.subspan(0U, GSizesFieldBytes), swapped);
    if (!reader.read_i32(buffer_size) || !reader.read_i32(stored_size)) {
        return {false,
                BytecodeErrorClass::archive_size_mismatch,
                "Framed script size fields are truncated",
                0U,
                0U,
                0U};
    }
    if (buffer_size < 0 || stored_size < 0) {
        return {false,
                BytecodeErrorClass::script_size_mismatch,
                "Framed script size field is negative",
                0U,
                0U,
                0U};
    }
    script_size = static_cast<std::uint32_t>(buffer_size);
    serialized_size = static_cast<std::uint32_t>(stored_size);
    span_offset = GSizesFieldBytes;
    if (data.size() - GSizesFieldBytes != serialized_size) {
        return {false,
                BytecodeErrorClass::archive_size_mismatch,
                "SerializedScriptSize does not equal stored expression bytes",
                0U,
                script_size,
                GSizesFieldBytes};
    }
    return {true, BytecodeErrorClass::none, "", 0U, 0U, 0U};
}

/** Fills the public validation result from decoded state and codec outcome. */
void fill_validation(uasset_kismet_script_validation& out, const CodecResult& result,
                     const ScriptCodecOptions& options, const DecodedScript* script, bool skipped,
                     bool deferred) {
    out = {};
    out.struct_size = static_cast<uint32_t>(sizeof(out));
    out.error_class = public_error_class(result.error_class);
    out.script_bytecode_size = options.script_bytecode_size;
    out.serialized_script_size = options.serialized_script_size;
    if (script != nullptr) {
        out.script_bytes_walked = script->script_bytes;
        out.archive_bytes_walked = script->archive_bytes;
        out.root_count = static_cast<uint32_t>(script->roots.size());
    }
    out.error_script_offset = result.script_offset;
    out.error_archive_offset = result.archive_offset;
    out.valid = result.ok ? 1U : 0U;
    out.skipped = (skipped || deferred) ? 1U : 0U;
    out.deferred = deferred ? 1U : 0U;
}

/** Flattens an expression tree into pre-order instruction pointers. */
void flatten_instructions(const ExprNode& node, uint8_t depth, std::vector<FlatInstruction>& out) {
    out.push_back({&node, depth});
    for (const ExprNode& child : node.children) {
        flatten_instructions(child, static_cast<uint8_t>(depth + 1U), out);
    }
}

/** Builds the owned script handle from a validated decode. */
void fill_script(uasset_kismet_script& script, DecodedScript decoded,
                 const ScriptCodecOptions& options) {
    script.decoded = std::move(decoded);
    script.options = options;
    script.instructions.clear();
    for (const ExprNode& root : script.decoded.roots) {
        flatten_instructions(root, 0U, script.instructions);
    }
}

/** Validates one package index against the package import/export tables. */
bool valid_package_index(const libuasset::Package& package, std::int32_t value) noexcept {
    if (value == 0) {
        return true;
    }
    if (value > 0) {
        return static_cast<std::uint64_t>(value) <= package.exports.size();
    }
    const std::int64_t table_index = -static_cast<std::int64_t>(value) - 1;
    return table_index >= 0 && static_cast<std::uint64_t>(table_index) < package.imports.size();
}

/** Recursively validates stored FName and package-index operands against a package. */
bool validate_package_references(const libuasset::Package& package, const ExprNode& node) noexcept {
    for (const libuasset::NameRef& name : node.name_refs) {
        if (!package.names.is_valid_index(name.index)) {
            return false;
        }
    }
    for (const std::vector<libuasset::NameRef>& path : node.field_paths) {
        for (const libuasset::NameRef& segment : path) {
            if (!package.names.is_valid_index(segment.index)) {
                return false;
            }
        }
    }
    for (const std::int32_t object : node.object_refs) {
        if (!valid_package_index(package, object)) {
            return false;
        }
    }
    for (const std::int32_t owner : node.field_owners) {
        if (!valid_package_index(package, owner)) {
            return false;
        }
    }
    for (const ExprNode& child : node.children) {
        if (!validate_package_references(package, child)) {
            return false;
        }
    }
    return true;
}

/** Recursively checks every decoded root against the package tables. */
bool validate_package_script_references(const libuasset::Package& package,
                                        const DecodedScript& script) noexcept {
    for (const ExprNode& root : script.roots) {
        if (!validate_package_references(package, root)) {
            return false;
        }
    }
    return true;
}

/** One addressable operand view for iteration. */
struct OperandView {
    uint32_t kind = 0U;
    uint64_t value = 0U;
    int32_t name_index = -1;
    int32_t name_number = -1;
    int32_t package_index = 0;
    uint32_t count = 0U;
    bool is_relative = false;
    bool is_wide = false;
    const ExprNode* field_path_node = nullptr;
    uint32_t field_path_index = 0U;
};

/** Builds the ordered operand list for one instruction. */
void build_operands(const ExprNode& node, std::vector<OperandView>& operands) {
    operands.clear();
    const bool context = node.token == ExprToken::ClassContext ||
                         node.token == ExprToken::Context ||
                         node.token == ExprToken::Context_FailSilent;
    std::size_t field = 0U;
    std::size_t name = 0U;
    std::size_t object = 0U;
    std::size_t code = 0U;
    std::size_t scalar32 = 0U;
    std::size_t scalar64 = 0U;
    const bool has_switch_header = node.token == ExprToken::SwitchValue;
    const bool has_text = node.token == ExprToken::TextConst;
    const bool has_assert = node.token == ExprToken::Assert;
    const bool has_cast = node.token == ExprToken::Cast;
    const bool has_byte =
        node.token == ExprToken::BitFieldConst || node.token == ExprToken::ByteConst ||
        node.token == ExprToken::IntConstByte || node.token == ExprToken::AutoRtfmStopTransact;
    const bool has_string =
        node.token == ExprToken::StringConst || node.token == ExprToken::UnicodeStringConst;
    auto scalar_operand = [&](std::uint64_t value) {
        OperandView view;
        view.kind = UASSET_KISMET_OPERAND_SCALAR32;
        view.value = value;
        operands.push_back(view);
    };

    if (has_text) {
        scalar_operand(node.text_kind);
    }
    if (has_assert) {
        if (scalar32 < node.scalar32.size()) {
            scalar_operand(node.scalar32[scalar32++]);
        }
        scalar_operand(node.byte_value);
    }
    if (has_cast) {
        scalar_operand(node.cast_kind);
    }
    if (has_byte) {
        scalar_operand(node.byte_value);
    }
    if (has_switch_header && scalar32 < node.scalar32.size()) {
        scalar_operand(node.scalar32[scalar32++]);
    }
    for (; field < node.field_paths.size(); ++field) {
        OperandView view;
        view.kind = UASSET_KISMET_OPERAND_FIELD_PATH;
        view.package_index = node.field_owners[field];
        view.count = static_cast<uint32_t>(node.field_paths[field].size());
        view.field_path_node = &node;
        view.field_path_index = static_cast<uint32_t>(field);
        operands.push_back(view);
    }
    for (; name < node.name_refs.size(); ++name) {
        OperandView view;
        view.kind = UASSET_KISMET_OPERAND_NAME_REF;
        view.name_index = node.name_refs[name].index;
        view.name_number = node.name_refs[name].number;
        view.value = static_cast<uint32_t>(node.name_refs[name].index);
        operands.push_back(view);
    }
    for (; object < node.object_refs.size(); ++object) {
        OperandView view;
        view.kind = UASSET_KISMET_OPERAND_OBJECT_REF;
        view.package_index = node.object_refs[object];
        view.value = static_cast<uint32_t>(node.object_refs[object]);
        operands.push_back(view);
    }
    for (; code < node.code_offsets.size(); ++code) {
        OperandView view;
        view.kind = UASSET_KISMET_OPERAND_CODE_OFFSET;
        view.value = node.code_offsets[code];
        view.is_relative = context && code == 0U;
        operands.push_back(view);
    }
    for (; scalar32 < node.scalar32.size(); ++scalar32) {
        scalar_operand(node.scalar32[scalar32]);
    }
    for (; scalar64 < node.scalar64.size(); ++scalar64) {
        OperandView view;
        view.kind = UASSET_KISMET_OPERAND_SCALAR64;
        view.value = node.scalar64[scalar64];
        operands.push_back(view);
    }
    if (has_string) {
        OperandView view;
        view.kind = UASSET_KISMET_OPERAND_STRING_BYTES;
        view.count = static_cast<uint32_t>(node.string_bytes.size());
        view.is_wide = node.string_is_wide;
        operands.push_back(view);
    }
}

/** Populates the public instruction info from a node. */
void fill_instruction(const ExprNode& node, uint8_t depth, uasset_kismet_instruction_info& out) {
    out = {};
    out.struct_size = static_cast<uint32_t>(sizeof(out));
    out.token = static_cast<uint8_t>(node.token);
    out.depth = depth;
    out.script_offset = node.script_offset;
    out.archive_offset = node.archive_offset;
    out.script_size = node.script_size;
    out.archive_size = node.archive_size;
    out.child_count = static_cast<uint32_t>(node.children.size());
    out.field_ref_count = static_cast<uint32_t>(node.field_paths.size());
    out.name_ref_count = static_cast<uint32_t>(node.name_refs.size());
    out.object_ref_count = static_cast<uint32_t>(node.object_refs.size());
    out.code_offset_count = static_cast<uint32_t>(node.code_offsets.size());
    out.text_kind = node.text_kind;
    out.cast_kind = node.cast_kind;
    out.byte_value = node.byte_value;
    out.second_byte = node.second_byte;
    std::vector<OperandView> operands;
    build_operands(node, operands);
    out.operand_count = static_cast<uint32_t>(operands.size());
}

/** Decode a framed block under the resolved codec options. */
CodecResult decode_framed(std::span<const std::uint8_t> data, ScriptCodecOptions& codec,
                          uint32_t load_mode, const libuasset::Package* package,
                          DecodedScript& decoded, bool& skipped, bool& deferred) {
    skipped = false;
    deferred = false;
    std::uint64_t span_offset = 0U;
    CodecResult framing = read_framing(data, codec.byte_swapped, codec.script_bytecode_size,
                                       codec.serialized_script_size, span_offset);
    if (!framing.ok) {
        return framing;
    }
    if (load_mode == UASSET_KISMET_LOAD_SKIP || load_mode == UASSET_KISMET_LOAD_DEFER ||
        !libuasset::blueprint_kismet::script_semantics_enabled(codec.versions)) {
        skipped = true;
        deferred = load_mode == UASSET_KISMET_LOAD_DEFER;
        return {true, BytecodeErrorClass::none, "", 0U, 0U, 0U};
    }
    CodecResult result;
    decoded = libuasset::blueprint_kismet::decode_script(
        data.subspan(static_cast<std::size_t>(span_offset)), codec, result);
    if (result.ok && package != nullptr && !validate_package_script_references(*package, decoded)) {
        result.ok = false;
        result.error_class = BytecodeErrorClass::malformed;
        result.message = "Kismet operand references outside the package tables";
    }
    return result;
}

} // namespace

uasset_status uasset_kismet_decode_bytecode(uasset_package* package, uint32_t export_index,
                                            uasset_kismet_bytecode** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            uasset_native_object* raw_native = nullptr;
            const uasset_status decoded =
                uasset_package_decode_native_object(package, export_index, &raw_native, error);
            if (decoded != UASSET_OK) {
                return decoded;
            }
            std::unique_ptr<uasset_native_object, NativeObjectDeleter> native(raw_native);
            uasset_native_object_info info{};
            uasset_status status = uasset_native_object_get_info(native.get(), &info, error);
            if (status != UASSET_OK) {
                return status;
            }
            const uint8_t* bytes = nullptr;
            size_t size = 0U;
            status = uasset_native_object_get_bytecode(native.get(), &bytes, &size, error);
            if (status != UASSET_OK) {
                return status;
            }
            try {
                std::unique_ptr<uasset_kismet_bytecode> snapshot =
                    std::make_unique<uasset_kismet_bytecode>();
                snapshot->export_index = export_index;
                snapshot->native_kind = info.kind;
                snapshot->script_bytecode_size = info.script_bytecode_size;
                snapshot->serialized_script_size = info.serialized_script_size;
                snapshot->has_script_bytecode = info.has_script_bytecode;
                if (bytes != nullptr && size != 0U) {
                    snapshot->bytes.assign(bytes, bytes + size);
                }
                libuasset::blueprint_kismet::BytecodeOffsets offsets{};
                if (libuasset::blueprint_kismet::derive_bytecode_offsets(
                        package->package, export_index, layout_info(info), snapshot->bytes,
                        offsets)) {
                    snapshot->offset_known = 1U;
                    snapshot->sizes_offset = offsets.sizes_offset;
                    snapshot->bytecode_offset = offsets.bytecode_offset;
                    snapshot->bytecode_end_offset = offsets.bytecode_end_offset;
                }
                *out = snapshot.release();
                return UASSET_OK;
            } catch (const std::bad_alloc&) {
                return fail(error, UASSET_ERROR_INTERNAL,
                            "Failed to allocate Kismet bytecode snapshot");
            }
        },
        GSection, "Unexpected Kismet bytecode decode failure");
}

uasset_status uasset_kismet_bytecode_get_info(const uasset_kismet_bytecode* bytecode,
                                              uasset_kismet_bytecode_info* out,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (bytecode == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Bytecode snapshot and output are required");
            }
            uasset_kismet_bytecode_info info{};
            info.struct_size = static_cast<uint32_t>(sizeof(info));
            info.export_index = bytecode->export_index;
            info.native_kind = bytecode->native_kind;
            info.script_bytecode_size = bytecode->script_bytecode_size;
            info.serialized_script_size = bytecode->serialized_script_size;
            info.stored_bytecode_size = static_cast<uint64_t>(bytecode->bytes.size());
            info.bytecode_offset_known = bytecode->offset_known;
            if (bytecode->offset_known != 0U) {
                info.script_sizes_offset = bytecode->sizes_offset;
                info.bytecode_offset = bytecode->bytecode_offset;
                info.bytecode_end_offset = bytecode->bytecode_end_offset;
            }
            info.has_script_bytecode = bytecode->has_script_bytecode;
            info.serialized_size_matches_blob =
                (bytecode->bytes.size() == static_cast<size_t>(bytecode->serialized_script_size))
                    ? 1U
                    : 0U;
            info.size_fields_equal =
                (bytecode->script_bytecode_size == bytecode->serialized_script_size) ? 1U : 0U;
            info.size_fields_consistent = info.serialized_size_matches_blob != 0U ? 1U : 0U;
            info.opcode_decode_supported = 1U;
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Kismet bytecode info failure");
}

uasset_status uasset_kismet_bytecode_get_bytes(const uasset_kismet_bytecode* bytecode,
                                               const uint8_t** out_data, size_t* out_size,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (bytecode == nullptr || out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Bytecode snapshot and outputs are required");
            }
            *out_data = bytecode->bytes.empty() ? nullptr : bytecode->bytes.data();
            *out_size = bytecode->bytes.size();
            return UASSET_OK;
        },
        GSection, "Unexpected Kismet bytecode bytes failure");
}

uasset_status uasset_kismet_validate_bytecode_framing(const uint8_t* data, size_t size,
                                                      uint32_t script_bytecode_size,
                                                      uint32_t serialized_script_size,
                                                      uasset_kismet_framing_validation* out,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || (data == nullptr && size != 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Validation output and data are required");
            }
            uasset_kismet_framing_validation result{};
            result.struct_size = static_cast<uint32_t>(sizeof(result));
            result.script_bytecode_size = script_bytecode_size;
            result.serialized_script_size = serialized_script_size;
            result.stored_bytecode_size = static_cast<uint64_t>(size);
            result.serialized_size_matches_blob =
                (static_cast<uint64_t>(serialized_script_size) == static_cast<uint64_t>(size)) ? 1U
                                                                                               : 0U;
            result.size_fields_equal = (script_bytecode_size == serialized_script_size) ? 1U : 0U;
            result.size_fields_consistent = result.serialized_size_matches_blob != 0U ? 1U : 0U;
            *out = result;
            if (result.size_fields_consistent == 0U) {
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Kismet bytecode size fields are inconsistent with the stored blob");
            }
            return UASSET_OK;
        },
        GSection, "Unexpected Kismet framing validation failure");
}

uasset_status uasset_kismet_decode_script(const uint8_t* data, size_t size,
                                          const uasset_kismet_codec_options* options,
                                          uasset_kismet_script** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || (data == nullptr && size != 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Output and framed script data are required");
            }
            const uasset_status validated = validate_options(options);
            if (validated != UASSET_OK) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid Kismet codec options");
            }
            ScriptCodecOptions codec = default_options();
            uint32_t load_mode = UASSET_KISMET_LOAD_DECODE;
            if (options != nullptr) {
                apply_public_options(*options, codec);
                if (versions_unset(*options)) {
                    codec.versions = default_options().versions;
                }
                load_mode = options->load_mode;
            }
            const std::span<const std::uint8_t> framed =
                size == 0U ? std::span<const std::uint8_t>()
                           : std::span<const std::uint8_t>(data, size);
            DecodedScript decoded;
            bool skipped = false;
            bool deferred = false;
            const CodecResult result =
                decode_framed(framed, codec, load_mode, nullptr, decoded, skipped, deferred);
            if (!result.ok) {
                return codec_failure(error, result);
            }
            if (skipped || deferred) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_VERSION,
                            "Script body is skipped or deferred by load policy");
            }
            try {
                std::unique_ptr<uasset_kismet_script> script =
                    std::make_unique<uasset_kismet_script>();
                fill_script(*script, std::move(decoded), codec);
                *out = script.release();
                return UASSET_OK;
            } catch (const std::bad_alloc&) {
                return fail(error, UASSET_ERROR_INTERNAL, "Failed to allocate Kismet script");
            }
        },
        GSection, "Unexpected Kismet script decode failure");
}

uasset_status uasset_kismet_validate_script(const uint8_t* data, size_t size,
                                            const uasset_kismet_codec_options* options,
                                            uasset_kismet_script_validation* out,
                                            uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr || (data == nullptr && size != 0U)) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Validation output and framed script data are required");
            }
            const uasset_status validated = validate_options(options);
            if (validated != UASSET_OK) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid Kismet codec options");
            }
            ScriptCodecOptions codec = default_options();
            uint32_t load_mode = UASSET_KISMET_LOAD_DECODE;
            if (options != nullptr) {
                apply_public_options(*options, codec);
                if (versions_unset(*options)) {
                    codec.versions = default_options().versions;
                }
                load_mode = options->load_mode;
            }
            const std::span<const std::uint8_t> framed =
                size == 0U ? std::span<const std::uint8_t>()
                           : std::span<const std::uint8_t>(data, size);
            DecodedScript decoded;
            bool skipped = false;
            bool deferred = false;
            const CodecResult result =
                decode_framed(framed, codec, load_mode, nullptr, decoded, skipped, deferred);
            uasset_kismet_script_validation validation{};
            fill_validation(validation, result, codec, skipped ? nullptr : &decoded, skipped,
                            deferred);
            *out = validation;
            if (!result.ok) {
                return codec_failure(error, result);
            }
            return UASSET_OK;
        },
        GSection, "Unexpected Kismet script validation failure");
}

namespace {

/** Resolves codec options from a package export's script block. */
uasset_status load_export_script(uasset_package* package, uint32_t export_index,
                                 const uasset_kismet_codec_options* options,
                                 ScriptCodecOptions& codec, uint32_t& load_mode,
                                 std::vector<std::uint8_t>& bytes, uasset_error* error) {
    if (package == nullptr) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Package is required");
    }
    const uasset_status validated = validate_options(options);
    if (validated != UASSET_OK) {
        return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid Kismet codec options");
    }
    uasset_native_object* raw_native = nullptr;
    const uasset_status decoded =
        uasset_package_decode_native_object(package, export_index, &raw_native, error);
    if (decoded != UASSET_OK) {
        return decoded;
    }
    std::unique_ptr<uasset_native_object, NativeObjectDeleter> native(raw_native);
    uasset_native_object_info info{};
    uasset_status status = uasset_native_object_get_info(native.get(), &info, error);
    if (status != UASSET_OK) {
        return status;
    }
    const uint8_t* data = nullptr;
    size_t size = 0U;
    status = uasset_native_object_get_bytecode(native.get(), &data, &size, error);
    if (status != UASSET_OK) {
        return status;
    }
    codec = default_options();
    if (options != nullptr) {
        apply_public_options(*options, codec);
    }
    apply_package_versions(package->package, options, codec);
    codec.byte_swapped = package->package.byte_swapped;
    load_mode =
        options != nullptr ? options->load_mode : static_cast<uint32_t>(UASSET_KISMET_LOAD_DECODE);
    libuasset::BinaryWriter writer(package->package.byte_swapped);
    writer.write_i32(static_cast<std::int32_t>(info.script_bytecode_size));
    writer.write_i32(static_cast<std::int32_t>(info.serialized_script_size));
    if (size != 0U) {
        writer.write_bytes(std::span<const std::uint8_t>(data, size));
    }
    bytes = writer.take_bytes();
    return UASSET_OK;
}

} // namespace

uasset_status uasset_kismet_parse_bytecode(uasset_package* package, uint32_t export_index,
                                           const uasset_kismet_codec_options* options,
                                           uasset_kismet_script** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Output is required");
            }
            ScriptCodecOptions codec{};
            uint32_t load_mode = 0U;
            std::vector<std::uint8_t> bytes;
            const uasset_status loaded =
                load_export_script(package, export_index, options, codec, load_mode, bytes, error);
            if (loaded != UASSET_OK) {
                return loaded;
            }
            DecodedScript decoded;
            bool skipped = false;
            bool deferred = false;
            const CodecResult result =
                decode_framed(std::span<const std::uint8_t>(bytes.data(), bytes.size()), codec,
                              load_mode, &package->package, decoded, skipped, deferred);
            if (!result.ok) {
                return codec_failure(error, result);
            }
            if (skipped || deferred) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_VERSION,
                            "Script body is skipped or deferred by load policy");
            }
            try {
                std::unique_ptr<uasset_kismet_script> script =
                    std::make_unique<uasset_kismet_script>();
                fill_script(*script, std::move(decoded), codec);
                *out = script.release();
                return UASSET_OK;
            } catch (const std::bad_alloc&) {
                return fail(error, UASSET_ERROR_INTERNAL, "Failed to allocate Kismet script");
            }
        },
        GSection, "Unexpected Kismet bytecode parse failure");
}

uasset_status uasset_kismet_validate_bytecode(uasset_package* package, uint32_t export_index,
                                              const uasset_kismet_codec_options* options,
                                              uasset_kismet_script_validation* out,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Validation output is required");
            }
            ScriptCodecOptions codec{};
            uint32_t load_mode = 0U;
            std::vector<std::uint8_t> bytes;
            const uasset_status loaded =
                load_export_script(package, export_index, options, codec, load_mode, bytes, error);
            if (loaded != UASSET_OK) {
                return loaded;
            }
            DecodedScript decoded;
            bool skipped = false;
            bool deferred = false;
            const CodecResult result =
                decode_framed(std::span<const std::uint8_t>(bytes.data(), bytes.size()), codec,
                              load_mode, &package->package, decoded, skipped, deferred);
            uasset_kismet_script_validation validation{};
            fill_validation(validation, result, codec, skipped ? nullptr : &decoded, skipped,
                            deferred);
            *out = validation;
            if (!result.ok) {
                return codec_failure(error, result);
            }
            return UASSET_OK;
        },
        GSection, "Unexpected Kismet bytecode validation failure");
}

uint32_t uasset_kismet_script_instruction_count(const uasset_kismet_script* script) {
    return script == nullptr ? 0U : static_cast<uint32_t>(script->instructions.size());
}

uasset_status uasset_kismet_script_get_instruction(const uasset_kismet_script* script,
                                                   uint32_t index,
                                                   uasset_kismet_instruction_info* out,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (script == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Script and output are required");
            }
            if (index >= script->instructions.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Instruction index is out of range");
            }
            const FlatInstruction& entry = script->instructions[index];
            fill_instruction(*entry.node, entry.depth, *out);
            return UASSET_OK;
        },
        GSection, "Unexpected Kismet instruction query failure");
}

uasset_status uasset_kismet_script_get_operand(const uasset_kismet_script* script,
                                               uint32_t instruction_index, uint32_t operand_index,
                                               uasset_kismet_operand_info* out,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (script == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Script and output are required");
            }
            if (instruction_index >= script->instructions.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Instruction index is out of range");
            }
            std::vector<OperandView> operands;
            build_operands(*script->instructions[instruction_index].node, operands);
            if (operand_index >= operands.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Operand index is out of range");
            }
            const OperandView& view = operands[operand_index];
            uasset_kismet_operand_info info{};
            info.struct_size = static_cast<uint32_t>(sizeof(info));
            info.kind = view.kind;
            info.index = operand_index;
            info.value = view.value;
            info.name_index = view.name_index;
            info.name_number = view.name_number;
            info.package_index = view.package_index;
            info.count = view.count;
            info.is_relative = view.is_relative ? 1U : 0U;
            info.is_wide = view.is_wide ? 1U : 0U;
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Kismet operand query failure");
}

uasset_status uasset_kismet_script_get_operand_segment(const uasset_kismet_script* script,
                                                       uint32_t instruction_index,
                                                       uint32_t operand_index,
                                                       uint32_t segment_index, uasset_name_ref* out,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (script == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Script and output are required");
            }
            if (instruction_index >= script->instructions.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Instruction index is out of range");
            }
            const ExprNode& node = *script->instructions[instruction_index].node;
            std::vector<OperandView> operands;
            build_operands(node, operands);
            if (operand_index >= operands.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Operand index is out of range");
            }
            const OperandView& view = operands[operand_index];
            if (view.kind != UASSET_KISMET_OPERAND_FIELD_PATH || view.field_path_node == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Operand is not a FieldPath");
            }
            const std::vector<libuasset::NameRef>& path =
                view.field_path_node->field_paths[view.field_path_index];
            if (segment_index >= path.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Segment index is out of range");
            }
            out->index = path[segment_index].index;
            out->number = path[segment_index].number;
            return UASSET_OK;
        },
        GSection, "Unexpected Kismet operand segment query failure");
}

uasset_status uasset_kismet_encode_script(const uasset_kismet_script* script,
                                          const uasset_kismet_codec_options* options,
                                          uint8_t** out_data, size_t* out_size,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (script == nullptr || out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Script and outputs are required");
            }
            const uasset_status validated = validate_options(options);
            if (validated != UASSET_OK) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid Kismet codec options");
            }
            ScriptCodecOptions codec = script->options;
            if (options != nullptr) {
                codec.byte_swapped = options->byte_swapped != 0U;
                codec.legacy_set_array_field_ref = options->legacy_set_array_field_ref != 0U;
                codec.script_buffer_image = options->script_buffer_image != 0U;
                codec.preserve_breakpoint = options->preserve_breakpoint != 0U;
                codec.recompute_serialized_size = options->recompute_serialized_size != 0U;
                if (options->field_path_owner_serialized == 1U) {
                    codec.owner_gate_override = true;
                } else if (options->field_path_owner_serialized == 2U) {
                    codec.owner_gate_override = false;
                }
                if (options->file_version_ue4 != 0) {
                    codec.versions.ue4 = options->file_version_ue4;
                }
                if (options->file_version_ue5 != 0) {
                    codec.versions.ue5 = options->file_version_ue5;
                }
                if (options->file_version_licensee != 0) {
                    codec.versions.licensee = options->file_version_licensee;
                }
            }
            CodecResult codec_result;
            std::vector<std::uint8_t> block = libuasset::blueprint_kismet::encode_script_block(
                script->decoded, codec, codec_result);
            if (!codec_result.ok) {
                return codec_failure(error, codec_result);
            }
            try {
                std::unique_ptr<uint8_t[]> owned(new uint8_t[block.empty() ? 1U : block.size()]);
                if (!block.empty()) {
                    std::copy(block.begin(), block.end(), owned.get());
                }
                *out_size = block.size();
                *out_data = owned.release();
                return UASSET_OK;
            } catch (const std::bad_alloc&) {
                return fail(error, UASSET_ERROR_INTERNAL, "Failed to allocate encoded bytecode");
            }
        },
        GSection, "Unexpected Kismet script encode failure");
}

void uasset_kismet_script_release(uasset_kismet_script* script) {
    delete script;
}

void uasset_kismet_bytecode_release(uasset_kismet_bytecode* bytecode) {
    delete bytecode;
}
