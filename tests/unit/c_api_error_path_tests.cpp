#include <libuasset/libuasset.h>
#include <libuasset/libuasset_audio_assets.h>
#include <libuasset/libuasset_object_graph.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<lu_package, decltype(&lu_package_release)>;

void set_stale_error(lu_error& error) {
    lu_error_clear(&error);
    error.code = LU_ERROR_IO;
    std::strcpy(error.message, "stale error");
    error.severity = LU_SEVERITY_ERROR;
}

void test_sound_cue_native_error_paths() {
    const std::uint8_t cue[] = {0U, 0U, 0x2AU, 0U, 0U, 0U};
    lu_sound_cue_native_info info{};
    size_t consumed = 0U;
    lu_error error{};

    set_stale_error(error);
    CHECK(lu_sound_cue_native_decode(0U, cue, sizeof(cue), 1U, &info, &consumed, &error) ==
          LU_OK);
    CHECK(info.has_strip_and_graph == 1U && info.sound_cue_graph_ref == 42);
    CHECK(consumed == sizeof(cue) && info.opaque_tail_offset == sizeof(cue) &&
          info.opaque_tail_size == 0U);
    CHECK(error.code == LU_OK && error.message[0] == '\0');

    set_stale_error(error);
    CHECK(lu_sound_cue_native_decode(0U, cue, sizeof(cue), 1U, nullptr, &consumed, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT && error.message[0] != '\0');

    set_stale_error(error);
    CHECK(lu_sound_cue_native_decode(0U, cue, sizeof(cue) - 1U, 1U, &info, &consumed, &error) ==
          LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.code == LU_ERROR_MALFORMED_STRUCTURE && error.message[0] != '\0');

    CHECK(lu_sound_cue_native_decode(0U, cue, sizeof(cue), 1U, &info, &consumed, nullptr) ==
          LU_OK);
}

void test_object_graph_outer_chain_error_paths() {
    PackageOwner package(lu_package_create(nullptr), lu_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::uint32_t index = 0U;
    CHECK(lu_package_add_name(package.get(), "Asset", &index, nullptr) == LU_OK);
    lu_import_info import{};
    import.class_package.index = 0;
    import.class_name.index = 0;
    import.object_name.index = 1;
    import.outer_index = 0;
    CHECK(lu_package_add_import(package.get(), &import, &index, nullptr) == LU_OK);

    lu_object_graph* graph = nullptr;
    CHECK(lu_package_build_object_graph(package.get(), &graph, nullptr) == LU_OK &&
          graph != nullptr);
    if (graph == nullptr) {
        return;
    }

    lu_error error{};
    std::uint32_t count = 0U;
    set_stale_error(error);
    CHECK(lu_object_graph_get_outer_chain(graph, -1, nullptr, 0U, &count, &error) == LU_OK);
    CHECK(count == 1U && error.code == LU_OK && error.message[0] == '\0');

    std::int32_t chain[1] = {0};
    set_stale_error(error);
    CHECK(lu_object_graph_get_outer_chain(graph, -1, chain, 1U, &count, &error) == LU_OK);
    CHECK(count == 1U && chain[0] == -1 && error.code == LU_OK && error.message[0] == '\0');

    set_stale_error(error);
    CHECK(lu_object_graph_get_outer_chain(graph, -1, chain, 1U, nullptr, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT && error.message[0] != '\0');

    set_stale_error(error);
    CHECK(lu_object_graph_get_outer_chain(nullptr, -1, nullptr, 0U, &count, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT && error.message[0] != '\0');

    lu_object_graph_release(graph);
}

} // namespace

int main() {
    test_sound_cue_native_error_paths();
    test_object_graph_outer_chain_error_paths();
    if (GFailures != 0) {
        return 1;
    }
    return 0;
}
