#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "schema/struct_schema_resolution.h"
#include <libuasset/advanced/schema/external_schema.h>

/** Cache key for one root schema resolution request in a context. */
struct ExternalSchemaResolutionCacheKey {
    /** Root package whose schema reference is resolved. */
    const libuasset::Package* package = nullptr;
    /** Raw package reference in the root package. */
    std::int32_t reference = 0;
    /** Root package table sizes and package name fingerprint. */
    std::size_t export_count = 0U;
    std::size_t import_count = 0U;
    std::size_t name_count = 0U;
    std::string package_name;

    friend bool operator<(const ExternalSchemaResolutionCacheKey& left,
                          const ExternalSchemaResolutionCacheKey& right) {
        if (left.package != right.package) {
            return left.package < right.package;
        }
        if (left.reference != right.reference) {
            return left.reference < right.reference;
        }
        if (left.export_count != right.export_count) {
            return left.export_count < right.export_count;
        }
        if (left.import_count != right.import_count) {
            return left.import_count < right.import_count;
        }
        if (left.name_count != right.name_count) {
            return left.name_count < right.name_count;
        }
        return left.package_name < right.package_name;
    }
};

/** One cached resolution together with the digest of its input package state. */
struct ExternalSchemaResolutionCacheEntry {
    /** BLAKE3 digest of the root package and registration inputs used to resolve. */
    std::array<std::uint8_t, 32> input_digest{};
    /** Shared cached resolution result. */
    std::shared_ptr<const libuasset::StructSchemaResolution> resolution;
};

/** One registered borrowed external package. */
struct ExternalSchemaRegistration {
    /** View passed to the resolver with id, borrowed package and caller path spelling. */
    libuasset::RegisteredSchemaPackage view;
    /** Borrowed public handle kept for identity comparison only. */
    const uasset_package* handle = nullptr;
};

/** Definition of the opaque public external schema context. */
struct uasset_external_schema_context {
    /** Maximum number of registered packages. */
    std::uint32_t max_packages = 0U;
    /** Budgets applied to each resolution request. */
    libuasset::SchemaResolutionBudgets budgets;
    /** Registrations in insertion order. */
    std::vector<ExternalSchemaRegistration> registrations;
    /** Next immutable package identity assigned to a registration. */
    std::uint64_t next_package_id = 1U;
    /** Cached immutable successes and failures keyed by package, reference and table shape. */
    std::map<ExternalSchemaResolutionCacheKey, ExternalSchemaResolutionCacheEntry> cache;
};

namespace libuasset::external_schema_detail {

/**
 * Resolves one root reference using the context's registrations and cache.
 *
 * @param context Non-NULL context.
 * @param package Root package supplying the reference and schema source.
 * @param reference Raw package reference.
 * @return Shared cached resolution result, owned by the context.
 */
std::shared_ptr<const StructSchemaResolution> resolve_or_cache(uasset_external_schema_context& context,
                                                               const Package& package,
                                                               std::int32_t reference);

/**
 * Finds one registered borrowed package by ASCII case-insensitive path.
 *
 * @param context Registered external schema context.
 * @param package_path Canonical package path to find.
 * @return Registration view or nullptr when absent.
 */
const RegisteredSchemaPackage*
find_registered_schema_package(const uasset_external_schema_context& context,
                               std::string_view package_path);

/**
 * Returns the resolution budgets configured on a context.
 *
 * @param context Registered external schema context.
 * @return Budget configuration applied to resolutions using the context.
 */
const SchemaResolutionBudgets& context_schema_budgets(const uasset_external_schema_context& context);

/** Schema resolution environment backed by one external schema context. */
class ContextSchemaEnvironment final : public SchemaResolutionEnvironment {
  public:
    /** Binds the environment to one context for a single resolution call. */
    explicit ContextSchemaEnvironment(const uasset_external_schema_context& context) noexcept;

    const RegisteredSchemaPackage*
    find_schema_package(std::string_view package_path) const override;

    const SchemaResolutionBudgets& schema_resolution_budgets() const noexcept override;

  private:
    /** Context supplying registrations and budgets. */
    const uasset_external_schema_context& context_;
};

} // namespace libuasset::external_schema_detail
