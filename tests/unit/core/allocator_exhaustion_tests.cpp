// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/stream.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/tagged_edit.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "support/allocation/allocation_failure_support.h"
#include "support/package/golden_packages.h"
#include "support/package/metadata_fixture.h"
#include "support/property/tagged_reconstruction_fixture.h"

using namespace allocation_test;

namespace {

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
    uasset_read_callbacks callbacks{sizeof(callbacks), &reader, memory_reader_read};
    uasset_package* live_package = nullptr;
    uasset_error live_error{};
    SweepResult last{};
    sweep_allocation_failures("open_stream", [&](long failure_index) {
        reader.position = 0U;
        live_package = nullptr;
        std::memset(&live_error, 0x5A, sizeof(live_error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            live_package = uasset_package_open_stream(&callbacks, nullptr, &live_error);
            return live_package != nullptr ? UASSET_OK : live_error.code;
        });
        if (result.status == UASSET_OK) {
            CHECK(live_package != nullptr);
            uasset_package_release(live_package);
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
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const long baseline = live_allocations();
    sweep_allocation_failures("decode_metadata_object", [&](long failure_index) {
        uasset_string path{};
        std::uint32_t tag_count = 0U;
        uasset_error local_error{};
        std::memset(&local_error, 0x5A, sizeof(local_error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_package_get_metadata_object(package, 0U, &path, &tag_count, &local_error);
        });
        if (result.status == UASSET_OK) {
            CHECK(path.data != nullptr);
        } else if (!result.escaped_exception) {
            check_structured_internal(local_error);
        }
        uasset_string_release(&path);
        CHECK(live_allocations() == baseline);
        return result;
    });
    uasset_package_release(package);
}

void test_tagged_decode_allocation_failures() {
    const recon_bytes value = re_nested_value("abc", 0);
    const recon_bytes body = re_export(&value, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    uasset_error error{};
    uasset_package* created = uasset_package_create(&error);
    CHECK(created != nullptr);
    if (created == nullptr) {
        return;
    }
    CHECK(re_add_exports(created, &body, nullptr, 0U) == UASSET_OK);
    std::uint8_t* raw = nullptr;
    std::size_t raw_size = 0U;
    CHECK(uasset_package_write_memory(created, nullptr, &raw, &raw_size, &error) == UASSET_OK);
    uasset_package_release(created);
    if (raw == nullptr || raw_size == 0U) {
        uasset_buffer_release(raw);
        return;
    }
    uasset_package* package = uasset_package_open_memory(raw, raw_size, nullptr, &error);
    uasset_buffer_release(raw);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const long baseline = live_allocations();
    sweep_allocation_failures("decode_tagged_properties", [&](long failure_index) {
        uasset_object_property_frame frame{};
        uasset_tagged_property_list* list = nullptr;
        uasset_error local_error{};
        std::memset(&local_error, 0x5A, sizeof(local_error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_package_read_export_properties(package, 0U, &frame, &list, &local_error);
        });
        if (result.status == UASSET_OK) {
            CHECK(list != nullptr);
        } else if (!result.escaped_exception) {
            check_structured_internal(local_error);
        }
        uasset_tagged_property_list_release(list);
        CHECK(live_allocations() == baseline);
        return result;
    });
    uasset_package_release(package);
}

void test_write_stream_allocation_failures(const std::vector<std::uint8_t>& bytes) {
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::vector<std::uint8_t> output(bytes.size() + 1024U);
    const long baseline = live_allocations();
    sweep_allocation_failures("write_stream", [&](long failure_index) {
        MemoryWriter writer{output.data(), output.size(), 0U, 0U};
        uasset_write_callbacks callbacks{sizeof(callbacks), &writer, memory_writer_write};
        uasset_write_options options{};
        uasset_write_options_init(&options);
        uasset_error local_error{};
        std::memset(&local_error, 0x5A, sizeof(local_error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_package_write_stream(package, &callbacks, &options, &local_error);
        });
        if (result.status == UASSET_OK) {
            CHECK(writer.calls == 1U && writer.size > 0U);
        } else if (!result.escaped_exception) {
            check_structured_internal(local_error);
        }
        CHECK(live_allocations() == baseline);
        return result;
    });
    uasset_package_release(package);
}

void test_mutation_allocation_failures() {
    const recon_bytes original = re_nested_value("abc", 0);
    const recon_bytes replacement = re_nested_value("xyz", 0);
    const recon_bytes body = re_export(&original, 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
    const long baseline = live_allocations();
    sweep_allocation_failures("mutate_tagged_value", [&](long failure_index) {
        uasset_error error{};
        uasset_package* package = uasset_package_create(&error);
        CHECK(package != nullptr);
        if (package == nullptr) {
            return SweepResult{};
        }
        CHECK(re_add_exports(package, &body, nullptr, 0U) == UASSET_OK);
        uasset_tagged_value_edit* edit = nullptr;
        CHECK(uasset_package_prepare_tagged_value_edit(package, 0U, 0U, &edit, &error) ==
              UASSET_OK);
        CHECK(edit != nullptr);
        uasset_error local_error{};
        std::memset(&local_error, 0x5A, sizeof(local_error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_package_apply_tagged_value_edit(package, edit, replacement.data,
                                                          replacement.size, &local_error);
        });
        if (result.status != UASSET_OK && !result.escaped_exception) {
            check_structured_internal(local_error);
        }
        uasset_tagged_value_edit_release(edit);
        uasset_package_release(package);
        CHECK(live_allocations() == baseline);
        return result;
    });
}
void test_package_open_allocation_failures(const std::vector<std::uint8_t>& bytes,
                                           const char* input_path) {
    std::ofstream input(input_path, std::ios::binary | std::ios::trunc);
    input.write(reinterpret_cast<const char*>(bytes.data()),
                static_cast<std::streamsize>(bytes.size()));
    CHECK(static_cast<bool>(input));
    input.close();
    const long baseline = live_allocations();
    sweep_package_pointer("uasset_package_open_memory", baseline, [&](uasset_error* error) {
        return uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, error);
    });
    sweep_package_pointer("uasset_package_create", baseline,
                          [&](uasset_error* error) { return uasset_package_create(error); });
    sweep_package_pointer("uasset_package_open_file", baseline, [&](uasset_error* error) {
        return uasset_package_open_file(input_path, nullptr, error);
    });
    std::remove(input_path);
}
void test_string_getter_allocation_failures(const std::vector<std::uint8_t>& metadata) {
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(metadata.data(), metadata.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    sweep_string_getter("uasset_package_get_name", package,
                        [](uasset_package* p, uasset_string* out, uasset_error* e) {
                            return uasset_package_get_name(p, 1U, out, e);
                        });
    sweep_string_getter("uasset_package_resolve_name", package,
                        [](uasset_package* p, uasset_string* out, uasset_error* e) {
                            return uasset_package_resolve_name(p, uasset_name_ref{1U, 0U}, out, e);
                        });
    sweep_string_getter("uasset_package_resolve_reference", package,
                        [](uasset_package* p, uasset_string* out, uasset_error* e) {
                            return uasset_package_resolve_reference(p, -2, out, e);
                        });
    if (uasset_package_soft_object_path_count(package) > 0U) {
        sweep_string_getter("uasset_package_get_soft_object_path", package,
                            [](uasset_package* p, uasset_string* out, uasset_error* e) {
                                return uasset_package_get_soft_object_path(p, 0U, out, e);
                            });
    }
    uasset_package_release(package);
}
void test_write_memory_allocation_failures(const std::vector<std::uint8_t>& bytes) {
    const long baseline = live_allocations();
    sweep_allocation_failures("uasset_package_write_memory", [&](long failure_index) {
        uasset_error setup_error{};
        uasset_package* package =
            uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &setup_error);
        CHECK(package != nullptr);
        if (package == nullptr) {
            return SweepResult{};
        }
        std::uint8_t sentinel_byte = 0U;
        std::uint8_t* output = &sentinel_byte;
        std::size_t output_size = 999U;
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_package_write_memory(package, nullptr, &output, &output_size, &error);
        });
        if (result.status == UASSET_OK) {
            CHECK(output != &sentinel_byte && output_size > 0U);
            uasset_buffer_release(output);
        } else if (!result.escaped_exception) {
            CHECK(output == &sentinel_byte && output_size == 999U);
            check_structured_internal(error);
        }
        uasset_package_release(package);
        CHECK(live_allocations() == baseline);
        return result;
    });
}
void test_write_file_allocation_failures(const std::vector<std::uint8_t>& bytes,
                                         const char* output_path) {
    const long baseline = live_allocations();
    sweep_allocation_failures("uasset_package_write_file", [&](long failure_index) {
        std::remove(output_path);
        uasset_error setup_error{};
        uasset_package* package =
            uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &setup_error);
        CHECK(package != nullptr);
        if (package == nullptr) {
            return SweepResult{};
        }
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_package_write_file(package, output_path, nullptr, &error);
        });
        if (result.status != UASSET_OK && !result.escaped_exception) {
            check_structured_internal(error);
        }
        uasset_package_release(package);
        CHECK(live_allocations() == baseline);
        return result;
    });
    std::remove(output_path);
}
void test_mutation_export_allocation_failures(const std::vector<std::uint8_t>& bytes) {
    const long baseline = live_allocations();
    uasset_import_info import{};
    import.class_package.index = 0;
    import.class_name.index = 0;
    import.object_name.index = 0;
    uasset_export_info export_info{};
    export_info.object_name.index = 0;
    const std::uint8_t payload[] = {0x10U, 0x20U, 0x30U, 0x40U};
    const char* long_name = "/Game/AllocatorContainmentLongNameForcedAllocation";
    auto created_sweep = [&](const char* label, auto operation, auto verify) {
        sweep_allocation_failures(label, [&](long failure_index) {
            uasset_error setup_error{};
            uasset_package* package = uasset_package_create(&setup_error);
            CHECK(package != nullptr);
            if (package == nullptr) {
                return SweepResult{};
            }
            uasset_error error{};
            std::memset(&error, 0x5A, sizeof(error));
            SweepResult result = injected_call(
                failure_index, [&]() -> uasset_status { return operation(package, &error); });
            if (!result.escaped_exception) {
                verify(package, result.status);
                if (result.status != UASSET_OK) {
                    check_structured_internal(error);
                }
            }
            uasset_package_release(package);
            CHECK(live_allocations() == baseline);
            return result;
        });
    };
    uint32_t index = 0U;
    uint32_t before = 0U;
    created_sweep(
        "uasset_package_add_name",
        [&](uasset_package* p, uasset_error* e) {
            before = uasset_package_name_count(p);
            index = 777U;
            return uasset_package_add_name(p, long_name, &index, e);
        },
        [&](uasset_package* p, uasset_status status) {
            if (status == UASSET_OK) {
                CHECK(index == before);
            } else {
                CHECK(index == 777U && uasset_package_name_count(p) == before);
            }
        });
    created_sweep(
        "uasset_package_add_import",
        [&](uasset_package* p, uasset_error* e) {
            before = uasset_package_import_count(p);
            index = 777U;
            uint32_t name_index = 0U;
            const uasset_status status = uasset_package_add_name(p, "Asset", &name_index, e);
            if (status != UASSET_OK) {
                return status;
            }
            return uasset_package_add_import(p, &import, &index, e);
        },
        [&](uasset_package* p, uasset_status status) {
            if (status == UASSET_OK) {
                CHECK(index == before);
            } else {
                CHECK(index == 777U && uasset_package_import_count(p) == before);
            }
        });
    created_sweep(
        "uasset_package_add_export",
        [&](uasset_package* p, uasset_error* e) {
            before = uasset_package_export_count(p);
            index = 777U;
            uint32_t name_index = 0U;
            const uasset_status status = uasset_package_add_name(p, "Asset", &name_index, e);
            if (status != UASSET_OK) {
                return status;
            }
            return uasset_package_add_export(p, &export_info, payload, sizeof(payload), &index, e);
        },
        [&](uasset_package* p, uasset_status status) {
            if (status == UASSET_OK) {
                CHECK(index == before);
            } else {
                CHECK(index == 777U && uasset_package_export_count(p) == before);
            }
        });
    created_sweep(
        "uasset_package_validate",
        [&](uasset_package* p, uasset_error* e) { return uasset_package_validate(p, 0U, e); },
        [](uasset_package*, uasset_status) {});
    created_sweep(
        "uasset_package_set_package_flags",
        [&](uasset_package* p, uasset_error* e) {
            return uasset_package_set_package_flags(p, 0U, e);
        },
        [](uasset_package*, uasset_status) {});

    sweep_allocation_failures("uasset_package_set_export_payload", [&](long failure_index) {
        uasset_error setup_error{};
        uasset_package* package =
            uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &setup_error);
        CHECK(package != nullptr);
        if (package == nullptr) {
            return SweepResult{};
        }
        uasset_export_info before_export{};
        CHECK(uasset_package_get_export(package, 0U, &before_export, nullptr) == UASSET_OK);
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        SweepResult result = injected_call(failure_index, [&]() -> uasset_status {
            return uasset_package_set_export_payload(package, 0U, payload, sizeof(payload), 0, 0,
                                                     &error);
        });
        if (result.status != UASSET_OK && !result.escaped_exception) {
            uasset_export_info after_export{};
            CHECK(uasset_package_get_export(package, 0U, &after_export, nullptr) == UASSET_OK);
            CHECK(after_export.serial_size == before_export.serial_size);
            check_structured_internal(error);
        }
        uasset_package_release(package);
        CHECK(live_allocations() == baseline);
        return result;
    });
}

void warm_up_allocations() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    if (package != nullptr) {
        uasset_string name{};
        uasset_package_get_name(package, 0U, &name, &error);
        uasset_string_release(&name);
        uasset_package_release(package);
    }
}

} // namespace

int main(int argc, char** argv) {
    const char* output_path = argc > 1 ? argv[1] : "allocator_exhaustion_tests.out";
    std::string input_path = std::string(output_path) + ".input";
    warm_up_allocations();
    const std::vector<std::uint8_t> f1 = test_fixtures::build_f1_package();
    const std::vector<std::uint8_t> metadata = test_fixtures::build_metadata_rich_package();
    test_open_stream_allocation_failures(f1);
    test_decode_allocation_failures(metadata);
    test_tagged_decode_allocation_failures();
    test_write_stream_allocation_failures(f1);
    test_mutation_allocation_failures();
    test_package_open_allocation_failures(f1, input_path.c_str());
    test_string_getter_allocation_failures(metadata);
    test_write_memory_allocation_failures(f1);
    test_write_file_allocation_failures(f1, output_path);
    test_mutation_export_allocation_failures(f1);
    return GFailures == 0 ? 0 : 1;
}
