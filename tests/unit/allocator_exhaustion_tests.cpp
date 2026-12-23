#include <libuasset/libuasset.h>
#include <libuasset/libuasset_metadata.h>
#include <libuasset/libuasset_metadata_sections.h>
#include <libuasset/libuasset_object_properties.h>
#include <libuasset/libuasset_stream.h>
#include <libuasset/libuasset_tagged.h>
#include <libuasset/libuasset_tagged_edit.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

#include "support/golden_packages.h"
#include "support/metadata_fixture.h"
#include "support/tagged_reconstruction_fixture.h"

namespace {

constexpr long kFailureDisabled = -1;
constexpr long kMaximumFailurePoints = 100000;
constexpr std::size_t kZeroAllocationSize = 1U;

std::atomic<long> GAllocationAttempts{0};
std::atomic<long> GFailureIndex{kFailureDisabled};
std::atomic<long> GLiveAllocations{0};

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void* allocate_aligned(std::size_t size, std::size_t alignment) {
    const std::size_t requested = size == 0U ? kZeroAllocationSize : size;
#if defined(_WIN32)
    return _aligned_malloc(requested, alignment);
#else
    const std::size_t adjusted = ((requested + alignment - 1U) / alignment) * alignment;
    void* pointer = nullptr;
    if (posix_memalign(&pointer, alignment, adjusted) != 0) {
        return nullptr;
    }
    return pointer;
#endif
}

void release_aligned(void* pointer) {
#if defined(_WIN32)
    _aligned_free(pointer);
#else
    std::free(pointer);
#endif
}

void* allocate_checked(std::size_t size) {
    const long attempt = GAllocationAttempts.fetch_add(1, std::memory_order_relaxed);
    if (GFailureIndex.load(std::memory_order_relaxed) == attempt) {
        throw std::bad_alloc();
    }
    void* pointer = std::malloc(size == 0U ? kZeroAllocationSize : size);
    if (pointer == nullptr) {
        throw std::bad_alloc();
    }
    GLiveAllocations.fetch_add(1, std::memory_order_relaxed);
    return pointer;
}

void release_checked(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    GLiveAllocations.fetch_sub(1, std::memory_order_relaxed);
    std::free(pointer);
}

void* allocate_aligned_checked(std::size_t size, std::size_t alignment) {
    const long attempt = GAllocationAttempts.fetch_add(1, std::memory_order_relaxed);
    if (GFailureIndex.load(std::memory_order_relaxed) == attempt) {
        throw std::bad_alloc();
    }
    void* pointer = allocate_aligned(size, alignment);
    if (pointer == nullptr) {
        throw std::bad_alloc();
    }
    GLiveAllocations.fetch_add(1, std::memory_order_relaxed);
    return pointer;
}

void release_aligned_checked(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    GLiveAllocations.fetch_sub(1, std::memory_order_relaxed);
    release_aligned(pointer);
}

void begin_injection(long failure_index) {
    GAllocationAttempts.store(0, std::memory_order_relaxed);
    GFailureIndex.store(failure_index, std::memory_order_relaxed);
}

void end_injection() {
    GFailureIndex.store(kFailureDisabled, std::memory_order_relaxed);
}

long live_allocations() {
    return GLiveAllocations.load(std::memory_order_relaxed);
}

void check_structured_internal(const lu_error& error) {
    if (error.code != LU_ERROR_INTERNAL) {
        std::fprintf(stderr, "unexpected error code %d category '%s' message '%s'\n",
                     static_cast<int>(error.code), error.category, error.message);
    }
    CHECK(error.code == LU_ERROR_INTERNAL);
    CHECK(error.severity == LU_SEVERITY_ERROR);
    CHECK(error.category[0] != '\0');
    CHECK(error.message[0] != '\0');
    CHECK(error.section[0] != '\0');
    CHECK(error.no_output == 1U);
}

struct SweepResult {
    lu_status status = LU_ERROR_INTERNAL;
    bool escaped_exception = false;
    long allocation_attempts = 0;
};

/** Calls one guarded operation with injection armed and captures any leak across a boundary. */
template <typename Operation>
SweepResult injected_call(long failure_index, Operation operation) {
    SweepResult result{};
    begin_injection(failure_index);
    try {
        result.status = operation();
    } catch (...) {
        result.escaped_exception = true;
    }
    result.allocation_attempts = GAllocationAttempts.load(std::memory_order_relaxed);
    end_injection();
    return result;
}

template <typename Operation>
void sweep_allocation_failures(const char* label, Operation operation) {
    bool saw_success = false;
    long failure_points = 0;
    for (long failure_index = 0; failure_index <= kMaximumFailurePoints; ++failure_index) {
        SweepResult result{};
        try {
            result = operation(failure_index);
        } catch (...) {
            end_injection();
            result.escaped_exception = true;
        }
        end_injection();
        CHECK(!result.escaped_exception);
        if (result.escaped_exception) {
            break;
        }
        const bool failure_injected = result.allocation_attempts > failure_index;
        if (!failure_injected) {
            CHECK(result.status == LU_OK);
            saw_success = result.status == LU_OK;
            break;
        }
        if (result.status == LU_OK) {
            saw_success = true;
            break;
        }
        ++failure_points;
    }
    CHECK(saw_success);
    std::printf("[INFO] allocation sweep %s: %ld failure point(s)\n", label, failure_points);
}

struct MemoryReader {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
    std::size_t position = 0;
    std::size_t chunk = 0;
};

int memory_reader_read(void* user, std::uint8_t* destination, std::size_t capacity,
                       std::size_t* out_read) {
    MemoryReader* reader = static_cast<MemoryReader*>(user);
    if (reader == nullptr || out_read == nullptr) {
        return 1;
    }
    std::size_t limit = capacity < reader->chunk ? capacity : reader->chunk;
    const std::size_t remaining = reader->size - reader->position;
    if (limit > remaining) {
        limit = remaining;
    }
    if (limit != 0U) {
        std::memcpy(destination, reader->data + reader->position, limit);
    }
    reader->position += limit;
    *out_read = limit;
    return 0;
}

struct MemoryWriter {
    std::uint8_t* data = nullptr;
    std::size_t capacity = 0;
    std::size_t size = 0;
    unsigned calls = 0;
};

int memory_writer_write(void* user, const std::uint8_t* data, std::size_t size) {
    MemoryWriter* writer = static_cast<MemoryWriter*>(user);
    if (writer == nullptr || size > writer->capacity) {
        return 1;
    }
    writer->calls++;
    std::memcpy(writer->data, data, size);
    writer->size = size;
    return 0;
}

void test_open_stream_allocation_failures(const std::vector<std::uint8_t>& bytes) {
    const long baseline = live_allocations();
    MemoryReader reader{bytes.data(), bytes.size(), 0U, 7U};
    lu_read_callbacks callbacks{sizeof(callbacks), &reader, memory_reader_read};
    lu_package* live_package = nullptr;
    lu_error live_error{};
    SweepResult last{};
    sweep_allocation_failures("open_stream", [&](long failure_index) {
        reader.position = 0U;
        live_package = nullptr;
        std::memset(&live_error, 0x5A, sizeof(live_error));
        SweepResult result =
            injected_call(failure_index, [&]() -> lu_status {
                live_package = lu_package_open_stream(&callbacks, nullptr, &live_error);
                return live_package != nullptr ? LU_OK : live_error.code;
            });
        if (result.status == LU_OK) {
            CHECK(live_package != nullptr);
            lu_package_release(live_package);
            live_package = nullptr;
        } else if (!result.escaped_exception) {
            CHECK(live_package == nullptr);
            check_structured_internal(live_error);
        }
        CHECK(live_allocations() == baseline);
        last = result;
        return result;
    });
    (void)last;
}

void test_decode_allocation_failures(const std::vector<std::uint8_t>& bytes) {
    lu_error error{};
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const long baseline = live_allocations();
    sweep_allocation_failures("decode_metadata_object", [&](long failure_index) {
        lu_string path{};
        std::uint32_t tag_count = 0U;
        lu_error local_error{};
        std::memset(&local_error, 0x5A, sizeof(local_error));
        SweepResult result =
            injected_call(failure_index, [&]() -> lu_status {
                return lu_package_get_metadata_object(package, 0U, &path, &tag_count,
                                                      &local_error);
            });
        if (result.status == LU_OK) {
            CHECK(path.data != nullptr);
        } else if (!result.escaped_exception) {
            check_structured_internal(local_error);
        }
        lu_string_release(&path);
        CHECK(live_allocations() == baseline);
        return result;
    });
    lu_package_release(package);
}

void test_tagged_decode_allocation_failures() {
    const recon_bytes value = re_nested_value("abc", 0);
    const recon_bytes body = re_export(&value, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    lu_error error{};
    lu_package* created = lu_package_create(&error);
    CHECK(created != nullptr);
    if (created == nullptr) {
        return;
    }
    CHECK(re_add_exports(created, &body, nullptr, 0U) == LU_OK);
    std::uint8_t* raw = nullptr;
    std::size_t raw_size = 0U;
    CHECK(lu_package_write_memory(created, nullptr, &raw, &raw_size, &error) == LU_OK);
    lu_package_release(created);
    if (raw == nullptr || raw_size == 0U) {
        lu_buffer_release(raw);
        return;
    }
    lu_package* package = lu_package_open_memory(raw, raw_size, nullptr, &error);
    lu_buffer_release(raw);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const long baseline = live_allocations();
    sweep_allocation_failures("decode_tagged_properties", [&](long failure_index) {
        lu_object_property_frame frame{};
        lu_tagged_property_list* list = nullptr;
        lu_error local_error{};
        std::memset(&local_error, 0x5A, sizeof(local_error));
        SweepResult result =
            injected_call(failure_index, [&]() -> lu_status {
                return lu_package_read_export_properties(package, 0U, &frame, &list,
                                                         &local_error);
            });
        if (result.status == LU_OK) {
            CHECK(list != nullptr);
        } else if (!result.escaped_exception) {
            check_structured_internal(local_error);
        }
        lu_tagged_property_list_release(list);
        CHECK(live_allocations() == baseline);
        return result;
    });
    lu_package_release(package);
}

void test_write_stream_allocation_failures(const std::vector<std::uint8_t>& bytes) {
    lu_error error{};
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::vector<std::uint8_t> output(bytes.size() + 1024U);
    const long baseline = live_allocations();
    sweep_allocation_failures("write_stream", [&](long failure_index) {
        MemoryWriter writer{output.data(), output.size(), 0U, 0U};
        lu_write_callbacks callbacks{sizeof(callbacks), &writer, memory_writer_write};
        lu_write_options options{};
        lu_write_options_init(&options);
        lu_error local_error{};
        std::memset(&local_error, 0x5A, sizeof(local_error));
        SweepResult result =
            injected_call(failure_index, [&]() -> lu_status {
                return lu_package_write_stream(package, &callbacks, &options, &local_error);
            });
        if (result.status == LU_OK) {
            CHECK(writer.calls == 1U && writer.size > 0U);
        } else if (!result.escaped_exception) {
            check_structured_internal(local_error);
        }
        CHECK(live_allocations() == baseline);
        return result;
    });
    lu_package_release(package);
}

void test_mutation_allocation_failures() {
    const recon_bytes original = re_nested_value("abc", 0);
    const recon_bytes replacement = re_nested_value("xyz", 0);
    const recon_bytes body = re_export(&original, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const long baseline = live_allocations();
    sweep_allocation_failures("mutate_tagged_value", [&](long failure_index) {
        lu_error error{};
        lu_package* package = lu_package_create(&error);
        CHECK(package != nullptr);
        if (package == nullptr) {
            return SweepResult{};
        }
        CHECK(re_add_exports(package, &body, nullptr, 0U) == LU_OK);
        lu_tagged_value_edit* edit = nullptr;
        CHECK(lu_package_prepare_tagged_value_edit(package, 0U, 0U, &edit, &error) == LU_OK);
        CHECK(edit != nullptr);
        lu_error local_error{};
        std::memset(&local_error, 0x5A, sizeof(local_error));
        SweepResult result =
            injected_call(failure_index, [&]() -> lu_status {
                return lu_package_apply_tagged_value_edit(package, edit, replacement.data,
                                                          replacement.size, &local_error);
            });
        if (result.status != LU_OK && !result.escaped_exception) {
            check_structured_internal(local_error);
        }
        lu_tagged_value_edit_release(edit);
        lu_package_release(package);
        CHECK(live_allocations() == baseline);
        return result;
    });
}

void warm_up_allocations() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    lu_error error{};
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    if (package != nullptr) {
        lu_string name{};
        lu_package_get_name(package, 0U, &name, &error);
        lu_string_release(&name);
        lu_package_release(package);
    }
}

} // namespace

void* operator new(std::size_t size) {
    return allocate_checked(size);
}

void* operator new[](std::size_t size) {
    return allocate_checked(size);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return allocate_checked(size);
    } catch (...) {
        return nullptr;
    }
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return allocate_checked(size);
    } catch (...) {
        return nullptr;
    }
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    return allocate_aligned_checked(size, static_cast<std::size_t>(alignment));
}

void* operator new[](std::size_t size, std::align_val_t alignment) {
    return allocate_aligned_checked(size, static_cast<std::size_t>(alignment));
}

void* operator new(std::size_t size, std::align_val_t alignment,
                   const std::nothrow_t&) noexcept {
    try {
        return allocate_aligned_checked(size, static_cast<std::size_t>(alignment));
    } catch (...) {
        return nullptr;
    }
}

void* operator new[](std::size_t size, std::align_val_t alignment,
                     const std::nothrow_t&) noexcept {
    try {
        return allocate_aligned_checked(size, static_cast<std::size_t>(alignment));
    } catch (...) {
        return nullptr;
    }
}

void operator delete(void* pointer) noexcept {
    release_checked(pointer);
}

void operator delete[](void* pointer) noexcept {
    release_checked(pointer);
}

void operator delete(void* pointer, std::size_t) noexcept {
    release_checked(pointer);
}

void operator delete[](void* pointer, std::size_t) noexcept {
    release_checked(pointer);
}

void operator delete(void* pointer, std::align_val_t) noexcept {
    release_aligned_checked(pointer);
}

void operator delete[](void* pointer, std::align_val_t) noexcept {
    release_aligned_checked(pointer);
}

void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    release_aligned_checked(pointer);
}

void operator delete[](void* pointer, std::size_t, std::align_val_t) noexcept {
    release_aligned_checked(pointer);
}

int main() {
    warm_up_allocations();
    const std::vector<std::uint8_t> f1 = test_fixtures::build_f1_package();
    const std::vector<std::uint8_t> metadata = test_fixtures::build_metadata_rich_package();
    test_open_stream_allocation_failures(f1);
    test_decode_allocation_failures(metadata);
    test_tagged_decode_allocation_failures();
    test_write_stream_allocation_failures(f1);
    test_mutation_allocation_failures();
    return GFailures == 0 ? 0 : 1;
}
