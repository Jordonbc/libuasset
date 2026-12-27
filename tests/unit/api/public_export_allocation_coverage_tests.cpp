// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "support/api/public_export_manifest.h"

namespace {

constexpr const char kApiMarker[] = "UASSET_API";
constexpr std::size_t kApiMarkerLength = sizeof(kApiMarker) - 1U;

int GFailures = 0;
std::vector<std::string> GPendingExports;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

struct ExportDeclaration {
    std::string name;
    std::string return_type;
    std::string file;
};

std::string trim(const std::string& text) {
    std::size_t begin = 0U;
    while (begin < text.size() && (text[begin] == ' ' || text[begin] == '\t' ||
                                   text[begin] == '\r' || text[begin] == '\n')) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin && (text[end - 1U] == ' ' || text[end - 1U] == '\t' ||
                           text[end - 1U] == '\r' || text[end - 1U] == '\n')) {
        --end;
    }
    return text.substr(begin, end - begin);
}

bool is_identifier_char(char character) {
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
           (character >= '0' && character <= '9') || character == '_';
}

std::string strip_comments(const std::string& source) {
    enum class State { Normal, LineComment, BlockComment, StringLiteral, CharLiteral };
    State state = State::Normal;
    std::string output;
    output.reserve(source.size());
    for (std::size_t index = 0U; index < source.size(); ++index) {
        const char current = source[index];
        const char next = index + 1U < source.size() ? source[index + 1U] : '\0';
        if (state == State::Normal) {
            if (current == '/' && next == '/') {
                state = State::LineComment;
                output.push_back(' ');
                ++index;
            } else if (current == '/' && next == '*') {
                state = State::BlockComment;
                output.push_back(' ');
                output.push_back(' ');
                ++index;
            } else if (current == '"') {
                state = State::StringLiteral;
                output.push_back(current);
            } else if (current == '\'') {
                state = State::CharLiteral;
                output.push_back(current);
            } else {
                output.push_back(current);
            }
        } else if (state == State::LineComment) {
            if (current == '\n') {
                state = State::Normal;
                output.push_back('\n');
            }
        } else if (state == State::BlockComment) {
            if (current == '*' && next == '/') {
                state = State::Normal;
                output.push_back(' ');
                output.push_back(' ');
                ++index;
            } else if (current == '\n') {
                output.push_back('\n');
            }
        } else if (state == State::StringLiteral) {
            output.push_back(current);
            if (current == '\\' && next != '\0') {
                output.push_back(next);
                ++index;
            } else if (current == '"') {
                state = State::Normal;
            }
        } else {
            output.push_back(current);
            if (current == '\\' && next != '\0') {
                output.push_back(next);
                ++index;
            } else if (current == '\'') {
                state = State::Normal;
            }
        }
    }
    return output;
}

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t start = 0U;
    while (start <= text.size()) {
        const std::size_t newline = text.find('\n', start);
        if (newline == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, newline - start));
        start = newline + 1U;
    }
    return lines;
}

bool parse_uasset_api_declaration(const std::string& declaration, std::string& return_type,
                                  std::string& function_name) {
    const std::size_t marker = declaration.find(kApiMarker);
    if (marker == std::string::npos) {
        return false;
    }
    const std::string body = declaration.substr(marker + kApiMarkerLength);
    const std::size_t open_paren = body.find('(');
    if (open_paren == std::string::npos) {
        return false;
    }
    const std::string prefix = body.substr(0U, open_paren);
    std::size_t end = prefix.size();
    while (end > 0U && (prefix[end - 1U] == ' ' || prefix[end - 1U] == '\t' ||
                        prefix[end - 1U] == '\r' || prefix[end - 1U] == '\n')) {
        --end;
    }
    std::size_t begin = end;
    while (begin > 0U && is_identifier_char(prefix[begin - 1U])) {
        --begin;
    }
    function_name = prefix.substr(begin, end - begin);
    return_type = trim(prefix.substr(0U, begin));
    return function_name.rfind("uasset_", 0U) == 0U;
}

std::vector<ExportDeclaration> scan_header(const std::filesystem::path& path) {
    std::ifstream input(path);
    CHECK(static_cast<bool>(input));
    if (!input) {
        return {};
    }
    const std::string raw((std::istreambuf_iterator<char>(input)),
                          std::istreambuf_iterator<char>());
    const std::vector<std::string> lines = split_lines(strip_comments(raw));
    std::vector<ExportDeclaration> exports;
    for (std::size_t index = 0U; index < lines.size(); ++index) {
        const std::string trimmed = trim(lines[index]);
        if (trimmed.rfind("#", 0U) == 0U) {
            continue;
        }
        std::size_t marker = std::string::npos;
        std::size_t search = 0U;
        while (search < trimmed.size()) {
            const std::size_t found = trimmed.find(kApiMarker, search);
            if (found == std::string::npos) {
                break;
            }
            const bool left_ok = found == 0U || !is_identifier_char(trimmed[found - 1U]);
            const std::size_t after = found + kApiMarkerLength;
            const bool right_ok = after >= trimmed.size() || !is_identifier_char(trimmed[after]);
            if (left_ok && right_ok) {
                marker = found;
                break;
            }
            search = found + 1U;
        }
        if (marker == std::string::npos) {
            continue;
        }
        std::string declaration = trimmed.substr(marker);
        std::size_t next_line = index + 1U;
        while (declaration.find(';') == std::string::npos && next_line < lines.size()) {
            declaration += " ";
            declaration += trim(lines[next_line]);
            ++next_line;
        }
        std::string return_type;
        std::string function_name;
        if (!parse_uasset_api_declaration(declaration, return_type, function_name)) {
            std::fprintf(stderr, "failed to parse UASSET_API declaration in %s: %s\n",
                         path.filename().string().c_str(), declaration.c_str());
            ++GFailures;
            continue;
        }
        exports.push_back({function_name, return_type, path.filename().string()});
        index = next_line - 1U;
    }
    return exports;
}

bool rule_matches(const public_export_manifest::ExportRule& rule,
                  const ExportDeclaration& declaration) {
    if (rule.return_type != nullptr && declaration.return_type != rule.return_type) {
        return false;
    }
    if (rule.prefix != nullptr && declaration.name.rfind(rule.prefix, 0U) != 0U) {
        return false;
    }
    if (rule.suffix != nullptr) {
        const std::string suffix = rule.suffix;
        if (declaration.name.size() < suffix.size() ||
            declaration.name.compare(declaration.name.size() - suffix.size(), suffix.size(),
                                     suffix) != 0) {
            return false;
        }
    }
    return true;
}

void test_manifest_matches_public_headers() {
    const std::filesystem::path header_dir = LIBUASSET_PUBLIC_HEADER_DIR;
    CHECK(std::filesystem::is_directory(header_dir));
    if (!std::filesystem::is_directory(header_dir)) {
        return;
    }
    std::vector<std::filesystem::path> headers;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::recursive_directory_iterator(header_dir)) {
        if (entry.is_regular_file() && entry.path().extension() == ".h") {
            headers.push_back(entry.path());
        }
    }
    std::sort(headers.begin(), headers.end());
    std::map<std::string, ExportDeclaration> declarations;
    for (const std::filesystem::path& header : headers) {
        for (const ExportDeclaration& declaration : scan_header(header)) {
            CHECK(declarations.find(declaration.name) == declarations.end());
            declarations.emplace(declaration.name, declaration);
        }
    }
    CHECK(!declarations.empty());

    const std::vector<public_export_manifest::ExportClassification> swept_entries =
        public_export_manifest::all_swept_exports();
    std::map<std::string, const public_export_manifest::ExportClassification*> swept;
    for (const public_export_manifest::ExportClassification& entry : swept_entries) {
        const std::string name = entry.name;
        CHECK(swept.find(name) == swept.end());
        swept.emplace(name, &entry);
        if (declarations.find(name) == declarations.end()) {
            std::fprintf(stderr, "stale swept export: %s\n", name.c_str());
            ++GFailures;
        }
    }
    const std::vector<public_export_manifest::ExportClassification> exact_entries =
        public_export_manifest::all_exact_allocation_free_exports();
    std::map<std::string, const public_export_manifest::ExportClassification*> exact_exempt;
    for (const public_export_manifest::ExportClassification& entry : exact_entries) {
        const std::string name = entry.name;
        CHECK(exact_exempt.find(name) == exact_exempt.end());
        CHECK(swept.find(name) == swept.end());
        exact_exempt.emplace(name, &entry);
        if (declarations.find(name) == declarations.end()) {
            std::fprintf(stderr, "stale allocation-free export: %s\n", name.c_str());
            ++GFailures;
        }
    }

    const std::vector<public_export_manifest::ExportRule> rule_entries =
        public_export_manifest::all_allocation_free_rules();
    std::vector<const public_export_manifest::ExportRule*> rules;
    for (const public_export_manifest::ExportRule& rule : rule_entries) {
        CHECK((rule.prefix != nullptr && rule.prefix[0] != '\0') ||
              (rule.suffix != nullptr && rule.suffix[0] != '\0'));
        rules.push_back(&rule);
    }
    std::vector<std::size_t> rule_match_counts(rules.size(), 0U);

    std::size_t swept_count = 0U;
    std::size_t exempt_count = 0U;
    std::vector<std::string> pending;
    for (const std::pair<const std::string, ExportDeclaration>& item : declarations) {
        const ExportDeclaration& declaration = item.second;
        if (swept.find(declaration.name) != swept.end()) {
            ++swept_count;
            continue;
        }
        if (exact_exempt.find(declaration.name) != exact_exempt.end()) {
            ++exempt_count;
            continue;
        }
        std::vector<std::size_t> matching_rules;
        for (std::size_t rule_index = 0U; rule_index < rules.size(); ++rule_index) {
            if (rule_matches(*rules[rule_index], declaration)) {
                matching_rules.push_back(rule_index);
                ++rule_match_counts[rule_index];
            }
        }
        if (matching_rules.size() == 1U) {
            ++exempt_count;
        } else if (matching_rules.size() > 1U) {
            std::fprintf(stderr, "export matches multiple allocation-free rules: %s\n",
                         declaration.name.c_str());
            ++GFailures;
        } else {
            pending.push_back(declaration.name);
            GPendingExports.push_back(declaration.name);
            std::fprintf(stderr, "[PENDING] %s (%s)\n", declaration.name.c_str(),
                         declaration.file.c_str());
        }
    }
    for (std::size_t rule_index = 0U; rule_index < rules.size(); ++rule_index) {
        if (rule_match_counts[rule_index] == 0U) {
            std::fprintf(stderr, "stale allocation-free rule: prefix='%s' suffix='%s'\n",
                         rules[rule_index]->prefix != nullptr ? rules[rule_index]->prefix : "",
                         rules[rule_index]->suffix != nullptr ? rules[rule_index]->suffix : "");
            ++GFailures;
        }
    }
    std::printf("[INFO] public exports: %zu total, %zu swept, %zu allocation-free, %zu pending\n",
                declarations.size(), swept_count, exempt_count, pending.size());
    if (!pending.empty()) {
        std::fprintf(stderr,
                     "%zu public C ABI export(s) are not classified as allocation-swept or "
                     "allocation-free\n",
                     pending.size());
        ++GFailures;
    }
}

} // namespace

int main(int argc, char** argv) {
    test_manifest_matches_public_headers();
    if (!GPendingExports.empty() && argc > 1) {
        const std::string pending_path = std::string(argv[1]) + ".pending-exports.txt";
        std::ofstream output(pending_path);
        for (const std::string& name : GPendingExports) {
            output << name << '\n';
        }
        std::printf("[INFO] pending export manifest written to %s\n", pending_path.c_str());
    }
    if (GFailures == 0) {
        std::printf("[PASS] unit.public_export_allocation_coverage\n");
        return 0;
    }
    std::fprintf(stderr, "%d public export coverage check(s) failed\n", GFailures);
    return 1;
}
