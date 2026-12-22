#include "support/frame_time_stream_fixture.h"

bool test_base_values_both_endian() {
    const bool modes[2] = {false, true};
    const bool endians[2] = {false, true};
    for (std::size_t mode_index = 0U; mode_index < 2U; ++mode_index) {
        const bool modern = modes[mode_index];
        for (std::size_t endian_index = 0U; endian_index < 2U; ++endian_index) {
            const bool swapped = endians[endian_index];
            const std::uint32_t ue5 = modern ? kModernUe5Version : kLegacyUe5Version;
            {
                std::vector<std::uint8_t> stream;
                append_frame_time_property(stream, modern, swapped, FrameTimeOptions{});
                put_name(stream, N_NONE, swapped);
                Fixture fixture = make_fixture(std::move(stream), swapped, ue5);
                CHECK(fixture.owner != nullptr);
                lu_frame_time_value value{};
                CHECK(lu_package_get_frame_time_property(fixture.owner.get(), &fixture.range, 0U,
                                                         &value, nullptr) == LU_OK);
                CHECK(value.present ==
                      (LU_FRAME_TIME_FRAME_NUMBER | LU_FRAME_TIME_SUB_FRAME));
                CHECK(value.frame_number == kFrameNumberValue &&
                      value.sub_frame_bits == kSubFrameBits);
            }
            {
                std::vector<std::uint8_t> stream;
                append_frame_rate_property(stream, modern, swapped, FrameRateOptions{});
                put_name(stream, N_NONE, swapped);
                Fixture fixture = make_fixture(std::move(stream), swapped, ue5);
                CHECK(fixture.owner != nullptr);
                lu_frame_rate_value value{};
                CHECK(lu_package_get_frame_rate_property(fixture.owner.get(), &fixture.range, 0U,
                                                         &value, nullptr) == LU_OK);
                CHECK(value.present ==
                      (LU_FRAME_RATE_NUMERATOR | LU_FRAME_RATE_DENOMINATOR));
                CHECK(value.numerator == kRateNumerator &&
                      value.denominator == kRateDenominator);
            }
            {
                std::vector<std::uint8_t> stream;
                append_qualified_property(stream, modern, swapped, QualifiedOptions{});
                put_name(stream, N_NONE, swapped);
                Fixture fixture = make_fixture(std::move(stream), swapped, ue5);
                CHECK(fixture.owner != nullptr);
                lu_qualified_frame_time_value value{};
                CHECK(lu_package_get_qualified_frame_time_property(
                          fixture.owner.get(), &fixture.range, 0U, &value, nullptr) == LU_OK);
                CHECK(value.present ==
                      (LU_QUALIFIED_FRAME_TIME_TIME | LU_QUALIFIED_FRAME_TIME_RATE));
                CHECK(value.time.present ==
                      (LU_FRAME_TIME_FRAME_NUMBER | LU_FRAME_TIME_SUB_FRAME));
                CHECK(value.time.frame_number == kFrameNumberValue &&
                      value.time.sub_frame_bits == kSubFrameBits);
                CHECK(value.rate.present ==
                      (LU_FRAME_RATE_NUMERATOR | LU_FRAME_RATE_DENOMINATOR));
                CHECK(value.rate.numerator == kRateNumerator &&
                      value.rate.denominator == kRateDenominator);
            }
            {
                std::vector<std::uint8_t> stream;
                append_timecode_property(stream, modern, swapped, default_timecode_options());
                put_name(stream, N_NONE, swapped);
                Fixture fixture = make_fixture(std::move(stream), swapped, ue5);
                CHECK(fixture.owner != nullptr);
                lu_timecode_value value{};
                CHECK(lu_package_get_timecode_property(fixture.owner.get(), &fixture.range, 0U,
                                                       &value, nullptr) == LU_OK);
                CHECK(value.present ==
                      (LU_TIMECODE_HOURS | LU_TIMECODE_MINUTES | LU_TIMECODE_SECONDS |
                       LU_TIMECODE_FRAMES | LU_TIMECODE_DROP_FRAME));
                CHECK(value.hours == 1 && value.minutes == 2 && value.seconds == 3 &&
                      value.frames == 24 && value.drop_frame == 1U);
            }
        }
    }
    return true;
}

bool test_skipped_fields_both_endian() {
    const bool endians[2] = {false, true};
    for (std::size_t endian_index = 0U; endian_index < 2U; ++endian_index) {
        const bool swapped = endians[endian_index];
        {
            FrameTimeOptions options;
            options.skip_frame = true;
            options.skip_sub = true;
            std::vector<std::uint8_t> stream;
            append_frame_time_property(stream, true, swapped, options);
            put_name(stream, N_NONE, swapped);
            Fixture fixture = make_fixture(std::move(stream), swapped, kModernUe5Version);
            CHECK(fixture.owner != nullptr);
            lu_frame_time_value value{};
            CHECK(lu_package_get_frame_time_property(fixture.owner.get(), &fixture.range, 0U,
                                                     &value, nullptr) == LU_OK);
            CHECK(value.present == 0U);
        }
        {
            FrameRateOptions options;
            options.skip_num = true;
            options.skip_den = true;
            std::vector<std::uint8_t> stream;
            append_frame_rate_property(stream, true, swapped, options);
            put_name(stream, N_NONE, swapped);
            Fixture fixture = make_fixture(std::move(stream), swapped, kModernUe5Version);
            CHECK(fixture.owner != nullptr);
            lu_frame_rate_value value{};
            CHECK(lu_package_get_frame_rate_property(fixture.owner.get(), &fixture.range, 0U,
                                                     &value, nullptr) == LU_OK);
            CHECK(value.present == 0U);
        }
        {
            QualifiedOptions options;
            options.skip_time = true;
            options.skip_rate = true;
            std::vector<std::uint8_t> stream;
            append_qualified_property(stream, true, swapped, options);
            put_name(stream, N_NONE, swapped);
            Fixture fixture = make_fixture(std::move(stream), swapped, kModernUe5Version);
            CHECK(fixture.owner != nullptr);
            lu_qualified_frame_time_value value{};
            CHECK(lu_package_get_qualified_frame_time_property(
                      fixture.owner.get(), &fixture.range, 0U, &value, nullptr) == LU_OK);
            CHECK(value.present == 0U && value.time.present == 0U &&
                  value.rate.present == 0U);
        }
        {
            TimecodeOptions options = default_timecode_options();
            for (TimecodeFieldOptions& field : options.fields) {
                field.skip = true;
            }
            std::vector<std::uint8_t> stream;
            append_timecode_property(stream, true, swapped, options);
            put_name(stream, N_NONE, swapped);
            Fixture fixture = make_fixture(std::move(stream), swapped, kModernUe5Version);
            CHECK(fixture.owner != nullptr);
            lu_timecode_value value{};
            CHECK(lu_package_get_timecode_property(fixture.owner.get(), &fixture.range, 0U,
                                                   &value, nullptr) == LU_OK);
            CHECK(value.present == 0U);
        }
    }
    return true;
}

int main() {
    if (!test_base_values_both_endian()) {
        return 1;
    }
    if (!test_skipped_fields_both_endian()) {
        return 1;
    }
    return 0;
}
