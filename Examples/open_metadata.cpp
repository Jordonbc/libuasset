// SPDX-License-Identifier: MPL-2.0

/*
 * open_metadata: open an uncooked standalone .uasset/.umap package read-only and
 * print package-level metadata and diagnostics.
 *
 * Consumes only the installed public C ABI; ownership of library resources is
 * tied to local RAII helpers so every early return releases them.
 */

#include <libuasset/libuasset.h>

#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>

namespace {

/// Owns a library-allocated uasset_string and exposes it as string_view.
class OwnedString {
  public:
    OwnedString() noexcept = default;
    explicit OwnedString(uasset_string owned) noexcept : string_(owned) {}

    OwnedString(const OwnedString&) = delete;
    OwnedString& operator=(const OwnedString&) = delete;

    ~OwnedString() { release(); }

    uasset_string* out() noexcept { return &string_; }

    std::string_view view() const noexcept {
        return string_.data != nullptr ? std::string_view(string_.data, string_.length)
                                       : std::string_view{};
    }

  private:
    void release() noexcept { uasset_string_release(&string_); }

    uasset_string string_{};
};

struct PackageDeleter {
    void operator()(uasset_package* package) const noexcept { uasset_package_release(package); }
};

using PackagePtr = std::unique_ptr<uasset_package, PackageDeleter>;

/// Takes ownership of an owned string embedded in a C output struct so RAII
/// releases it and the struct no longer aliases the buffer.
OwnedString take_owned(uasset_string& string) noexcept {
    uasset_string moved = string;
    string = {};
    return OwnedString(moved);
}

const char* severity_name(uasset_severity severity) {
    switch (severity) {
    case UASSET_SEVERITY_INFO:
        return "INFO";
    case UASSET_SEVERITY_WARNING:
        return "WARNING";
    case UASSET_SEVERITY_ERROR:
        return "ERROR";
    default:
        return "UNKNOWN";
    }
}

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

std::string hex_flags(std::uint32_t flags) {
    std::ostringstream stream;
    stream << "0x" << std::hex << std::setw(8) << std::setfill('0') << flags;
    return stream.str();
}

void usage(const char* program) {
    std::cerr << "Usage: " << program << " <package.uasset|package.umap>\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        usage(argc > 0 ? argv[0] : "open_metadata");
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

    uasset_package_metadata metadata{};
    uasset_error_clear(&error);
    const uasset_status status = uasset_package_get_metadata(package.get(), &metadata, &error);
    if (status != UASSET_OK) {
        print_error("Failed to read package metadata", status, error);
        return 1;
    }
    const OwnedString package_name = take_owned(metadata.package_name);

    std::cout << "Package: "
              << (package_name.view().empty() ? std::string_view("(none)") : package_name.view())
              << '\n';
    std::cout << "  stored flags:    " << hex_flags(metadata.package_flags) << " ("
              << metadata.package_flags << ")\n";
    std::cout << "  effective flags: " << hex_flags(metadata.effective_package_flags) << " ("
              << metadata.effective_package_flags << ")\n";
    std::cout << "  file version UE4: " << metadata.file_version_ue4
              << (metadata.file_version_ue4 == 0 ? " (0 means absent)" : "") << '\n';
    std::cout << "  file version UE5: " << metadata.file_version_ue5
              << (metadata.file_version_ue5 == 0 ? " (0 means absent)" : "") << '\n';
    std::cout << "  names:   " << metadata.name_count << '\n';
    std::cout << "  imports: " << metadata.import_count << '\n';
    std::cout << "  exports: " << metadata.export_count << '\n';

    const std::uint32_t diagnostic_count = uasset_package_diagnostic_count(package.get());
    std::cout << "Diagnostics: " << diagnostic_count << '\n';
    bool failed = false;
    for (std::uint32_t i = 0U; i < diagnostic_count; ++i) {
        uasset_severity severity = UASSET_SEVERITY_INFO;
        OwnedString message;
        uasset_error_clear(&error);
        const uasset_status diagnostic_status =
            uasset_package_get_diagnostic(package.get(), i, &severity, message.out(), &error);
        if (diagnostic_status != UASSET_OK) {
            print_error("Failed to read diagnostic", diagnostic_status, error);
            failed = true;
            break;
        }
        std::cout << "  [" << i << "] " << severity_name(severity) << ": " << message.view()
                  << '\n';
    }
    return failed ? 1 : 0;
}
