#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>

#include "versioning.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

bool contains(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

constexpr std::int32_t kNegativeRevision = -1;

void test_builtin_custom_version_bounds() {
    const std::vector<libuasset::RegisteredCustomVersion>& registered =
        libuasset::registered_custom_versions();
    CHECK(!registered.empty());
    for (const libuasset::RegisteredCustomVersion& descriptor : registered) {
        if (descriptor.has_latest_supported) {
            libuasset::CustomVersionContainer negative;
            negative.set(descriptor.key, kNegativeRevision);
            libuasset::Diagnostics negative_diagnostics;
            const libuasset::Status negative_status =
                libuasset::validate_custom_version_container(negative, negative_diagnostics);
            CHECK(!negative_status.has_value());
            if (!negative_status) {
                CHECK(negative_status.error().category ==
                      libuasset::ErrorCategory::malformed_structure);
                CHECK(negative_status.error().limit == "minimum=0");
                CHECK(contains(negative_status.error().path, descriptor.name));
                const libuasset::CustomVersionContext& context =
                    negative_status.error().custom_version;
                CHECK(context.present);
                CHECK(context.key_words[0] == descriptor.key.a &&
                      context.key_words[1] == descriptor.key.b &&
                      context.key_words[2] == descriptor.key.c &&
                      context.key_words[3] == descriptor.key.d);
                CHECK(context.stored_version == kNegativeRevision);
                CHECK(context.has_allowed_bound && context.allowed_bound == 0);
            }

            libuasset::CustomVersionContainer latest;
            latest.set(descriptor.key, descriptor.latest_supported);
            libuasset::Diagnostics latest_diagnostics;
            CHECK(libuasset::validate_custom_version_container(latest, latest_diagnostics)
                      .has_value());
            CHECK(!latest_diagnostics.has_warnings());

            libuasset::CustomVersionContainer newer;
            newer.set(descriptor.key, descriptor.latest_supported + 1);
            libuasset::Diagnostics newer_diagnostics;
            const libuasset::Status newer_status =
                libuasset::validate_custom_version_container(newer, newer_diagnostics);
            CHECK(!newer_status.has_value());
            if (!newer_status) {
                CHECK(newer_status.error().category ==
                      libuasset::ErrorCategory::unsupported_version);
                CHECK(contains(newer_status.error().limit, "latest_supported="));
                const libuasset::CustomVersionContext& context =
                    newer_status.error().custom_version;
                CHECK(context.present);
                CHECK(context.key_words[0] == descriptor.key.a &&
                      context.key_words[1] == descriptor.key.b &&
                      context.key_words[2] == descriptor.key.c &&
                      context.key_words[3] == descriptor.key.d);
                CHECK(context.stored_version == descriptor.latest_supported + 1);
                CHECK(context.has_allowed_bound &&
                      context.allowed_bound == descriptor.latest_supported);
            }
        } else {
            libuasset::CustomVersionContainer signed_values;
            signed_values.set(descriptor.key, kNegativeRevision);
            libuasset::Diagnostics negative_diagnostics;
            CHECK(libuasset::validate_custom_version_container(signed_values,
                                                               negative_diagnostics)
                      .has_value());
            CHECK(!negative_diagnostics.has_warnings());

            signed_values.set(descriptor.key, std::numeric_limits<std::int32_t>::max());
            libuasset::Diagnostics upper_diagnostics;
            CHECK(libuasset::validate_custom_version_container(signed_values, upper_diagnostics)
                      .has_value());
            CHECK(!upper_diagnostics.has_warnings());
        }
    }
}

void test_dynamic_registration_bounds() {
    const libuasset::Guid unbounded_key{0xC0DEC0DEU, 0x01020304U, 0x05060708U, 0x090A0B0CU};
    CHECK(libuasset::register_custom_version(unbounded_key, "SyntheticUnboundedPlugin", 0, false)
              .has_value());
    const std::optional<libuasset::RegisteredCustomVersion> unbounded =
        libuasset::find_registered_custom_version(unbounded_key);
    CHECK(unbounded.has_value());
    if (unbounded) {
        CHECK(!unbounded->has_latest_supported);
    }

    libuasset::CustomVersionContainer signed_values;
    signed_values.set(unbounded_key, std::numeric_limits<std::int32_t>::min());
    libuasset::Diagnostics diagnostics;
    CHECK(libuasset::validate_custom_version_container(signed_values, diagnostics).has_value());
    CHECK(!diagnostics.has_warnings());

    signed_values.set(unbounded_key, std::numeric_limits<std::int32_t>::max());
    libuasset::Diagnostics positive_diagnostics;
    CHECK(libuasset::validate_custom_version_container(signed_values, positive_diagnostics)
              .has_value());
    CHECK(!positive_diagnostics.has_warnings());

    const libuasset::Guid bounded_key{0x0BADF00DU, 0x11121314U, 0x15161718U, 0x191A1B1CU};
    CHECK(libuasset::register_custom_version(bounded_key, "SyntheticBoundedPlugin", 3, true)
              .has_value());
    libuasset::CustomVersionContainer bounded;
    bounded.set(bounded_key, 3);
    libuasset::Diagnostics bounded_diagnostics;
    CHECK(libuasset::validate_custom_version_container(bounded, bounded_diagnostics).has_value());
    CHECK(!bounded_diagnostics.has_warnings());

    bounded.set(bounded_key, -1);
    libuasset::Diagnostics negative_diagnostics;
    const libuasset::Status negative_status =
        libuasset::validate_custom_version_container(bounded, negative_diagnostics);
    CHECK(!negative_status.has_value());
    if (!negative_status) {
        CHECK(negative_status.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(negative_status.error().limit == "minimum=0");
        CHECK(negative_status.error().custom_version.present);
        CHECK(negative_status.error().custom_version.key_words[0] == bounded_key.a &&
              negative_status.error().custom_version.key_words[1] == bounded_key.b &&
              negative_status.error().custom_version.key_words[2] == bounded_key.c &&
              negative_status.error().custom_version.key_words[3] == bounded_key.d);
        CHECK(negative_status.error().custom_version.stored_version == -1);
        CHECK(negative_status.error().custom_version.has_allowed_bound &&
              negative_status.error().custom_version.allowed_bound == 0);
    }
}

void test_unknown_custom_version_negative_preserved() {
    const libuasset::Guid unknown{0x13572468U, 0x24681357U, 0x10203040U, 0x50607080U};
    libuasset::CustomVersionContainer container;
    container.set(unknown, -7);
    libuasset::Diagnostics diagnostics;
    CHECK(libuasset::validate_custom_version_container(container, diagnostics).has_value());
    CHECK(diagnostics.has_warnings());
    if (!diagnostics.items().empty()) {
        const libuasset::Diagnostic& diagnostic = diagnostics.items()[0];
        CHECK(diagnostic.severity == libuasset::Severity::warning);
        CHECK(contains(diagnostic.message, unknown.to_string().c_str()));
        CHECK(diagnostic.custom_version.present);
        CHECK(diagnostic.custom_version.key_words[0] == unknown.a &&
              diagnostic.custom_version.key_words[1] == unknown.b &&
              diagnostic.custom_version.key_words[2] == unknown.c &&
              diagnostic.custom_version.key_words[3] == unknown.d);
        CHECK(diagnostic.custom_version.stored_version == -7);
        CHECK(!diagnostic.custom_version.has_allowed_bound);
    }
}

} // namespace

int main() {
    test_builtin_custom_version_bounds();
    test_dynamic_registration_bounds();
    test_unknown_custom_version_negative_preserved();
    if (GFailures == 0) {
        std::printf("[PASS] unit.custom_version_validation\n");
        return 0;
    }
    std::fprintf(stderr, "%d custom version validation check(s) failed\n", GFailures);
    return 1;
}
