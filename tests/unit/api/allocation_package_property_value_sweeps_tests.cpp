#include <libuasset/advanced/property/value_convert.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "property/values_internal.h"
#include "support/allocation/allocation_failure_support.h"
#include "support/allocation/allocation_sweep_case.h"
#include "support/package/golden_packages.h"

using namespace allocation_test;

namespace {

constexpr const char* kLongFieldText = "AllocatorFailureLongPropertyReferenceText";

/** Appends one text value to a decoded document and returns its span. */
libuasset::ValueTextSpan append_text(libuasset::DecodedPropertyValue& document,
                                     const std::string& text) {
    const std::uint32_t offset = static_cast<std::uint32_t>(document.text_pool.size());
    document.text_pool.insert(document.text_pool.end(), text.begin(), text.end());
    return libuasset::ValueTextSpan{offset, static_cast<std::uint32_t>(text.size())};
}

/** Opens the F6 fixture and decodes one property value for getter sweeps. */
bool open_fixture_value(const std::vector<std::uint8_t>& bytes, uasset_package*& package,
                        uasset_property_value*& value) {
    uasset_error open_error{};
    package = uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &open_error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return false;
    }
    uasset_error decode_error{};
    CHECK(uasset_package_decode_export_property_value(package, 0U, 0U, &value, &decode_error) == UASSET_OK);
    CHECK(value != nullptr);
    if (value == nullptr) {
        return false;
    }
    libuasset::DecodedPropertyValue& document = value->document;
    const libuasset::ValueTextSpan span = append_text(document, kLongFieldText);
    libuasset::DecodedValueNode& node = document.nodes[0];
    node.reference_path = span;
    node.sub_path = span;
    node.kind = UASSET_VALUE_STRUCT;
    node.has_type_tree_struct_guid = true;
    node.type_tree_struct_guid_text = span;
    libuasset::Diagnostic diagnostic;
    diagnostic.severity = libuasset::Severity::warning;
    diagnostic.message = kLongFieldText;
    diagnostic.section = "values";
    diagnostic.has_offset = true;
    diagnostic.offset = 42U;
    diagnostic.path = "Export.Property";
    diagnostic.limit = "allocator";
    document.diagnostics.push_back(std::move(diagnostic));
    return true;
}

/** Sweeps property-value text getters that copy decoded text spans. */
void sweep_property_value_text_getters(const uasset_property_value* value) {
    sweep_package_case<OneString>(
        "uasset_property_value_get_reference_path", value,
        [](const void* context, OneString& o, uasset_error* e) {
            return uasset_property_value_get_reference_path(
                static_cast<const uasset_property_value*>(context), 0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    sweep_package_case<OneString>(
        "uasset_property_value_get_sub_path", value,
        [](const void* context, OneString& o, uasset_error* e) {
            return uasset_property_value_get_sub_path(static_cast<const uasset_property_value*>(context),
                                                  0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);

    sweep_package_case<OneString>(
        "uasset_property_value_get_struct_type_guid_name", value,
        [](const void* context, OneString& o, uasset_error* e) {
            return uasset_property_value_get_struct_type_guid_name(
                static_cast<const uasset_property_value*>(context), 0U, &o.value, e);
        },
        [](const OneString& o, const SweepResult& r) { verify_string(o.value, r); }, cleanup_one);
}

/** Sweeps diagnostic text access that copies stored diagnostic messages. */
void sweep_property_value_diagnostics(const uasset_property_value* value) {
    struct DiagnosticOutputs {
        uasset_severity severity = UASSET_SEVERITY_INFO;
        uasset_string message{};
    };
    sweep_package_case<DiagnosticOutputs>(
        "uasset_property_value_get_diagnostic", value,
        [](const void* context, DiagnosticOutputs& o, uasset_error* e) {
            return uasset_property_value_get_diagnostic(static_cast<const uasset_property_value*>(context),
                                                    0U, &o.severity, &o.message, e);
        },
        [](const DiagnosticOutputs& o, const SweepResult& r) { verify_string(o.message, r); },
        [](DiagnosticOutputs& o) { uasset_string_release(&o.message); });

    struct ConversionOutputs {
        uasset_conversion_diagnostic_info info{};
        uasset_string message{};
    };
    sweep_package_case<ConversionOutputs>(
        "uasset_property_value_get_conversion_diagnostic", value,
        [](const void* context, ConversionOutputs& o, uasset_error* e) {
            return uasset_property_value_get_conversion_diagnostic(
                static_cast<const uasset_property_value*>(context), 0U, &o.info, &o.message, e);
        },
        [](const ConversionOutputs& o, const SweepResult& r) { verify_string(o.message, r); },
        [](ConversionOutputs& o) { uasset_string_release(&o.message); });
}

} // namespace

int main() {
    const std::vector<std::uint8_t> f6 = test_fixtures::build_f6_base_package();
    uasset_package* package = nullptr;
    uasset_property_value* value = nullptr;
    if (open_fixture_value(f6, package, value)) {
        sweep_property_value_text_getters(value);
        sweep_property_value_diagnostics(value);
        uasset_property_value_release(value);
    }
    if (package != nullptr) {
        uasset_package_release(package);
    }
    if (GFailures == 0) {
        std::printf("[PASS] unit.allocation_package_property_value_sweeps\n");
        return 0;
    }
    std::fprintf(stderr, "%d allocation property value check(s) failed\n", GFailures);
    return 1;
}
