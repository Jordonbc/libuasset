// SPDX-License-Identifier: MPL-2.0

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <type_traits>
#include <vector>

#include "world/world_partition_actor_descriptor.h"
#include "world/world_partition_descriptor.h"
#include "world/world_partition_validation.h"
#include "world/world_partition_versions.h"

static_assert(std::is_standard_layout_v<libuasset::WorldPartitionVersions>);
static_assert(std::is_trivially_copyable_v<libuasset::WorldPartitionVersions>,
              "private gate record must stay a plain value record");
static_assert(
    std::is_same_v<decltype(libuasset::WorldPartitionVersions::fortnite_main), std::int32_t>,
    "private gate record must keep the public ABI value type");
static_assert(std::is_same_v<decltype(libuasset::WorldPartitionVersions::has_fortnite_main), bool>,
              "private gate record presence flags are plain booleans");

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

std::string read_text(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    CHECK(static_cast<bool>(input));
    if (!input) {
        return {};
    }
    return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

std::string strip_comments(const std::string& source) {
    enum class State { Normal, LineComment, BlockComment, StringLiteral, CharLiteral };
    State state = State::Normal;
    std::string output;
    output.reserve(source.size());
    for (std::size_t index = 0U; index < source.size(); ++index) {
        const char current = source[index];
        const char next = index + 1U < source.size() ? source[index + 1U] : '\0';
        switch (state) {
        case State::Normal:
            if (current == '/' && next == '/') {
                state = State::LineComment;
                ++index;
            } else if (current == '/' && next == '*') {
                state = State::BlockComment;
                ++index;
            } else if (current == '"') {
                state = State::StringLiteral;
                output.push_back(' ');
            } else if (current == '\'') {
                state = State::CharLiteral;
                output.push_back(' ');
            } else {
                output.push_back(current);
            }
            break;
        case State::LineComment:
            if (current == '\n') {
                state = State::Normal;
                output.push_back('\n');
            }
            break;
        case State::BlockComment:
            if (current == '*' && next == '/') {
                state = State::Normal;
                ++index;
            }
            break;
        case State::StringLiteral:
            if (current == '\\') {
                ++index;
            } else if (current == '"') {
                state = State::Normal;
            }
            break;
        case State::CharLiteral:
            if (current == '\\') {
                ++index;
            } else if (current == '\'') {
                state = State::Normal;
            }
            break;
        }
    }
    return output;
}

bool contains_identifier(const std::string& text, const std::string& identifier) {
    std::size_t search = 0U;
    while (search < text.size()) {
        const std::size_t found = text.find(identifier, search);
        if (found == std::string::npos) {
            return false;
        }
        const bool left_ok =
            found == 0U ||
            !((text[found - 1U] >= 'a' && text[found - 1U] <= 'z') ||
              (text[found - 1U] >= 'A' && text[found - 1U] <= 'Z') ||
              (text[found - 1U] >= '0' && text[found - 1U] <= '9') || text[found - 1U] == '_');
        const std::size_t after = found + identifier.size();
        const bool right_ok = after >= text.size() ||
                              !((text[after] >= 'a' && text[after] <= 'z') ||
                                (text[after] >= 'A' && text[after] <= 'Z') ||
                                (text[after] >= '0' && text[after] <= '9') || text[after] == '_');
        if (left_ok && right_ok) {
            return true;
        }
        search = found + 1U;
    }
    return false;
}

void test_private_world_hides_public_gate_struct() {
    const std::filesystem::path source_dir = LIBUASSET_SOURCE_DIR;
    const std::filesystem::path world_dir = source_dir / "src" / "world";
    CHECK(std::filesystem::is_directory(world_dir));
    if (!std::filesystem::is_directory(world_dir)) {
        return;
    }
    const std::vector<std::string> gate_files = {
        "world_partition_validation.h",       "world_partition_validation.cpp",
        "world_partition_descriptor.h",       "world_partition_descriptor.cpp",
        "world_partition_actor_descriptor.h", "world_partition_metadata.h",
    };
    for (const std::string& name : gate_files) {
        const std::string text = strip_comments(read_text(world_dir / name));
        if (text.empty()) {
            continue;
        }
        CHECK(!contains_identifier(text, "uasset_world_partition_versions"));
    }
    const std::vector<std::string> descriptor_files = {
        "world_partition_validation.h",       "world_partition_validation.cpp",
        "world_partition_descriptor.h",       "world_partition_descriptor.cpp",
        "world_partition_actor_descriptor.h", "world_partition_actor_descriptor.cpp",
        "world_partition_metadata.h",
    };
    for (const std::string& name : descriptor_files) {
        const std::string text = strip_comments(read_text(world_dir / name));
        if (text.empty()) {
            continue;
        }
        CHECK(!contains_identifier(text, "uasset_wp_actor_descriptor_info"));
    }
    const std::string version_text =
        strip_comments(read_text(world_dir / "world_partition_versions.h"));
    CHECK(!version_text.empty());
    CHECK(contains_identifier(version_text, "WorldPartitionVersions"));
    CHECK(!contains_identifier(version_text, "uasset_"));
}

void test_private_world_helpers_declare_private_record() {
    const std::filesystem::path world_dir =
        std::filesystem::path(LIBUASSET_SOURCE_DIR) / "src" / "world";
    const std::string validation =
        strip_comments(read_text(world_dir / "world_partition_validation.h"));
    const std::string descriptor =
        strip_comments(read_text(world_dir / "world_partition_descriptor.h"));
    const std::string actor =
        strip_comments(read_text(world_dir / "world_partition_actor_descriptor.h"));
    CHECK(validation.find("const WorldPartitionVersions& versions") != std::string::npos);
    CHECK(descriptor.find("const WorldPartitionVersions& versions") != std::string::npos);
    CHECK(actor.find("const WorldPartitionVersions& versions") != std::string::npos);
    const std::string actor_cpp =
        strip_comments(read_text(world_dir / "world_partition_actor_descriptor.cpp"));
    CHECK(actor_cpp.find("from_public_descriptor_info") == std::string::npos);
    const std::string actor_header =
        strip_comments(read_text(world_dir / "world_partition_actor_descriptor.h"));
    CHECK(actor_header.find("libuasset/advanced/") == std::string::npos);
    CHECK(actor_cpp.find("libuasset/advanced/") == std::string::npos);
}

} // namespace

int main() {
    test_private_world_hides_public_gate_struct();
    test_private_world_helpers_declare_private_record();
    return GFailures == 0 ? 0 : 1;
}
