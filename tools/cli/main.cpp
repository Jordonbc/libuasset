#include <libuasset/libuasset.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace {

constexpr int kExitSuccess = 0;
constexpr int kExitFailure = 1;
constexpr int kExitUsageError = 2;
constexpr int kExitNotIdentical = 3;
constexpr std::size_t kJsonEscapeReserveExtra = 8;
constexpr unsigned char kJsonEscapeControlLimit = 0x20U;
constexpr unsigned int kHexNibbleShift = 4U;
constexpr unsigned int kHexNibbleMask = 0x0FU;
constexpr std::size_t kFileReadBufferSize = 16384;
constexpr std::size_t kPathArgumentCount = 2;
constexpr std::size_t kRoundtripArgumentCount = 3;

void print_usage(std::ostream& out) {
    out << "Usage: libuasset-cli <command> [options] <arguments>\n"
        << "\n"
        << "Commands:\n"
        << "  info <package>                 Show package summary metadata\n"
        << "  names <package>                List name table entries\n"
        << "  imports <package>              List import table entries\n"
        << "  exports <package>              List export table entries\n"
        << "  dependencies <package>         Show dependencies and soft references\n"
        << "  validate <package>             Validate package and show diagnostics\n"
        << "  roundtrip <input> <output>     Reserialize to output and verify reopening\n"
        << "\n"
        << "Options:\n"
        << "  --json                         Machine-readable JSON output where supported\n"
        << "  --verify-hash                  Verify stored SavedHash when present\n"
        << "  --require-identical            roundtrip: fail if output bytes differ from input\n"
        << "  -h, --help                     Show this help message\n"
        << "  -V, --version                  Show the libuasset version\n"
        << "\n"
        << "Exit codes: 0 success, 1 operation/validation error, 2 usage error, 3 roundtrip\n"
        << "byte-identity requirement failed.\n"
        << "\n"
        << "The CLI is a development and integration-testing utility that exercises the public C "
           "API.\n";
}

void print_error(const lu_error& error) {
    std::cerr << "error [" << lu_status_name(error.code) << "]";
    if (error.category[0] != '\0') {
        std::cerr << " " << error.category;
    }
    if (error.section[0] != '\0') {
        std::cerr << " (" << error.section << ")";
    }
    if (error.has_offset != 0U) {
        std::cerr << " at offset " << error.offset;
    }
    std::cerr << ": " << error.message << "\n";
}

std::string json_escape(std::string_view input) {
    std::string out;
    out.reserve(input.size() + kJsonEscapeReserveExtra);
    for (char raw : input) {
        const unsigned char byte = static_cast<unsigned char>(raw);
        switch (byte) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (byte < kJsonEscapeControlLimit) {
                static constexpr char kHex[] = "0123456789abcdef";
                out += "\\u00";
                out.push_back(kHex[(byte >> kHexNibbleShift) & kHexNibbleMask]);
                out.push_back(kHex[byte & kHexNibbleMask]);
            } else {
                out.push_back(raw);
            }
            break;
        }
    }
    return out;
}

bool get_lu_string(lu_status status, lu_string& value, lu_error& error, std::string& out) {
    if (status != LU_OK) {
        print_error(error);
        return false;
    }
    out.assign(value.data == nullptr ? "" : value.data, value.length);
    lu_string_release(&value);
    return true;
}

bool resolve_name(lu_package* package, lu_name_ref name, std::string& out) {
    lu_string string;
    string.data = nullptr;
    string.length = 0;
    lu_error error;
    lu_status status = lu_package_resolve_name(package, name, &string, &error);
    if (status != LU_OK) {
        print_error(error);
        return false;
    }
    out.assign(string.data == nullptr ? "" : string.data, string.length);
    lu_string_release(&string);
    return true;
}

bool open_package(const std::string& path, bool verify_hash, lu_package*& package) {
    lu_open_options options;
    lu_open_options_init(&options);
    options.verify_saved_hash = verify_hash ? 1U : 0U;
    lu_error error;
    lu_error_clear(&error);
    package = lu_package_open_file(path.c_str(), &options, &error);
    if (package == nullptr) {
        print_error(error);
        return false;
    }
    return true;
}

bool print_diagnostics(lu_package* package, bool json, std::ostream& out) {
    const uint32_t count = lu_package_diagnostic_count(package);
    if (!json) {
        for (uint32_t index = 0; index < count; ++index) {
            lu_severity severity = LU_SEVERITY_INFO;
            lu_string message;
            message.data = nullptr;
            message.length = 0;
            lu_error error;
            const lu_status status =
                lu_package_get_diagnostic(package, index, &severity, &message, &error);
            if (status != LU_OK) {
                print_error(error);
                return false;
            }
            const char* label = "info";
            if (severity == LU_SEVERITY_WARNING) {
                label = "warning";
            } else if (severity == LU_SEVERITY_ERROR) {
                label = "error";
            }
            out << label << ": ";
            if (message.length > 0 && message.data != nullptr) {
                out.write(message.data, static_cast<std::streamsize>(message.length));
            }
            out << "\n";
            lu_string_release(&message);
        }
    }
    return true;
}

int finish_usage_error(const std::string& message) {
    std::cerr << message << "\n\n";
    print_usage(std::cerr);
    return kExitUsageError;
}

int cmd_info(const std::string& path, bool json, bool verify_hash) {
    lu_package* package = nullptr;
    if (!open_package(path, verify_hash, package)) {
        return kExitFailure;
    }
    lu_package_info info;
    lu_error error;
    const lu_status status = lu_package_get_info(package, &info, &error);
    if (status != LU_OK) {
        print_error(error);
        lu_package_release(package);
        return kExitFailure;
    }
    if (json) {
        std::cout << "{\n"
                  << "  \"legacy_file_version\": " << info.legacy_file_version << ",\n"
                  << "  \"legacy_ue3_version\": " << info.legacy_ue3_version << ",\n"
                  << "  \"file_version_ue4\": " << info.file_version_ue4 << ",\n"
                  << "  \"file_version_ue5\": " << info.file_version_ue5 << ",\n"
                  << "  \"file_version_licensee\": " << info.file_version_licensee << ",\n"
                  << "  \"package_flags\": " << info.package_flags << ",\n"
                  << "  \"effective_package_flags\": " << info.effective_package_flags << ",\n"
                  << "  \"custom_version_count\": " << info.custom_version_count << ",\n"
                  << "  \"name_count\": " << info.name_count << ",\n"
                  << "  \"import_count\": " << info.import_count << ",\n"
                  << "  \"export_count\": " << info.export_count << ",\n"
                  << "  \"total_header_size\": " << info.total_header_size << ",\n"
                  << "  \"bulk_data_start_offset\": " << info.bulk_data_start_offset << ",\n"
                  << "  \"payload_toc_offset\": " << info.payload_toc_offset << ",\n"
                  << "  \"data_resource_offset\": " << info.data_resource_offset << ",\n"
                  << "  \"has_trailer\": " << (info.has_trailer != 0U ? "true" : "false") << ",\n"
                  << "  \"byte_swapped\": " << (info.byte_swapped != 0U ? "true" : "false") << ",\n"
                  << "  \"has_saved_hash\": " << (info.has_saved_hash != 0U ? "true" : "false")
                  << ",\n"
                  << "  \"saved_hash_verified\": "
                  << (info.saved_hash_verified != 0U ? "true" : "false") << ",\n"
                  << "  \"diagnostic_count\": " << info.diagnostic_count << "\n"
                  << "}\n";
    } else {
        std::cout << "LegacyFileVersion: " << info.legacy_file_version << "\n"
                  << "LegacyUE3Version: " << info.legacy_ue3_version << "\n"
                  << "FileVersionUE4: " << info.file_version_ue4 << "\n"
                  << "FileVersionUE5: " << info.file_version_ue5 << "\n"
                  << "FileVersionLicenseeUE: " << info.file_version_licensee << "\n"
                  << "PackageFlags: 0x" << std::hex << info.package_flags << std::dec << "\n"
                  << "EffectivePackageFlags: 0x" << std::hex << info.effective_package_flags
                  << std::dec << "\n"
                  << "CustomVersions: " << info.custom_version_count << "\n"
                  << "Names: " << info.name_count << "\n"
                  << "Imports: " << info.import_count << "\n"
                  << "Exports: " << info.export_count << "\n"
                  << "TotalHeaderSize: " << info.total_header_size << "\n"
                  << "BulkDataStartOffset: " << info.bulk_data_start_offset << "\n"
                  << "PayloadTocOffset: " << info.payload_toc_offset << "\n"
                  << "DataResourceOffset: " << info.data_resource_offset << "\n"
                  << "HasTrailer: " << (info.has_trailer != 0U ? "yes" : "no") << "\n"
                  << "ByteSwapped: " << (info.byte_swapped != 0U ? "yes" : "no") << "\n"
                  << "HasSavedHash: " << (info.has_saved_hash != 0U ? "yes" : "no") << "\n"
                  << "SavedHashVerified: " << (info.saved_hash_verified != 0U ? "yes" : "no")
                  << "\n"
                  << "Diagnostics: " << info.diagnostic_count << "\n";
    }
    lu_package_release(package);
    return kExitSuccess;
}

int cmd_names(const std::string& path, bool json, bool verify_hash) {
    lu_package* package = nullptr;
    if (!open_package(path, verify_hash, package)) {
        return kExitFailure;
    }
    const uint32_t count = lu_package_name_count(package);
    if (json) {
        std::cout << "[";
    }
    for (uint32_t index = 0; index < count; ++index) {
        lu_string string;
        string.data = nullptr;
        string.length = 0;
        lu_error error;
        const lu_status status = lu_package_get_name(package, index, &string, &error);
        if (status != LU_OK) {
            print_error(error);
            lu_package_release(package);
            return kExitFailure;
        }
        const std::string text(string.data == nullptr ? "" : string.data, string.length);
        lu_string_release(&string);
        if (json) {
            if (index > 0) {
                std::cout << ",";
            }
            std::cout << "{\"index\":" << index << ",\"name\":\"" << json_escape(text) << "\"}";
        } else {
            std::cout << index << ": " << text << "\n";
        }
    }
    if (json) {
        std::cout << "]\n";
    }
    lu_package_release(package);
    return kExitSuccess;
}

int cmd_imports(const std::string& path, bool json, bool verify_hash) {
    lu_package* package = nullptr;
    if (!open_package(path, verify_hash, package)) {
        return kExitFailure;
    }
    const uint32_t count = lu_package_import_count(package);
    if (json) {
        std::cout << "[";
    }
    for (uint32_t index = 0; index < count; ++index) {
        lu_import_info info;
        lu_error error;
        const lu_status status = lu_package_get_import(package, index, &info, &error);
        if (status != LU_OK) {
            print_error(error);
            lu_package_release(package);
            return kExitFailure;
        }
        std::string class_package;
        std::string class_name;
        std::string object_name;
        std::string package_name;
        if (!resolve_name(package, info.class_package, class_package) ||
            !resolve_name(package, info.class_name, class_name) ||
            !resolve_name(package, info.object_name, object_name) ||
            (info.has_package_name != 0U &&
             !resolve_name(package, info.package_name, package_name))) {
            lu_package_release(package);
            return kExitFailure;
        }
        if (json) {
            if (index > 0) {
                std::cout << ",";
            }
            std::cout << "{\"index\":" << index << ",\"class_package\":\""
                      << json_escape(class_package) << "\",\"class_name\":\""
                      << json_escape(class_name) << "\",\"outer_index\":" << info.outer_index
                      << ",\"object_name\":\"" << json_escape(object_name)
                      << "\",\"package_name\":\"" << json_escape(package_name)
                      << "\",\"has_package_name\":"
                      << (info.has_package_name != 0U ? "true" : "false")
                      << ",\"import_optional\":"
                      << (info.import_optional != 0U ? "true" : "false") << "}";
        } else {
            std::cout << index << ": " << class_package << "." << class_name << " "
                      << object_name << " outer=" << info.outer_index;
            if (info.has_package_name != 0U) {
                std::cout << " package=" << package_name;
            }
            if (info.import_optional != 0U) {
                std::cout << " optional";
            }
            std::cout << "\n";
        }
    }
    if (json) {
        std::cout << "]\n";
    }
    lu_package_release(package);
    return kExitSuccess;
}

int cmd_exports(const std::string& path, bool json, bool verify_hash) {
    lu_package* package = nullptr;
    if (!open_package(path, verify_hash, package)) {
        return kExitFailure;
    }
    const uint32_t count = lu_package_export_count(package);
    if (json) {
        std::cout << "[";
    }
    for (uint32_t index = 0; index < count; ++index) {
        lu_export_info info;
        lu_error error;
        const lu_status status = lu_package_get_export(package, index, &info, &error);
        if (status != LU_OK) {
            print_error(error);
            lu_package_release(package);
            return kExitFailure;
        }
        std::string object_name;
        if (!resolve_name(package, info.object_name, object_name)) {
            lu_package_release(package);
            return kExitFailure;
        }
        if (json) {
            if (index > 0) {
                std::cout << ",";
            }
            std::cout << "{\"index\":" << index << ",\"object_name\":\""
                      << json_escape(object_name) << "\",\"class_index\":" << info.class_index
                      << ",\"super_index\":" << info.super_index
                      << ",\"template_index\":" << info.template_index
                      << ",\"outer_index\":" << info.outer_index
                      << ",\"object_flags\":" << info.object_flags
                      << ",\"serial_offset\":" << info.serial_offset
                      << ",\"serial_size\":" << info.serial_size
                      << ",\"script_start\":" << info.script_serialization_start_offset
                      << ",\"script_end\":" << info.script_serialization_end_offset << "}";
        } else {
            std::cout << index << ": " << object_name << " class=" << info.class_index
                      << " super=" << info.super_index << " template=" << info.template_index
                      << " outer=" << info.outer_index << " flags=0x" << std::hex
                      << info.object_flags << std::dec << " offset=" << info.serial_offset
                      << " size=" << info.serial_size << " script=[" 
                      << info.script_serialization_start_offset << ","
                      << info.script_serialization_end_offset << ")\n";
        }
    }
    if (json) {
        std::cout << "]\n";
    }
    lu_package_release(package);
    return kExitSuccess;
}

int cmd_dependencies(const std::string& path, bool json, bool verify_hash) {
    lu_package* package = nullptr;
    if (!open_package(path, verify_hash, package)) {
        return kExitFailure;
    }
    const uint32_t export_count = lu_package_depends_export_count(package);
    if (json) {
        std::cout << "{\"exports\":[";
    }
    for (uint32_t export_index = 0; export_index < export_count; ++export_index) {
        lu_error error;
        const uint32_t count = lu_package_depends_count(package, export_index, &error);
        if (error.code != LU_OK) {
            print_error(error);
            lu_package_release(package);
            return kExitFailure;
        }
        if (json) {
            if (export_index > 0) {
                std::cout << ",";
            }
            std::cout << "{\"export\":" << export_index << ",\"depends\":[";
        } else {
            std::cout << "export " << export_index << ": ";
        }
        for (uint32_t dep_index = 0; dep_index < count; ++dep_index) {
            int32_t dependency = 0;
            const lu_status status = lu_package_get_depends(
                package, export_index, dep_index, &dependency, &error);
            if (status != LU_OK) {
                print_error(error);
                lu_package_release(package);
                return kExitFailure;
            }
            if (json) {
                if (dep_index > 0) {
                    std::cout << ",";
                }
                std::cout << dependency;
            } else {
                if (dep_index > 0) {
                    std::cout << ", ";
                }
                std::cout << dependency;
            }
        }
        if (json) {
            std::cout << "]}";
        } else {
            std::cout << "\n";
        }
    }
    if (json) {
        std::cout << "],\"soft_package_references\":[";
    }
    const uint32_t soft_ref_count = lu_package_soft_package_reference_count(package);
    for (uint32_t index = 0; index < soft_ref_count; ++index) {
        lu_name_ref reference;
        lu_error error;
        const lu_status status =
            lu_package_get_soft_package_reference(package, index, &reference, &error);
        if (status != LU_OK) {
            print_error(error);
            lu_package_release(package);
            return kExitFailure;
        }
        std::string name;
        if (!resolve_name(package, reference, name)) {
            lu_package_release(package);
            return kExitFailure;
        }
        if (json) {
            if (index > 0) {
                std::cout << ",";
            }
            std::cout << "\"" << json_escape(name) << "\"";
        } else {
            std::cout << "soft package reference " << index << ": " << name << "\n";
        }
    }
    if (json) {
        std::cout << "],\"soft_object_paths\":[";
    }
    const uint32_t path_count = lu_package_soft_object_path_count(package);
    for (uint32_t index = 0; index < path_count; ++index) {
        lu_string value;
        value.data = nullptr;
        value.length = 0;
        lu_error error;
        const lu_status status =
            lu_package_get_soft_object_path(package, index, &value, &error);
        if (status != LU_OK) {
            print_error(error);
            lu_package_release(package);
            return kExitFailure;
        }
        const std::string text(value.data == nullptr ? "" : value.data, value.length);
        lu_string_release(&value);
        if (json) {
            if (index > 0) {
                std::cout << ",";
            }
            std::cout << "\"" << json_escape(text) << "\"";
        } else {
            std::cout << "soft object path " << index << ": " << text << "\n";
        }
    }
    if (json) {
        std::cout << "]}\n";
    }
    lu_package_release(package);
    return kExitSuccess;
}

int cmd_validate(const std::string& path, bool json, bool verify_hash) {
    lu_package* package = nullptr;
    if (!open_package(path, verify_hash, package)) {
        return kExitFailure;
    }
    lu_error error;
    const lu_status validation = lu_package_validate(package, verify_hash ? 1U : 0U, &error);
    if (json) {
        std::cout << "{\"status\":\"" << (validation == LU_OK ? "ok" : "error")
                  << "\",\"verify_hash\":"
                  << (verify_hash ? "true" : "false") << ",\"diagnostics\":[";
    }
    const uint32_t diagnostic_count = lu_package_diagnostic_count(package);
    bool diagnostics_ok = true;
    for (uint32_t index = 0; index < diagnostic_count; ++index) {
        lu_severity severity = LU_SEVERITY_INFO;
        lu_string message;
        message.data = nullptr;
        message.length = 0;
        lu_error diag_error;
        const lu_status status =
            lu_package_get_diagnostic(package, index, &severity, &message, &diag_error);
        if (status != LU_OK) {
            print_error(diag_error);
            diagnostics_ok = false;
            break;
        }
        const std::string text(message.data == nullptr ? "" : message.data, message.length);
        lu_string_release(&message);
        const char* label = severity == LU_SEVERITY_WARNING
                                ? "warning"
                                : (severity == LU_SEVERITY_ERROR ? "error" : "info");
        if (json) {
            if (index > 0) {
                std::cout << ",";
            }
            std::cout << "{\"severity\":\"" << label << "\",\"message\":\""
                      << json_escape(text) << "\"}";
        } else {
            std::cout << label << ": " << text << "\n";
        }
    }
    if (json) {
        std::cout << "]";
        if (validation != LU_OK && error.message[0] != '\0') {
            std::cout << ",\"error\":\"" << json_escape(error.message) << "\"";
        }
        std::cout << "}\n";
    } else if (validation == LU_OK) {
        std::cout << "validation: ok\n";
    } else {
        print_error(error);
    }
    lu_package_release(package);
    if (!diagnostics_ok) {
        return kExitFailure;
    }
    return validation == LU_OK ? 0 : 1;
}

bool same_path(const std::filesystem::path& left, const std::filesystem::path& right) {
    std::error_code left_error;
    std::error_code right_error;
    const std::filesystem::path canonical_left = std::filesystem::weakly_canonical(left, left_error);
    const std::filesystem::path canonical_right =
        std::filesystem::weakly_canonical(right, right_error);
    if (!left_error && !right_error) {
        return canonical_left == canonical_right;
    }
    return std::filesystem::absolute(left, left_error) ==
           std::filesystem::absolute(right, right_error);
}

bool read_file_bytes(const std::filesystem::path& path, std::vector<std::uint8_t>& out) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    out.clear();
    char buffer[kFileReadBufferSize];
    while (stream) {
        stream.read(buffer, sizeof(buffer));
        const std::streamsize count = stream.gcount();
        if (count > 0) {
            out.insert(out.end(), reinterpret_cast<const std::uint8_t*>(buffer),
                       reinterpret_cast<const std::uint8_t*>(buffer) + count);
        }
    }
    return stream.eof();
}

int cmd_roundtrip(const std::string& input, const std::string& output, bool json, bool verify_hash,
                  bool require_identical) {
    if (same_path(std::filesystem::path(input), std::filesystem::path(output))) {
        return finish_usage_error("Input and output paths must not alias");
    }
    lu_package* package = nullptr;
    if (!open_package(input, verify_hash, package)) {
        return kExitFailure;
    }
    lu_write_options write_options;
    lu_write_options_init(&write_options);
    write_options.verify_after_write = 1U;
    write_options.verify_saved_hash = 1U;
    lu_error error;
    const lu_status write_status =
        lu_package_write_file(package, output.c_str(), &write_options, &error);
    if (write_status != LU_OK) {
        print_error(error);
        lu_package_release(package);
        return kExitFailure;
    }
    lu_package_release(package);

    lu_package* reopened = nullptr;
    lu_open_options open_options;
    lu_open_options_init(&open_options);
    open_options.verify_saved_hash = 1U;
    lu_error reopen_error;
    reopened = lu_package_open_file(output.c_str(), &open_options, &reopen_error);
    const bool reopen_ok = reopened != nullptr;
    if (reopen_ok) {
        lu_package_release(reopened);
    } else {
        print_error(reopen_error);
    }

    std::vector<std::uint8_t> input_bytes;
    std::vector<std::uint8_t> output_bytes;
    const bool input_read = read_file_bytes(std::filesystem::path(input), input_bytes);
    const bool output_read = read_file_bytes(std::filesystem::path(output), output_bytes);
    const bool identical = input_read && output_read && input_bytes == output_bytes;

    if (json) {
        std::cout << "{\"read\":true,\"write\":true,\"reopen\":" 
                  << (reopen_ok ? "true" : "false")
                  << ",\"byte_identical\":" << (identical ? "true" : "false")
                  << ",\"verify_hash\":" << (verify_hash ? "true" : "false") << "}\n";
    } else {
        std::cout << "read: ok\n"
                  << "write: ok\n"
                  << "reopen: " << (reopen_ok ? "ok" : "failed") << "\n"
                  << "byte_identical: " << (identical ? "yes" : "no") << "\n";
    }
    if (!reopen_ok) {
        return kExitFailure;
    }
    if (require_identical && !identical) {
        std::cerr << "Round-trip output bytes differ from input bytes\n";
        return kExitNotIdentical;
    }
    return kExitSuccess;
}

int run(int argc, char** argv) {
    std::vector<std::string> positionals;
    bool json = false;
    bool verify_hash = false;
    bool require_identical = false;

    for (int index = 1; index < argc; ++index) {
        const std::string argument(argv[index]);
        if (argument == "-h" || argument == "--help") {
            print_usage(std::cout);
            return kExitSuccess;
        }
        if (argument == "-V" || argument == "--version") {
            std::cout << lu_project_name() << ' ' << lu_version_string() << '\n';
            return kExitSuccess;
        }
        if (argument == "--json" || argument == "-j") {
            json = true;
            continue;
        }
        if (argument == "--verify-hash") {
            verify_hash = true;
            continue;
        }
        if (argument == "--require-identical") {
            require_identical = true;
            continue;
        }
        if (!argument.empty() && argument[0] == '-') {
            std::cerr << "Unknown option: " << argument << "\n\n";
            print_usage(std::cerr);
            return kExitUsageError;
        }
        positionals.push_back(argument);
    }

    if (positionals.empty()) {
        print_usage(std::cout);
        return kExitSuccess;
    }
    const std::string& command = positionals[0];
    if (command == "info") {
        if (positionals.size() != kPathArgumentCount) {
            return finish_usage_error("info requires exactly one package path");
        }
        return cmd_info(positionals[1], json, verify_hash);
    }
    if (command == "names") {
        if (positionals.size() != kPathArgumentCount) {
            return finish_usage_error("names requires exactly one package path");
        }
        return cmd_names(positionals[1], json, verify_hash);
    }
    if (command == "imports") {
        if (positionals.size() != kPathArgumentCount) {
            return finish_usage_error("imports requires exactly one package path");
        }
        return cmd_imports(positionals[1], json, verify_hash);
    }
    if (command == "exports") {
        if (positionals.size() != kPathArgumentCount) {
            return finish_usage_error("exports requires exactly one package path");
        }
        return cmd_exports(positionals[1], json, verify_hash);
    }
    if (command == "dependencies") {
        if (positionals.size() != kPathArgumentCount) {
            return finish_usage_error("dependencies requires exactly one package path");
        }
        return cmd_dependencies(positionals[1], json, verify_hash);
    }
    if (command == "validate") {
        if (positionals.size() != kPathArgumentCount) {
            return finish_usage_error("validate requires exactly one package path");
        }
        return cmd_validate(positionals[1], json, verify_hash);
    }
    if (command == "roundtrip") {
        if (positionals.size() != kRoundtripArgumentCount) {
            return finish_usage_error("roundtrip requires <input> <output>");
        }
        return cmd_roundtrip(positionals[1], positionals[2], json, verify_hash,
                             require_identical);
    }
    std::cerr << "Unknown command: " << command << "\n\n";
    print_usage(std::cerr);
    return kExitUsageError;
}

} // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> utf8_arguments;
    utf8_arguments.reserve(static_cast<std::size_t>(argc));
    for (int index = 0; index < argc; ++index) {
        const int length = WideCharToMultiByte(CP_UTF8, 0, argv[index], -1, nullptr, 0, nullptr,
                                               nullptr);
        if (length <= 0) {
            return kExitUsageError;
        }
        std::string value(static_cast<std::size_t>(length - 1), '\0');
        WideCharToMultiByte(CP_UTF8, 0, argv[index], -1, value.data(), length, nullptr, nullptr);
        utf8_arguments.push_back(std::move(value));
    }
    std::vector<char*> pointers;
    pointers.reserve(utf8_arguments.size());
    for (std::string& argument : utf8_arguments) {
        pointers.push_back(argument.data());
    }
    return run(argc, pointers.data());
}
#else
int main(int argc, char** argv) { return run(argc, argv); }
#endif
