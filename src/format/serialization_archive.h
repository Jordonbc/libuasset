// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"

/**
 * Shared serialization archive architecture for format and domain codecs.
 *
 * Layering: BinaryArchive<Mode> is a compile-time direction wrapper composed
 * over BinaryReader (load) or BinaryWriter (save) from format/binary_io.h; it
 * adds no inheritance or virtual dispatch. LoadArchive and SaveArchive are its
 * direction aliases. Direction-specific members are constrained with
 * `requires is_loading` or `requires is_saving`, so invalid direction calls do
 * not compile. The archive borrows its stream for the archive lifetime and
 * owns a copied SerializationContext whose borrowed custom-version container,
 * diagnostics sink, and reference resolver must outlive it. Bounded load
 * subarchives own a moved BinaryReader over the parent's borrowed byte slice
 * without heap allocation. Archives are move-constructible and non-copyable.
 *
 * Supported operations:
 * - Primitive wire widths: u8/i8, u16/i16, u32/i32, u64/i64, f32/f64,
 *   bool8/bool32, guid, name_ref, fstring, compact bytes and UTF-8/ANSI
 *   strings, engine_version, and packed_u32/packed_u64.
 * - Byte order through byte_swapped(), with the stream byte order inherited
 *   by bounded subarchives.
 * - Position and framed access: position(), remaining(), seek(), skip(),
 *   bytes(), subarchive(), and the load reader() escape hatch.
 * - SerializationContext supplying copied PackageFileVersion and VersionView
 *   custom versions, ParseLimits, Diagnostics, and ArchiveReferenceResolver
 *   validation callbacks.
 * - Bounded collection helpers bounded_count() and array(), which validate
 *   counts against limits and remaining input before reserving storage.
 * - Type-owned dispatch through value(), which calls serialize(Archive&) or a
 *   deducing-this serialize(this auto&&, Archive&) on the value.
 * - External codec templates constrained by SerializationArchive that accept a
 *   load or save archive and propagate Status unchanged.
 * - Shared error propagation through Status/Error preserving the existing
 *   error category, message, section, path, and offset.
 *
 * Recommended codec patterns:
 * - Keep one authoritative field layout and gate predicate shared by load,
 *   save, and preflight rather than parallel read/write layouts.
 * - When direction behavior differs, isolate it in one
 *   `if constexpr (Archive::is_loading)` branch for validation,
 *   canonicalisation, sentinels, or missing-field defaults; keep field order
 *   and wire operations shared where the format is symmetric. Do not force
 *   symmetry on genuinely asymmetric parse, authoring, mutation, or
 *   loss-preserving paths; keep their caller-side hooks and raw/opaque
 *   retention explicit.
 * - Prefer type-owned serialization through value() for intrinsic value types
 *   with one representation, and external codec templates for contextual or
 *   multi-representation cases (layout parameters, hooks, direction-specific
 *   validation, package/table context).
 * - Preserve field-local error category, message, section, path, and offset by
 *   returning raw archive/helper errors where existing code did; translate
 *   only where the existing codec's contract requires it.
 * - Preserve validation and diagnostic ordering, preflight checks before
 *   reserve/resize, and raw/opaque byte retention on load paths that cannot
 *   decode a field.
 * - Do not introduce parallel read/write layout definitions for new symmetric
 *   codecs.
 */
namespace libuasset {

/**
 * Direction of a shared serialization archive.
 */
enum class ArchiveMode {
    /** Reads serialized data from a borrowed or bounded reader. */
    load,
    /** Writes serialized data to a borrowed writer. */
    save,
};

/**
 * Reference classification and resolution callbacks for an archive context.
 *
 * Codecs that classify names or package indices as references configure these
 * callbacks through SerializationContext. When no resolver or callback is
 * installed the archive validation helpers report success.
 */
struct ArchiveReferenceResolver {
    /** Opaque caller state forwarded to validation callbacks. */
    void* context = nullptr;
    /**
     * Validates a name reference at a codec field.
     *
     * @param context Caller state from ArchiveReferenceResolver::context.
     * @param reference Name reference to validate.
     * @param field Logical field name within the containing record.
     * @param section Section name used in diagnostics.
     * @param offset Byte offset of the reference.
     * @return Empty Status when valid or a propagated validation Error.
     */
    using ValidateNameRefFunction = Status (*)(void* context, const NameRef& reference,
                                               std::string_view field, const char* section,
                                               std::uint64_t offset);
    /**
     * Validates a package index reference at a codec field.
     *
     * @param context Caller state from ArchiveReferenceResolver::context.
     * @param index Package index to validate.
     * @param field Logical field name within the containing record.
     * @param section Section name used in diagnostics.
     * @param offset Byte offset of the reference.
     * @return Empty Status when valid or a propagated validation Error.
     */
    using ValidatePackageIndexFunction = Status (*)(void* context, std::int32_t index,
                                                    std::string_view field, const char* section,
                                                    std::uint64_t offset);
    /** Callback used by validate_name_ref, or null when unchecked. */
    ValidateNameRefFunction validate_name_ref = nullptr;
    /** Callback used by validate_package_index, or null when unchecked. */
    ValidatePackageIndexFunction validate_package_index = nullptr;
};

/**
 * Cheap, non-owning serialization context carrying versions, limits, and hooks.
 *
 * File versions are copied by value. Custom versions are borrowed through a
 * pointer only from a VersionView or the explicit custom container
 * constructor, so a file-version-only context reports no custom versions. The
 * borrowed custom container, diagnostics collection, and reference resolver
 * must outlive the context and every archive created from it.
 */
class SerializationContext {
  public:
    /** Constructs a context with default limits and no versions or hooks. */
    SerializationContext() = default;

    /**
     * Constructs a file-version-only context without custom versions.
     *
     * @param file_versions File versions copied into the context.
     * @param limits Parsing limits used by archive helpers.
     * @param diagnostics Optional borrowed diagnostics sink.
     */
    explicit SerializationContext(const PackageFileVersion& file_versions,
                                  const ParseLimits& limits = {},
                                  Diagnostics* diagnostics = nullptr);

    /**
     * Constructs a context copying file versions and borrowing custom versions.
     *
     * @param versions Version view whose custom container must outlive the context.
     * @param limits Parsing limits used by archive helpers.
     * @param diagnostics Optional borrowed diagnostics sink.
     */
    explicit SerializationContext(const VersionView& versions, const ParseLimits& limits = {},
                                  Diagnostics* diagnostics = nullptr);

    /**
     * Constructs a context from explicit file and borrowed custom versions.
     *
     * @param file_versions File versions copied into the context.
     * @param custom_versions Borrowed custom version container.
     * @param limits Parsing limits used by archive helpers.
     * @param diagnostics Optional borrowed diagnostics sink.
     */
    SerializationContext(const PackageFileVersion& file_versions,
                         const CustomVersionContainer& custom_versions,
                         const ParseLimits& limits = {}, Diagnostics* diagnostics = nullptr);

    /** Returns true when file versions were supplied. */
    bool has_versions() const noexcept {
        return file_versions_.has_value();
    }
    /** Returns the stored file versions, or null when absent. */
    const PackageFileVersion* file_versions() const noexcept {
        return file_versions_ ? &*file_versions_ : nullptr;
    }
    /** Returns true when file versions are present and UE4 >= threshold. */
    bool ue4_at_least(std::int32_t threshold) const noexcept {
        return file_versions_ && file_versions_->ue4_at_least(threshold);
    }
    /** Returns true when file versions are present and UE5 >= threshold. */
    bool ue5_at_least(std::int32_t threshold) const noexcept {
        return file_versions_ && file_versions_->ue5_at_least(threshold);
    }
    /** Returns the custom version for key, or nullopt when absent. */
    std::optional<std::int32_t> custom_version(const Guid& key) const noexcept {
        return custom_versions_ ? custom_versions_->version(key) : std::nullopt;
    }
    /** Returns true when key is present and its version is at least threshold. */
    bool custom_at_least(const Guid& key, std::int32_t threshold) const noexcept {
        return custom_version_gate_at_least(custom_version(key), threshold);
    }
    /** Returns the parsing limits used by the context. */
    const ParseLimits& limits() const noexcept {
        return limits_;
    }
    /**
     * Returns the borrowed diagnostics sink, or null when absent.
     *
     * Retained for codecs that emit non-fatal diagnostics during archive
     * operations; callers that pass a sink directly to the constructor still
     * read it through their own reference.
     */
    Diagnostics* diagnostics() const noexcept {
        return diagnostics_;
    }
    /**
     * Returns the borrowed reference resolver, or null when absent.
     *
     * Retained as the context boundary query used by archive validation
     * helpers and callers that inspect resolver configuration.
     */
    const ArchiveReferenceResolver* references() const noexcept {
        return references_;
    }

    /**
     * Replaces the parsing limits and returns this context.
     *
     * @param limits New parsing limits.
     * @return Reference to this context.
     */
    SerializationContext& set_limits(const ParseLimits& limits) noexcept {
        limits_ = limits;
        return *this;
    }
    /**
     * Replaces the reference resolver and returns this context.
     *
     * @param references Borrowed resolver or null.
     * @return Reference to this context.
     */
    SerializationContext& set_references(const ArchiveReferenceResolver* references) noexcept {
        references_ = references;
        return *this;
    }

  private:
    std::optional<PackageFileVersion> file_versions_;
    const CustomVersionContainer* custom_versions_ = nullptr;
    ParseLimits limits_;
    Diagnostics* diagnostics_ = nullptr;
    const ArchiveReferenceResolver* references_ = nullptr;
};

/**
 * Selects the legacy diagnostic wording used by bounded collection counts.
 */
enum class BoundedCountWording {
    /** Collection wording mirroring read_bounded_collection_count default. */
    collection,
    /** Array wording mirroring read_bounded_collection_count array variant. */
    array,
};

/**
 * Options configuring a bounded collection count read or write.
 *
 * Retained alongside the positional overloads so migrated codecs can preserve
 * existing diagnostic labels and wording variants; current production callers
 * use the positional form.
 */
struct BoundedCountOptions {
    /** Minimum serialized bytes per element, checked against remaining input on load. */
    std::uint64_t min_element_bytes = 0;
    /** Maximum allowed entry count. */
    std::size_t max_entries = 0;
    /** Section name used in diagnostics. */
    std::string_view section;
    /** Optional noun overriding collection/array wording when non-empty. */
    std::string_view label;
    /** Legacy diagnostic wording used when label is empty. */
    BoundedCountWording wording = BoundedCountWording::collection;
};

/**
 * Shared binary archive deciding load/save behavior at compile time.
 *
 * The archive borrows its BinaryReader or BinaryWriter and preserves the
 * underlying error categories, messages, and offsets. Bounded load
 * subarchives own a moved BinaryReader over the parent's borrowed byte slice
 * without heap allocation. Archives are move-constructible but not copyable.
 *
 * @tparam Mode Archive direction selected at compile time.
 */
template <ArchiveMode Mode> class BinaryArchive {
  public:
    /** Direction selected by this archive specialization. */
    static constexpr ArchiveMode mode = Mode;
    /** True for load archives. */
    static constexpr bool is_loading = (Mode == ArchiveMode::load);
    /** True for save archives. */
    static constexpr bool is_saving = (Mode == ArchiveMode::save);

    /**
     * Constructs a load archive borrowing a reader.
     *
     * @param reader Borrowed reader that must outlive the archive.
     * @param context Serialization context copied into the archive.
     */
    BinaryArchive(BinaryReader& reader, SerializationContext context = {})
        requires is_loading
        : storage_(&reader), context_(std::move(context)) {}

    /**
     * Constructs a save archive borrowing a writer.
     *
     * @param writer Borrowed writer that must outlive the archive.
     * @param context Serialization context copied into the archive.
     */
    BinaryArchive(BinaryWriter& writer, SerializationContext context = {})
        requires is_saving
        : storage_(&writer), context_(std::move(context)) {}

    BinaryArchive(const BinaryArchive&) = delete;
    BinaryArchive& operator=(const BinaryArchive&) = delete;
    BinaryArchive(BinaryArchive&&) = default;
    BinaryArchive& operator=(BinaryArchive&&) = default;

    /** Returns the borrowed reader for escape-hatch access on load. */
    BinaryReader& reader()
        requires is_loading
    {
        return stream_ref();
    }
    /**
     * Returns the mutable serialization context.
     *
     * Retained so nested codec helpers can share version and limit state with
     * the archive without exposing the underlying stream.
     */
    SerializationContext& context() noexcept {
        return context_;
    }
    /** Returns the serialization context. */
    const SerializationContext& context() const noexcept {
        return context_;
    }

    /**
     * Returns true when file versions are available.
     *
     * Retained for codecs whose version context is optional and that must
     * distinguish absent file versions from version zero.
     */
    bool has_versions() const noexcept {
        return context_.has_versions();
    }
    /** Returns the stored file versions, or null when absent. */
    const PackageFileVersion* file_versions() const noexcept {
        return context_.file_versions();
    }
    /** Returns true when file versions are present and UE4 >= threshold. */
    bool ue4_at_least(std::int32_t threshold) const noexcept {
        return context_.ue4_at_least(threshold);
    }
    /** Returns true when file versions are present and UE5 >= threshold. */
    bool ue5_at_least(std::int32_t threshold) const noexcept {
        return context_.ue5_at_least(threshold);
    }
    /** Returns the custom version for key, or nullopt when absent. */
    std::optional<std::int32_t> custom_version(const Guid& key) const noexcept {
        return context_.custom_version(key);
    }
    /** Returns true when key is present and its version is at least threshold. */
    bool custom_at_least(const Guid& key, std::int32_t threshold) const noexcept {
        return context_.custom_at_least(key, threshold);
    }
    /** Returns the configured parsing limits. */
    const ParseLimits& limits() const noexcept {
        return context_.limits();
    }
    /**
     * Returns the borrowed diagnostics sink, or null when absent.
     *
     * Retained for codecs that emit diagnostics through the shared archive
     * context; callers passing a sink directly still retain their reference.
     */
    Diagnostics* diagnostics() const noexcept {
        return context_.diagnostics();
    }
    /**
     * Returns the borrowed reference resolver, or null when absent.
     *
     * Retained as the archive boundary query for resolver configuration.
     */
    const ArchiveReferenceResolver* references() const noexcept {
        return context_.references();
    }
    /** Returns true when multi-byte values use swapped byte order. */
    bool byte_swapped() const noexcept {
        return stream_ref().byte_swapped();
    }
    /** Returns the read offset on load or the written byte count on save. */
    std::uint64_t position() const noexcept {
        if constexpr (Mode == ArchiveMode::load) {
            return stream_ref().position();
        } else {
            return stream_ref().size();
        }
    }

    /** Returns the unread byte count on load. */
    std::uint64_t remaining() const noexcept
        requires is_loading
    {
        return stream_ref().remaining();
    }
    /**
     * Moves the load cursor to an absolute position.
     *
     * @param absolute_position Target offset, at most reader size.
     * @return Empty Status on success or the reader's Error.
     */
    Status seek(std::uint64_t absolute_position)
        requires is_loading
    {
        return reader().seek(absolute_position);
    }
    /**
     * Advances the load cursor by count bytes.
     *
     * @param count Bytes to skip, at most remaining().
     * @return Empty Status on success or the reader's Error.
     */
    Status skip(std::uint64_t count)
        requires is_loading
    {
        return reader().skip(count);
    }
    /**
     * Reads a borrowed byte span on load and advances the cursor.
     *
     * @param out Receives a span into the underlying reader buffer.
     * @param count Number of bytes to read.
     * @return Empty Status on success or the reader's Error.
     */
    Status bytes(std::span<const std::uint8_t>& out, std::uint64_t count)
        requires is_loading
    {
        return reader().read_bytes(count, out);
    }
    /**
     * Consumes byte_count bytes into a bounded load subarchive.
     *
     * Retained as the shared bounded-region primitive for codecs that parse
     * relative slices. The subarchive starts at position 0, inherits byte-swap
     * mode and the copied serialization context, and borrows the consumed
     * slice from this archive's reader buffer.
     *
     * @param byte_count Number of bytes consumed from this archive.
     * @return Bounded load archive or the reader's truncation Error.
     */
    ValueResult<BinaryArchive> subarchive(std::uint64_t byte_count)
        requires is_loading
    {
        ValueResult<BinaryReader> subreader = reader().subreader(byte_count);
        if (!subreader) {
            return std::unexpected(subreader.error());
        }
        return BinaryArchive(std::move(*subreader), context_);
    }

    /**
     * Appends raw bytes on save.
     *
     * @param value Bytes to append.
     * @return Empty Status.
     */
    Status bytes(std::span<const std::uint8_t> value)
        requires is_saving
    {
        stream_ref().write_bytes(value);
        return {};
    }

    /**
     * Reads a uint8 on load.
     *
     * @param out Receives the decoded value.
     * @return Empty Status or the reader's Error.
     */
    Status u8(std::uint8_t& out)
        requires is_loading
    {
        return reader().read_u8(out);
    }
    /**
     * Writes a uint8 on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status u8(std::uint8_t value)
        requires is_saving
    {
        stream_ref().write_u8(value);
        return {};
    }
    /**
     * Reads an int8 on load.
     *
     * @param out Receives the decoded value.
     * @return Empty Status or the reader's Error.
     */
    Status i8(std::int8_t& out)
        requires is_loading
    {
        return reader().read_i8(out);
    }
    /**
     * Writes an int8 on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status i8(std::int8_t value)
        requires is_saving
    {
        stream_ref().write_i8(value);
        return {};
    }
    /**
     * Reads a uint16 on load.
     *
     * @param out Receives the decoded value.
     * @return Empty Status or the reader's Error.
     */
    Status u16(std::uint16_t& out)
        requires is_loading
    {
        return reader().read_u16(out);
    }
    /**
     * Writes a uint16 on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status u16(std::uint16_t value)
        requires is_saving
    {
        stream_ref().write_u16(value);
        return {};
    }
    /**
     * Reads an int16 on load.
     *
     * @param out Receives the decoded value.
     * @return Empty Status or the reader's Error.
     */
    Status i16(std::int16_t& out)
        requires is_loading
    {
        return reader().read_i16(out);
    }
    /**
     * Writes an int16 on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status i16(std::int16_t value)
        requires is_saving
    {
        stream_ref().write_i16(value);
        return {};
    }
    /**
     * Reads a uint32 on load.
     *
     * @param out Receives the decoded value.
     * @return Empty Status or the reader's Error.
     */
    Status u32(std::uint32_t& out)
        requires is_loading
    {
        return reader().read_u32(out);
    }
    /**
     * Writes a uint32 on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status u32(std::uint32_t value)
        requires is_saving
    {
        stream_ref().write_u32(value);
        return {};
    }
    /**
     * Reads an int32 on load.
     *
     * @param out Receives the decoded value.
     * @return Empty Status or the reader's Error.
     */
    Status i32(std::int32_t& out)
        requires is_loading
    {
        return reader().read_i32(out);
    }
    /**
     * Writes an int32 on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status i32(std::int32_t value)
        requires is_saving
    {
        stream_ref().write_i32(value);
        return {};
    }
    /**
     * Reads a uint64 on load.
     *
     * @param out Receives the decoded value.
     * @return Empty Status or the reader's Error.
     */
    Status u64(std::uint64_t& out)
        requires is_loading
    {
        return reader().read_u64(out);
    }
    /**
     * Writes a uint64 on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status u64(std::uint64_t value)
        requires is_saving
    {
        stream_ref().write_u64(value);
        return {};
    }
    /**
     * Reads an int64 on load.
     *
     * @param out Receives the decoded value.
     * @return Empty Status or the reader's Error.
     */
    Status i64(std::int64_t& out)
        requires is_loading
    {
        return reader().read_i64(out);
    }
    /**
     * Writes an int64 on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status i64(std::int64_t value)
        requires is_saving
    {
        stream_ref().write_i64(value);
        return {};
    }
    /**
     * Reads a float32 on load.
     *
     * @param out Receives the decoded value.
     * @return Empty Status or the reader's Error.
     */
    Status f32(float& out)
        requires is_loading
    {
        return reader().read_f32(out);
    }
    /**
     * Writes a float32 on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status f32(float value)
        requires is_saving
    {
        stream_ref().write_f32(value);
        return {};
    }
    /**
     * Reads a float64 on load.
     *
     * @param out Receives the decoded value.
     * @return Empty Status or the reader's Error.
     */
    Status f64(double& out)
        requires is_loading
    {
        return reader().read_f64(out);
    }
    /**
     * Writes a float64 on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status f64(double value)
        requires is_saving
    {
        stream_ref().write_f64(value);
        return {};
    }
    /**
     * Reads an 8-bit 0/1 boolean on load.
     *
     * @param out Receives the decoded boolean.
     * @return Empty Status or the reader's Error.
     */
    Status bool8(bool& out)
        requires is_loading
    {
        return reader().read_bool8(out);
    }
    /**
     * Writes an 8-bit 0/1 boolean on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status bool8(bool value)
        requires is_saving
    {
        stream_ref().write_bool8(value);
        return {};
    }
    /**
     * Reads a 32-bit 0/1 boolean on load.
     *
     * @param out Receives the decoded boolean.
     * @return Empty Status or the reader's Error.
     */
    Status bool32(bool& out)
        requires is_loading
    {
        return reader().read_bool32(out);
    }
    /**
     * Writes a 32-bit 0/1 boolean on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status bool32(bool value)
        requires is_saving
    {
        stream_ref().write_bool32(value);
        return {};
    }
    /**
     * Reads a Guid on load.
     *
     * @param out Receives the decoded Guid.
     * @return Empty Status or the reader's Error.
     */
    Status guid(Guid& out)
        requires is_loading
    {
        return reader().read_guid(out);
    }
    /**
     * Writes a Guid on save.
     *
     * @param value Guid to write.
     * @return Empty Status.
     */
    Status guid(const Guid& value)
        requires is_saving
    {
        stream_ref().write_guid(value);
        return {};
    }
    /**
     * Reads a NameRef on load.
     *
     * @param out Receives the decoded NameRef.
     * @return Empty Status or the reader's Error.
     */
    Status name_ref(NameRef& out)
        requires is_loading
    {
        return reader().read_name_ref(out);
    }
    /**
     * Writes a NameRef on save.
     *
     * @param value NameRef to write.
     * @return Empty Status.
     */
    Status name_ref(const NameRef& value)
        requires is_saving
    {
        stream_ref().write_name_ref(value);
        return {};
    }
    /**
     * Reads an FString on load using context limits.
     *
     * @param out Receives the decoded FString.
     * @param max_characters Optional character bound override; 0 uses limits.
     * @return Empty Status or the reader's Error.
     */
    Status fstring(FString& out, std::size_t max_characters = 0)
        requires is_loading
    {
        ValueResult<FString> parsed = reader().read_fstring(limits(), max_characters);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        out = std::move(*parsed);
        return {};
    }
    /**
     * Writes an FString on save.
     *
     * @param value FString to write.
     * @return Empty Status or the writer's encoding Error.
     */
    Status fstring(const FString& value)
        requires is_saving
    {
        return stream_ref().write_fstring(value);
    }
    /**
     * Reads a compact bytes string on load.
     *
     * @param out Receives the decoded bytes.
     * @return Empty Status or the reader's Error.
     */
    Status compact_bytes(std::string& out)
        requires is_loading
    {
        ValueResult<std::string> parsed = reader().read_compact_bytes(limits());
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        out = std::move(*parsed);
        return {};
    }
    /**
     * Writes compact bytes on save.
     *
     * @param value Raw bytes to write.
     * @return Empty Status or the writer's encoding Error.
     */
    Status compact_bytes(std::string_view value)
        requires is_saving
    {
        return stream_ref().write_compact_bytes(value);
    }
    /**
     * Reads a compact UTF-8 string on load.
     *
     * @param out Receives the decoded FUtf8String.
     * @return Empty Status or the reader's Error.
     */
    Status utf8_string(FUtf8String& out)
        requires is_loading
    {
        ValueResult<FUtf8String> parsed = reader().read_utf8_string(limits());
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        out = std::move(*parsed);
        return {};
    }
    /**
     * Writes a compact UTF-8 string on save.
     *
     * @param value FUtf8String to write.
     * @return Empty Status or the writer's encoding Error.
     */
    Status utf8_string(const FUtf8String& value)
        requires is_saving
    {
        return stream_ref().write_utf8_string(value);
    }
    /**
     * Reads a compact ANSI string on load.
     *
     * @param out Receives the decoded FAnsiString.
     * @return Empty Status or the reader's Error.
     */
    Status ansi_string(FAnsiString& out)
        requires is_loading
    {
        ValueResult<FAnsiString> parsed = reader().read_ansi_string(limits());
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        out = std::move(*parsed);
        return {};
    }
    /**
     * Writes a compact ANSI string on save.
     *
     * @param value FAnsiString to write.
     * @return Empty Status or the writer's encoding Error.
     */
    Status ansi_string(const FAnsiString& value)
        requires is_saving
    {
        return stream_ref().write_ansi_string(value);
    }
    /**
     * Reads an EngineVersion on load using context limits.
     *
     * @param out Receives the decoded EngineVersion.
     * @return Empty Status or the reader's Error.
     */
    Status engine_version(EngineVersion& out)
        requires is_loading
    {
        ValueResult<EngineVersion> parsed = reader().read_engine_version(limits());
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        out = std::move(*parsed);
        return {};
    }
    /**
     * Writes an EngineVersion on save preserving writer branch-error swallowing.
     *
     * @param value EngineVersion to write.
     * @return Empty Status.
     */
    Status engine_version(const EngineVersion& value)
        requires is_saving
    {
        stream_ref().write_engine_version(value);
        return {};
    }
    /**
     * Reads a packed uint32 on load.
     *
     * @param out Receives the decoded value.
     * @return Empty Status or the reader's Error.
     */
    Status packed_u32(std::uint32_t& out)
        requires is_loading
    {
        ValueResult<std::uint32_t> parsed = reader().read_packed_u32();
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        out = *parsed;
        return {};
    }
    /**
     * Writes a packed uint32 on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status packed_u32(std::uint32_t value)
        requires is_saving
    {
        stream_ref().write_packed_u32(value);
        return {};
    }
    /**
     * Reads a packed uint64 on load.
     *
     * @param out Receives the decoded value.
     * @return Empty Status or the reader's Error.
     */
    Status packed_u64(std::uint64_t& out)
        requires is_loading
    {
        ValueResult<std::uint64_t> parsed = reader().read_packed_u64();
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        out = *parsed;
        return {};
    }
    /**
     * Writes a packed uint64 on save.
     *
     * @param value Value to write.
     * @return Empty Status.
     */
    Status packed_u64(std::uint64_t value)
        requires is_saving
    {
        stream_ref().write_packed_u64(value);
        return {};
    }

    /**
     * Dispatches type-owned serialization on load.
     *
     * @tparam T Type providing serialize(Archive&) accepting this archive.
     * @param object Mutable object to load.
     * @return Status returned by object.serialize(*this).
     */
    template <typename T>
    Status value(T& object)
        requires is_loading
    {
        return object.serialize(*this);
    }
    /**
     * Dispatches type-owned serialization on save without mutating the source.
     *
     * @tparam T Type providing serialization accepting this archive.
     * @param object Const object to save.
     * @return Status returned by object.serialize(*this).
     */
    template <typename T>
    Status value(const T& object)
        requires is_saving
    {
        return object.serialize(*this);
    }

    /**
     * Validates a name reference at the current archive position.
     *
     * @param reference Name reference to validate.
     * @param field Logical field name.
     * @param section Section name used in diagnostics.
     * @return Empty Status when no resolver is installed or validation succeeds.
     */
    Status validate_name_ref(const NameRef& reference, std::string_view field,
                             const char* section) const {
        return validate_name_ref(reference, field, section, position());
    }
    /**
     * Validates a name reference at an explicit byte offset.
     *
     * Returns success when no resolver or name-reference callback is installed.
     *
     * @param reference Name reference to validate.
     * @param field Logical field name.
     * @param section Section name used in diagnostics.
     * @param offset Byte offset associated with the reference.
     * @return Callback Status, or Empty Status when unchecked.
     */
    Status validate_name_ref(const NameRef& reference, std::string_view field, const char* section,
                             std::uint64_t offset) const;
    /**
     * Validates a package index at the current archive position.
     *
     * @param index Package index to validate.
     * @param field Logical field name.
     * @param section Section name used in diagnostics.
     * @return Empty Status when no resolver is installed or validation succeeds.
     */
    Status validate_package_index(std::int32_t index, std::string_view field,
                                  const char* section) const {
        return validate_package_index(index, field, section, position());
    }
    /**
     * Validates a package index at an explicit byte offset.
     *
     * Returns success when no resolver or package-index callback is installed.
     *
     * @param index Package index to validate.
     * @param field Logical field name.
     * @param section Section name used in diagnostics.
     * @param offset Byte offset associated with the reference.
     * @return Callback Status, or Empty Status when unchecked.
     */
    Status validate_package_index(std::int32_t index, std::string_view field, const char* section,
                                  std::uint64_t offset) const;

    /**
     * Reads and validates a bounded int32 collection count on load.
     *
     * Rejects negative counts, counts above max_entries, and counts whose
     * minimum serialized span exceeds remaining input.
     *
     * @param count Receives the decoded count on success.
     * @param min_element_bytes Minimum serialized bytes per element.
     * @param max_entries Maximum allowed entry count.
     * @param section Section name used in diagnostics.
     * @param wording Legacy diagnostic wording.
     * @return Empty Status or malformed_structure Error.
     */
    Status bounded_count(std::int32_t& count, std::uint64_t min_element_bytes,
                         std::size_t max_entries, std::string_view section,
                         BoundedCountWording wording = BoundedCountWording::collection)
        requires is_loading
    {
        BoundedCountOptions options;
        options.min_element_bytes = min_element_bytes;
        options.max_entries = max_entries;
        options.section = section;
        options.wording = wording;
        return bounded_count(count, options);
    }
    /**
     * Reads and validates a bounded int32 collection count on load using options.
     *
     * @param count Receives the decoded count on success.
     * @param options Bounded count validation and diagnostic options.
     * @return Empty Status or malformed_structure Error.
     */
    Status bounded_count(std::int32_t& count, const BoundedCountOptions& options)
        requires is_loading
    {
        std::int32_t decoded = 0;
        const Status status = reader().read_i32(decoded);
        if (!status) {
            return status;
        }
        const std::uint64_t count_offset = position() - GInt32SizeBytes;
        if (decoded < 0) {
            return std::unexpected(count_negative_error(ErrorCategory::malformed_structure,
                                                        options.label, options.wording,
                                                        options.section, count_offset));
        }
        const std::uint64_t unsigned_count = static_cast<std::uint64_t>(decoded);
        if (unsigned_count > static_cast<std::uint64_t>(options.max_entries)) {
            return std::unexpected(
                count_limit_error(ErrorCategory::malformed_structure, decoded, options.max_entries,
                                  options.label, options.wording, options.section, count_offset));
        }
        if (options.min_element_bytes != 0U &&
            unsigned_count > reader().remaining() / options.min_element_bytes) {
            return std::unexpected(
                count_remaining_error(options.label, options.wording, options.section, position()));
        }
        count = decoded;
        return {};
    }
    /**
     * Validates and writes a bounded int32 collection count on save.
     *
     * @param count Entry count to write.
     * @param max_entries Maximum allowed entry count.
     * @param section Section name used in diagnostics.
     * @param wording Legacy diagnostic wording.
     * @return Empty Status or invalid_argument Error.
     */
    Status bounded_count(std::int32_t count, std::size_t max_entries, std::string_view section,
                         BoundedCountWording wording = BoundedCountWording::collection)
        requires is_saving
    {
        BoundedCountOptions options;
        options.max_entries = max_entries;
        options.section = section;
        options.wording = wording;
        return bounded_count(count, options);
    }
    /**
     * Validates and writes a bounded int32 collection count on save using options.
     *
     * @param count Entry count to write.
     * @param options Bounded count validation and diagnostic options.
     * @return Empty Status or invalid_argument Error.
     */
    Status bounded_count(std::int32_t count, const BoundedCountOptions& options)
        requires is_saving
    {
        if (count < 0) {
            return std::unexpected(count_negative_error(ErrorCategory::invalid_argument,
                                                        options.label, options.wording,
                                                        options.section, position()));
        }
        const std::uint64_t unsigned_count = static_cast<std::uint64_t>(count);
        if (unsigned_count > static_cast<std::uint64_t>(options.max_entries)) {
            return std::unexpected(count_limit_error(ErrorCategory::invalid_argument, count,
                                                     options.max_entries, options.label,
                                                     options.wording, options.section, position()));
        }
        stream_ref().write_i32(count);
        return {};
    }

    /**
     * Reads a bounded count-framed vector whose elements use value() dispatch.
     *
     * Retained as the shared count-framed vector helper for codecs with plain
     * element framing; codecs with custom preflight or sentinel rules keep
     * using bounded_count() directly. The count is validated before reserving
     * storage. On failure the vector may contain partially parsed elements.
     * Allocation failure may propagate from the underlying vector.
     *
     * @tparam T Element type providing serialization through value().
     * @param values Receives decoded elements.
     * @param min_element_bytes Minimum serialized bytes per element.
     * @param max_entries Maximum allowed element count.
     * @param section Section name used in diagnostics.
     * @param wording Legacy diagnostic wording.
     * @return Empty Status or the first count/element Error.
     */
    template <typename T>
    Status array(std::vector<T>& values, std::uint64_t min_element_bytes, std::size_t max_entries,
                 std::string_view section,
                 BoundedCountWording wording = BoundedCountWording::collection)
        requires is_loading
    {
        BoundedCountOptions options;
        options.min_element_bytes = min_element_bytes;
        options.max_entries = max_entries;
        options.section = section;
        options.wording = wording;
        return array(values, options);
    }
    /**
     * Reads a bounded count-framed vector using options.
     *
     * @tparam T Element type providing serialization through value().
     * @param values Receives decoded elements.
     * @param options Bounded count validation and diagnostic options.
     * @return Empty Status or the first count/element Error.
     */
    template <typename T>
    Status array(std::vector<T>& values, const BoundedCountOptions& options)
        requires is_loading
    {
        std::int32_t count = 0;
        const Status count_status = bounded_count(count, options);
        if (!count_status) {
            return count_status;
        }
        values.clear();
        values.reserve(static_cast<std::size_t>(count));
        for (std::int32_t index = 0; index < count; ++index) {
            values.emplace_back();
            const Status element_status = value(values.back());
            if (!element_status) {
                return element_status;
            }
        }
        return {};
    }
    /**
     * Writes a bounded count-framed vector whose elements use value() dispatch.
     *
     * @tparam T Element type providing serialization through value().
     * @param values Elements to write.
     * @param max_entries Maximum allowed element count.
     * @param section Section name used in diagnostics.
     * @param wording Legacy diagnostic wording.
     * @return Empty Status or the first count/element Error.
     */
    template <typename T>
    Status array(const std::vector<T>& values, std::size_t max_entries, std::string_view section,
                 BoundedCountWording wording = BoundedCountWording::collection)
        requires is_saving
    {
        BoundedCountOptions options;
        options.max_entries = max_entries;
        options.section = section;
        options.wording = wording;
        return array(values, options);
    }
    /**
     * Writes a bounded count-framed vector using options.
     *
     * @tparam T Element type providing serialization through value().
     * @param values Elements to write.
     * @param options Bounded count validation and diagnostic options.
     * @return Empty Status or the first count/element Error.
     */
    template <typename T>
    Status array(const std::vector<T>& values, const BoundedCountOptions& options)
        requires is_saving
    {
        if (values.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Collection count exceeds int32 range in " +
                                                  std::string(options.section),
                                              std::string(options.section), position()));
        }
        const std::int32_t count = static_cast<std::int32_t>(values.size());
        const Status count_status = bounded_count(count, options);
        if (!count_status) {
            return count_status;
        }
        for (const T& element : values) {
            const Status element_status = value(element);
            if (!element_status) {
                return element_status;
            }
        }
        return {};
    }

  private:
    using Stream = std::conditional_t<Mode == ArchiveMode::load, BinaryReader, BinaryWriter>;
    using Storage = std::variant<Stream*, Stream>;

    static constexpr std::uint64_t GInt32SizeBytes = 4U;

    BinaryArchive(BinaryReader&& owned_reader, const SerializationContext& context)
        requires is_loading
        : storage_(std::in_place_type<BinaryReader>, std::move(owned_reader)), context_(context) {}

    Stream& stream_ref() noexcept {
        Stream** borrowed = std::get_if<Stream*>(&storage_);
        if (borrowed != nullptr) {
            return **borrowed;
        }
        return std::get<Stream>(storage_);
    }
    const Stream& stream_ref() const noexcept {
        Stream* const* borrowed = std::get_if<Stream*>(&storage_);
        if (borrowed != nullptr) {
            return **borrowed;
        }
        return std::get<Stream>(storage_);
    }

    static Error count_negative_error(ErrorCategory category, std::string_view label,
                                      BoundedCountWording wording, std::string_view section,
                                      std::uint64_t offset) {
        std::string message;
        if (!label.empty()) {
            message = "Negative " + std::string(label) + " count in " + std::string(section);
        } else if (wording == BoundedCountWording::array) {
            message = "Negative array count in " + std::string(section);
        } else {
            message = "Negative collection count in " + std::string(section);
        }
        return make_error(category, std::move(message), std::string(section), offset);
    }
    static Error count_limit_error(ErrorCategory category, std::int32_t count,
                                   std::size_t max_entries, std::string_view label,
                                   BoundedCountWording wording, std::string_view section,
                                   std::uint64_t offset) {
        const std::uint64_t unsigned_count = static_cast<std::uint64_t>(count);
        std::string message;
        if (!label.empty()) {
            message = std::string(label) + " count " + std::to_string(unsigned_count) +
                      " exceeds limit " + std::to_string(max_entries) + " in " +
                      std::string(section);
        } else if (wording == BoundedCountWording::array) {
            message = "Array count exceeds configured limit in " + std::string(section);
        } else {
            message = "Collection count " + std::to_string(unsigned_count) + " exceeds limit " +
                      std::to_string(max_entries) + " in " + std::string(section);
        }
        return make_error(category, std::move(message), std::string(section), offset);
    }
    static Error count_remaining_error(std::string_view label, BoundedCountWording wording,
                                       std::string_view section, std::uint64_t offset) {
        std::string message;
        if (!label.empty()) {
            message =
                std::string(label) + " count exceeds remaining input in " + std::string(section);
        } else if (wording == BoundedCountWording::array) {
            message = "Array elements exceed remaining input in " + std::string(section);
        } else {
            message = "Collection count exceeds remaining input in " + std::string(section);
        }
        return make_error(ErrorCategory::malformed_structure, std::move(message),
                          std::string(section), offset);
    }

    Storage storage_;
    SerializationContext context_;
};

/** Load-direction archive alias. */
using LoadArchive = BinaryArchive<ArchiveMode::load>;
/** Save-direction archive alias. */
using SaveArchive = BinaryArchive<ArchiveMode::save>;

/**
 * Concept satisfied by shared serialization archives usable by codec helpers.
 */
template <typename Archive>
concept SerializationArchive = requires(Archive& archive, std::uint8_t sample) {
    { Archive::mode } -> std::convertible_to<ArchiveMode>;
    { Archive::is_loading } -> std::convertible_to<bool>;
    { Archive::is_saving } -> std::convertible_to<bool>;
    archive.has_versions();
    archive.file_versions();
    archive.ue4_at_least(0);
    archive.ue5_at_least(0);
    archive.custom_version(Guid{});
    archive.custom_at_least(Guid{}, 0);
    archive.limits();
    archive.diagnostics();
    archive.position();
    archive.byte_swapped();
    archive.value(sample);
    archive.validate_name_ref(NameRef{}, std::string_view{}, "");
    archive.validate_package_index(0, std::string_view{}, "");
};

} // namespace libuasset
