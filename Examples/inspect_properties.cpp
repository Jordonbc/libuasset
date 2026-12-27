// SPDX-License-Identifier: MPL-2.0

/*
 * inspect_properties: enumerate the top-level properties of one export and decode
 * each value tree, reporting absent vs unsupported data distinctly.
 *
 * Consumes only the installed public C ABI; package, property snapshot, value
 * trees and owned strings are released through local RAII helpers on every path.
 */

#include <libuasset/libuasset.h>

#include <charconv>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <memory>
#include <string_view>

namespace {

/// Owns a library-allocated uasset_string and exposes it as string_view.
class OwnedString {
  public:
    OwnedString() noexcept = default;
    explicit OwnedString(uasset_string owned) noexcept : string_(owned) {}

    OwnedString(const OwnedString&) = delete;
    OwnedString& operator=(const OwnedString&) = delete;

    ~OwnedString() { uasset_string_release(&string_); }

    uasset_string* out() noexcept { return &string_; }

    std::string_view view() const noexcept {
        return string_.data != nullptr ? std::string_view(string_.data, string_.length)
                                       : std::string_view{};
    }

  private:
    uasset_string string_{};
};

/// Takes ownership of an owned string embedded in a C output struct so RAII
/// releases it and the struct no longer aliases the buffer.
OwnedString take_owned(uasset_string& string) noexcept {
    uasset_string moved = string;
    string = {};
    return OwnedString(moved);
}

struct PackageDeleter {
    void operator()(uasset_package* package) const noexcept { uasset_package_release(package); }
};
using PackagePtr = std::unique_ptr<uasset_package, PackageDeleter>;

struct PropertySnapshotDeleter {
    void operator()(uasset_property_snapshot* snapshot) const noexcept {
        uasset_property_snapshot_release(snapshot);
    }
};
using PropertySnapshotPtr = std::unique_ptr<uasset_property_snapshot, PropertySnapshotDeleter>;

struct ValueTreeDeleter {
    void operator()(uasset_value_tree* tree) const noexcept { uasset_value_tree_release(tree); }
};
using ValueTreePtr = std::unique_ptr<uasset_value_tree, ValueTreeDeleter>;

void print_error(const char* context, uasset_status status, const uasset_error& error) {
    std::cerr << context << ": " << uasset_status_name(status) << " (status "
              << static_cast<int>(status) << ")\n";
    if (error.category[0] != '\0') {
        std::cerr << "  category: " << error.category << '\n';
    }
    if (error.message[0] != '\0') {
        std::cerr << "  message: " << error.message << '\n';
    }
    if (error.section[0] != '\0') {
        std::cerr << "  section: " << error.section << '\n';
    }
    if (error.path[0] != '\0') {
        std::cerr << "  path: " << error.path << '\n';
    }
    if (error.has_offset != 0U) {
        std::cerr << "  offset: " << error.offset << '\n';
    }
}

bool is_unsupported(uasset_status status) {
    return status == UASSET_ERROR_UNSUPPORTED_OPERATION ||
           status == UASSET_ERROR_SCHEMA_UNRESOLVED;
}

const char* category_name(std::uint32_t category) {
    switch (category) {
    case UASSET_VALUE_CATEGORY_NONE:
        return "NONE";
    case UASSET_VALUE_CATEGORY_BOOL:
        return "BOOL";
    case UASSET_VALUE_CATEGORY_INTEGER:
        return "INTEGER";
    case UASSET_VALUE_CATEGORY_UNSIGNED:
        return "UNSIGNED";
    case UASSET_VALUE_CATEGORY_FLOAT:
        return "FLOAT";
    case UASSET_VALUE_CATEGORY_STRING:
        return "STRING";
    case UASSET_VALUE_CATEGORY_NAME:
        return "NAME";
    case UASSET_VALUE_CATEGORY_ENUM:
        return "ENUM";
    case UASSET_VALUE_CATEGORY_TEXT:
        return "TEXT";
    case UASSET_VALUE_CATEGORY_REFERENCE:
        return "REFERENCE";
    case UASSET_VALUE_CATEGORY_DELEGATE:
        return "DELEGATE";
    case UASSET_VALUE_CATEGORY_FIELD_PATH:
        return "FIELD_PATH";
    case UASSET_VALUE_CATEGORY_STRUCT:
        return "STRUCT";
    case UASSET_VALUE_CATEGORY_ARRAY:
        return "ARRAY";
    case UASSET_VALUE_CATEGORY_SET:
        return "SET";
    case UASSET_VALUE_CATEGORY_MAP:
        return "MAP";
    case UASSET_VALUE_CATEGORY_MAP_ENTRY:
        return "MAP_ENTRY";
    case UASSET_VALUE_CATEGORY_OPTIONAL:
        return "OPTIONAL";
    case UASSET_VALUE_CATEGORY_BYTE_ARRAY:
        return "BYTE_ARRAY";
    case UASSET_VALUE_CATEGORY_UNKNOWN:
        return "UNKNOWN";
    default:
        return "INVALID";
    }
}

void print_optional_text(const uasset_value_tree* tree, std::uint32_t node_index,
                         uasset_value_text_field field, const char* label, uasset_error& error) {
    OwnedString text;
    uasset_error_clear(&error);
    const uasset_status status =
        uasset_value_tree_get_text(tree, node_index, field, text.out(), &error);
    if (status == UASSET_OK) {
        std::cout << " " << label << "=\"" << text.view() << "\"";
    } else {
        std::cout << " " << label << "=(unavailable)";
    }
}

void print_decoded_tree(const uasset_value_tree* tree, uasset_error& error) {
    const std::uint32_t node_count = uasset_value_tree_node_count(tree);
    uasset_value_node root{};
    uasset_error_clear(&error);
    const uasset_status status = uasset_value_tree_get_node(tree, 0U, &root, &error);
    std::cout << "    decoded nodes=" << node_count;
    if (status != UASSET_OK) {
        std::cout << " root=(unavailable)\n";
        return;
    }
    std::cout << " root_category=" << category_name(root.category) << " root_role=" << root.role
              << " children=" << root.child_count;
    if (root.category == UASSET_VALUE_CATEGORY_ARRAY ||
        root.category == UASSET_VALUE_CATEGORY_SET || root.category == UASSET_VALUE_CATEGORY_MAP ||
        root.category == UASSET_VALUE_CATEGORY_BYTE_ARRAY) {
        std::cout << " elements=" << root.element_count;
    } else if (root.category == UASSET_VALUE_CATEGORY_BOOL) {
        std::cout << " boolean=" << static_cast<unsigned>(root.boolean);
    } else if (root.category == UASSET_VALUE_CATEGORY_INTEGER) {
        std::cout << " value=" << root.signed_integer;
    } else if (root.category == UASSET_VALUE_CATEGORY_UNSIGNED) {
        std::cout << " value=" << root.unsigned_integer;
    } else if (root.category == UASSET_VALUE_CATEGORY_FLOAT) {
        char buffer[64];
        const int written = std::snprintf(buffer, sizeof(buffer), "%g", root.floating_point);
        if (written > 0) {
            std::cout << " value=" << buffer;
        } else {
            std::cout << " value=(unavailable)";
        }
    }

    print_optional_text(tree, 0U, UASSET_VALUE_TEXT_FIELD_NAME, "field_name", error);
    if (root.category == UASSET_VALUE_CATEGORY_STRING) {
        print_optional_text(tree, 0U, UASSET_VALUE_TEXT_STRING, "string", error);
    } else if (root.category == UASSET_VALUE_CATEGORY_NAME ||
               root.category == UASSET_VALUE_CATEGORY_ENUM ||
               root.category == UASSET_VALUE_CATEGORY_DELEGATE) {
        print_optional_text(tree, 0U, UASSET_VALUE_TEXT_NAME, "name", error);
    } else if (root.category == UASSET_VALUE_CATEGORY_REFERENCE) {
        print_optional_text(tree, 0U, UASSET_VALUE_TEXT_REFERENCE, "reference", error);
    }
    std::cout << '\n';
}

bool parse_uint32(std::string_view text, std::uint32_t& out) {
    if (text.empty()) {
        return false;
    }
    std::uint32_t value = 0U;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || end != text.data() + text.size()) {
        return false;
    }
    out = value;
    return true;
}

void usage(const char* program) {
    std::cerr << "Usage: " << program << " <package.uasset|package.umap> <export-index>\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        usage(argc > 0 ? argv[0] : "inspect_properties");
        return 2;
    }
    std::uint32_t export_index = 0U;
    if (!parse_uint32(argv[2], export_index)) {
        std::cerr << "Invalid export index \"" << argv[2]
                  << "\": expected an unsigned 32-bit integer.\n";
        usage(argv[0]);
        return 2;
    }

    uasset_open_options options{};
    uasset_open_options_init(&options);

    uasset_error error{};
    const PackagePtr package(uasset_package_open_file(argv[1], &options, &error));
    if (!package) {
        const uasset_status status = error.code != UASSET_OK ? error.code : UASSET_ERROR_IO;
        print_error("Failed to open package", status, error);
        return 1;
    }

    uasset_object_metadata object{};
    uasset_error_clear(&error);
    uasset_status status = uasset_package_get_object_metadata(
        package.get(), UASSET_OBJECT_EXPORT, export_index, &object, &error);
    if (status != UASSET_OK) {
        print_error("Failed to read export metadata", status, error);
        return 1;
    }
    const OwnedString object_name = take_owned(object.name);
    const OwnedString object_path = take_owned(object.path);
    const OwnedString class_path = take_owned(object.class_path);

    std::cout << "Export[" << export_index << "]: path=\"" << object_path.view()
              << "\" class_path=\"" << class_path.view() << "\"\n";

    PropertySnapshotPtr snapshot;
    uasset_error_clear(&error);
    uasset_property_snapshot* raw_snapshot = nullptr;
    status = uasset_package_read_properties(package.get(), export_index, &raw_snapshot, &error);
    snapshot.reset(raw_snapshot);
    if (status != UASSET_OK) {
        if (is_unsupported(status)) {
            print_error("Unsupported property layout for this export", status, error);
        } else {
            print_error("Failed to read properties for this export", status, error);
        }
        return 1;
    }
    if (!snapshot) {
        print_error("Failed to read properties for this export", UASSET_ERROR_INTERNAL, error);
        return 1;
    }

    const std::uint32_t count = uasset_property_snapshot_count(snapshot.get());
    if (count == 0U) {
        std::cout << "No tagged properties are present in this export (absent, not unsupported).\n";
        return 0;
    }

    std::cout << "Properties: " << count << '\n';
    std::uint32_t unsupported_count = 0U;
    for (std::uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
        uasset_property_info info{};
        uasset_error_clear(&error);
        status = uasset_property_snapshot_get_info(snapshot.get(), ordinal, &info, &error);
        if (status != UASSET_OK) {
            print_error("Failed to read property descriptor", status, error);
            return 1;
        }
        const OwnedString name = take_owned(info.name);
        const OwnedString type_name = take_owned(info.type_name);
        std::cout << "  [" << ordinal << "] name=\"" << name.view() << "\" type=\""
                  << type_name.view() << "\" array_index=" << info.array_index
                  << (info.has_array_index != 0U ? "" : " (implicit)") << '\n';

        ValueTreePtr tree;
        uasset_error_clear(&error);
        uasset_value_tree* raw_tree = nullptr;
        status = uasset_property_snapshot_decode(package.get(), snapshot.get(), ordinal, &raw_tree,
                                                 &error);
        tree.reset(raw_tree);
        if (status == UASSET_OK) {
            if (!tree) {
                std::cout << "    decoded nodes=0 root=(unavailable)\n";
                continue;
            }
            print_decoded_tree(tree.get(), error);
        } else if (is_unsupported(status)) {
            std::cout << "    unsupported: " << uasset_status_name(status);
            if (error.message[0] != '\0') {
                std::cout << " - " << error.message;
            }
            std::cout << '\n';
            ++unsupported_count;
        } else {
            print_error("Failed to decode property value", status, error);
            return 1;
        }
    }

    if (unsupported_count > 0U) {
        std::cout << unsupported_count << " property value(s) were unsupported and not decoded.\n";
    }
    return 0;
}
