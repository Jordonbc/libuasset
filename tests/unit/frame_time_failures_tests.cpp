#include "support/frame_time_stream_fixture.h"

bool expect_frame_time_failure(const FrameTimeOptions& options, bool modern, bool swapped,
                               lu_status expected) {
    std::vector<std::uint8_t> stream;
    append_frame_time_property(stream, modern, swapped, options);
    put_name(stream, N_NONE, swapped);
    Fixture fixture =
        make_fixture(std::move(stream), swapped, modern ? kModernUe5Version : kLegacyUe5Version);
    CHECK(fixture.owner != nullptr);
    lu_frame_time_value value;
    CHECK_REFUSED(fixture, value, expected,
                  lu_package_get_frame_time_property(fixture.owner.get(), &fixture.range, 0U,
                                                     &value, nullptr));
    return true;
}

bool expect_frame_rate_failure(const FrameRateOptions& options, bool modern, bool swapped,
                               lu_status expected) {
    std::vector<std::uint8_t> stream;
    append_frame_rate_property(stream, modern, swapped, options);
    put_name(stream, N_NONE, swapped);
    Fixture fixture =
        make_fixture(std::move(stream), swapped, modern ? kModernUe5Version : kLegacyUe5Version);
    CHECK(fixture.owner != nullptr);
    lu_frame_rate_value value;
    CHECK_REFUSED(fixture, value, expected,
                  lu_package_get_frame_rate_property(fixture.owner.get(), &fixture.range, 0U,
                                                     &value, nullptr));
    return true;
}

bool expect_qualified_failure(const QualifiedOptions& options, bool modern, bool swapped,
                              lu_status expected) {
    std::vector<std::uint8_t> stream;
    append_qualified_property(stream, modern, swapped, options);
    put_name(stream, N_NONE, swapped);
    Fixture fixture =
        make_fixture(std::move(stream), swapped, modern ? kModernUe5Version : kLegacyUe5Version);
    CHECK(fixture.owner != nullptr);
    lu_qualified_frame_time_value value;
    CHECK_REFUSED(fixture, value, expected,
                  lu_package_get_qualified_frame_time_property(fixture.owner.get(),
                                                                &fixture.range, 0U, &value,
                                                                nullptr));
    return true;
}

bool expect_timecode_failure(const TimecodeOptions& options, bool modern, bool swapped,
                             lu_status expected) {
    std::vector<std::uint8_t> stream;
    append_timecode_property(stream, modern, swapped, options);
    put_name(stream, N_NONE, swapped);
    Fixture fixture =
        make_fixture(std::move(stream), swapped, modern ? kModernUe5Version : kLegacyUe5Version);
    CHECK(fixture.owner != nullptr);
    lu_timecode_value value;
    CHECK_REFUSED(fixture, value, expected,
                  lu_package_get_timecode_property(fixture.owner.get(), &fixture.range, 0U,
                                                   &value, nullptr));
    return true;
}

bool test_invalid_and_duplicate_fields_both_endian() {
    const bool modes[2] = {false, true};
    const bool endians[2] = {false, true};
    for (std::size_t mode_index = 0U; mode_index < 2U; ++mode_index) {
        const bool modern = modes[mode_index];
        for (std::size_t endian_index = 0U; endian_index < 2U; ++endian_index) {
            const bool swapped = endians[endian_index];
            {
                FrameTimeOptions options;
                options.sub_wrong_type = true;
                CHECK(expect_frame_time_failure(options, modern, swapped,
                                                LU_ERROR_UNSUPPORTED_OPERATION));
                options = FrameTimeOptions{};
                options.frame_wrong_type = true;
                CHECK(expect_frame_time_failure(options, modern, swapped,
                                                LU_ERROR_UNSUPPORTED_OPERATION));
                options = FrameTimeOptions{};
                options.duplicate_frame = true;
                CHECK(expect_frame_time_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
                options = FrameTimeOptions{};
                options.duplicate_sub = true;
                CHECK(expect_frame_time_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
                options = FrameTimeOptions{};
                options.frame_size = 3;
                CHECK(expect_frame_time_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
                options = FrameTimeOptions{};
                options.sub_size = 5;
                CHECK(expect_frame_time_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
                options = FrameTimeOptions{};
                options.sub_array = true;
                CHECK(expect_frame_time_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
                options = FrameTimeOptions{};
                options.omit_none = true;
                CHECK(expect_frame_time_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
                options = FrameTimeOptions{};
                options.extra_after_none = true;
                CHECK(expect_frame_time_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
            }
            {
                FrameRateOptions options;
                options.num_wrong_type = true;
                CHECK(expect_frame_rate_failure(options, modern, swapped,
                                                LU_ERROR_UNSUPPORTED_OPERATION));
                options = FrameRateOptions{};
                options.den_wrong_type = true;
                CHECK(expect_frame_rate_failure(options, modern, swapped,
                                                LU_ERROR_UNSUPPORTED_OPERATION));
                options = FrameRateOptions{};
                options.duplicate_num = true;
                CHECK(expect_frame_rate_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
                options = FrameRateOptions{};
                options.duplicate_den = true;
                CHECK(expect_frame_rate_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
                options = FrameRateOptions{};
                options.num_size = 3;
                CHECK(expect_frame_rate_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
                options = FrameRateOptions{};
                options.den_size = 5;
                CHECK(expect_frame_rate_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
                options = FrameRateOptions{};
                options.num_array = true;
                CHECK(expect_frame_rate_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
                options = FrameRateOptions{};
                options.omit_none = true;
                CHECK(expect_frame_rate_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
                options = FrameRateOptions{};
                options.extra_after_none = true;
                CHECK(expect_frame_rate_failure(options, modern, swapped,
                                                LU_ERROR_MALFORMED_PROPERTY));
            }
            {
                QualifiedOptions options;
                options.wrong_time_type = true;
                CHECK(expect_qualified_failure(options, modern, swapped,
                                               LU_ERROR_UNSUPPORTED_OPERATION));
                options = QualifiedOptions{};
                options.wrong_rate_type = true;
                CHECK(expect_qualified_failure(options, modern, swapped,
                                               LU_ERROR_UNSUPPORTED_OPERATION));
                options = QualifiedOptions{};
                options.duplicate_time = true;
                CHECK(expect_qualified_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
                options = QualifiedOptions{};
                options.duplicate_rate = true;
                CHECK(expect_qualified_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
                options = QualifiedOptions{};
                options.time_array = true;
                CHECK(expect_qualified_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
                options = QualifiedOptions{};
                options.rate_array = true;
                CHECK(expect_qualified_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
                options = QualifiedOptions{};
                options.omit_none = true;
                CHECK(expect_qualified_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
                options = QualifiedOptions{};
                options.extra_after_none = true;
                CHECK(expect_qualified_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
                options = QualifiedOptions{};
                options.time.extra_after_none = true;
                CHECK(expect_qualified_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
                options = QualifiedOptions{};
                options.rate.extra_after_none = true;
                CHECK(expect_qualified_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
            }
            {
                TimecodeOptions options = default_timecode_options();
                options.fields[0].wrong_type = true;
                CHECK(expect_timecode_failure(options, modern, swapped,
                                               LU_ERROR_UNSUPPORTED_OPERATION));
                options = default_timecode_options();
                options.fields[4].wrong_type = true;
                CHECK(expect_timecode_failure(options, modern, swapped,
                                               LU_ERROR_UNSUPPORTED_OPERATION));
                options = default_timecode_options();
                options.fields[0].duplicate = true;
                CHECK(expect_timecode_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
                options = default_timecode_options();
                options.fields[4].duplicate = true;
                CHECK(expect_timecode_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
                options = default_timecode_options();
                options.fields[1].size = 3;
                CHECK(expect_timecode_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
                options = default_timecode_options();
                options.fields[2].size = 5;
                CHECK(expect_timecode_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
                options = default_timecode_options();
                options.fields[0].array = true;
                CHECK(expect_timecode_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
                options = default_timecode_options();
                options.omit_none = true;
                CHECK(expect_timecode_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
                options = default_timecode_options();
                options.extra_after_none = true;
                CHECK(expect_timecode_failure(options, modern, swapped,
                                               LU_ERROR_MALFORMED_PROPERTY));
            }
        }
    }
    return true;
}

bool test_nonzero_legacy_guid_refusal_and_failure_invariants() {
    const bool endians[2] = {false, true};
    for (std::size_t endian_index = 0U; endian_index < 2U; ++endian_index) {
        const bool swapped = endians[endian_index];
        {
            FrameTimeOptions options;
            options.outer_guid = kNonzeroGuidWord;
            CHECK(expect_frame_time_failure(options, false, swapped,
                                            LU_ERROR_UNSUPPORTED_OPERATION));
            options = FrameTimeOptions{};
            options.frame_guid = kNonzeroGuidWord;
            CHECK(expect_frame_time_failure(options, false, swapped,
                                            LU_ERROR_UNSUPPORTED_OPERATION));
        }
        {
            FrameRateOptions options;
            options.outer_guid = kNonzeroGuidWord;
            CHECK(expect_frame_rate_failure(options, false, swapped,
                                            LU_ERROR_UNSUPPORTED_OPERATION));
        }
        {
            QualifiedOptions options;
            options.outer_guid = kNonzeroGuidWord;
            CHECK(expect_qualified_failure(options, false, swapped,
                                           LU_ERROR_UNSUPPORTED_OPERATION));
            options = QualifiedOptions{};
            options.time_guid = kNonzeroGuidWord;
            CHECK(expect_qualified_failure(options, false, swapped,
                                           LU_ERROR_UNSUPPORTED_OPERATION));
            options = QualifiedOptions{};
            options.rate_guid = kNonzeroGuidWord;
            CHECK(expect_qualified_failure(options, false, swapped,
                                           LU_ERROR_UNSUPPORTED_OPERATION));
        }
        {
            TimecodeOptions options = default_timecode_options();
            options.outer_guid = kNonzeroGuidWord;
            CHECK(expect_timecode_failure(options, false, swapped,
                                          LU_ERROR_UNSUPPORTED_OPERATION));
        }
    }
    {
        std::vector<std::uint8_t> stream;
        append_frame_time_property(stream, true, false, FrameTimeOptions{});
        put_name(stream, N_NONE, false);
        Fixture fixture = make_fixture(std::move(stream), false, kModernUe5Version);
        CHECK(fixture.owner != nullptr);
        lu_frame_time_value value;
        CHECK_REFUSED(fixture, value, LU_ERROR_INVALID_ARGUMENT,
                      lu_package_get_frame_time_property(fixture.owner.get(), &fixture.range, 1U,
                                                         &value, nullptr));
        lu_frame_rate_value rate;
        CHECK_REFUSED(fixture, rate, LU_ERROR_UNSUPPORTED_OPERATION,
                      lu_package_get_frame_rate_property(fixture.owner.get(), &fixture.range, 0U,
                                                         &rate, nullptr));
        lu_qualified_frame_time_value qualified;
        CHECK_REFUSED(fixture, qualified, LU_ERROR_UNSUPPORTED_OPERATION,
                      lu_package_get_qualified_frame_time_property(
                          fixture.owner.get(), &fixture.range, 0U, &qualified, nullptr));
        lu_timecode_value timecode;
        CHECK_REFUSED(fixture, timecode, LU_ERROR_UNSUPPORTED_OPERATION,
                      lu_package_get_timecode_property(fixture.owner.get(), &fixture.range, 0U,
                                                       &timecode, nullptr));
        CHECK(lu_package_get_frame_time_property(fixture.owner.get(), nullptr, 0U, &value,
                                                 nullptr) == LU_ERROR_INVALID_ARGUMENT);
        CHECK(lu_package_get_frame_time_property(nullptr, &fixture.range, 0U, &value, nullptr) ==
              LU_ERROR_INVALID_ARGUMENT);
        CHECK(lu_package_get_frame_time_property(fixture.owner.get(), &fixture.range, 0U, nullptr,
                                                 nullptr) == LU_ERROR_INVALID_ARGUMENT);
        CHECK(export_unchanged(fixture));
    }
    return true;
}

int main() {
    if (!test_invalid_and_duplicate_fields_both_endian()) {
        return 1;
    }
    if (!test_nonzero_legacy_guid_refusal_and_failure_invariants()) {
        return 1;
    }
    return 0;
}
