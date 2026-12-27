// SPDX-License-Identifier: MPL-2.0

#include "support/property/frame_time_stream_fixture.h"
#include <libuasset/advanced/package/raw.h>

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
                uasset_frame_time_value value{};
                CHECK(uasset_package_get_frame_time_property(fixture.owner.get(), &fixture.range,
                                                             0U, &value, nullptr) == UASSET_OK);
                CHECK(value.present ==
                      (UASSET_FRAME_TIME_FRAME_NUMBER | UASSET_FRAME_TIME_SUB_FRAME));
                CHECK(value.frame_number == kFrameNumberValue &&
                      value.sub_frame_bits == kSubFrameBits);
            }
            {
                std::vector<std::uint8_t> stream;
                append_frame_rate_property(stream, modern, swapped, FrameRateOptions{});
                put_name(stream, N_NONE, swapped);
                Fixture fixture = make_fixture(std::move(stream), swapped, ue5);
                CHECK(fixture.owner != nullptr);
                uasset_frame_rate_value value{};
                CHECK(uasset_package_get_frame_rate_property(fixture.owner.get(), &fixture.range,
                                                             0U, &value, nullptr) == UASSET_OK);
                CHECK(value.present ==
                      (UASSET_FRAME_RATE_NUMERATOR | UASSET_FRAME_RATE_DENOMINATOR));
                CHECK(value.numerator == kRateNumerator && value.denominator == kRateDenominator);
            }
            {
                std::vector<std::uint8_t> stream;
                append_qualified_property(stream, modern, swapped, QualifiedOptions{});
                put_name(stream, N_NONE, swapped);
                Fixture fixture = make_fixture(std::move(stream), swapped, ue5);
                CHECK(fixture.owner != nullptr);
                uasset_qualified_frame_time_value value{};
                CHECK(uasset_package_get_qualified_frame_time_property(
                          fixture.owner.get(), &fixture.range, 0U, &value, nullptr) == UASSET_OK);
                CHECK(value.present ==
                      (UASSET_QUALIFIED_FRAME_TIME_TIME | UASSET_QUALIFIED_FRAME_TIME_RATE));
                CHECK(value.time.present ==
                      (UASSET_FRAME_TIME_FRAME_NUMBER | UASSET_FRAME_TIME_SUB_FRAME));
                CHECK(value.time.frame_number == kFrameNumberValue &&
                      value.time.sub_frame_bits == kSubFrameBits);
                CHECK(value.rate.present ==
                      (UASSET_FRAME_RATE_NUMERATOR | UASSET_FRAME_RATE_DENOMINATOR));
                CHECK(value.rate.numerator == kRateNumerator &&
                      value.rate.denominator == kRateDenominator);
            }
            {
                std::vector<std::uint8_t> stream;
                append_timecode_property(stream, modern, swapped, default_timecode_options());
                put_name(stream, N_NONE, swapped);
                Fixture fixture = make_fixture(std::move(stream), swapped, ue5);
                CHECK(fixture.owner != nullptr);
                uasset_timecode_value value{};
                CHECK(uasset_package_get_timecode_property(fixture.owner.get(), &fixture.range, 0U,
                                                           &value, nullptr) == UASSET_OK);
                CHECK(value.present ==
                      (UASSET_TIMECODE_HOURS | UASSET_TIMECODE_MINUTES | UASSET_TIMECODE_SECONDS |
                       UASSET_TIMECODE_FRAMES | UASSET_TIMECODE_DROP_FRAME));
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
            uasset_frame_time_value value{};
            CHECK(uasset_package_get_frame_time_property(fixture.owner.get(), &fixture.range, 0U,
                                                         &value, nullptr) == UASSET_OK);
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
            uasset_frame_rate_value value{};
            CHECK(uasset_package_get_frame_rate_property(fixture.owner.get(), &fixture.range, 0U,
                                                         &value, nullptr) == UASSET_OK);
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
            uasset_qualified_frame_time_value value{};
            CHECK(uasset_package_get_qualified_frame_time_property(
                      fixture.owner.get(), &fixture.range, 0U, &value, nullptr) == UASSET_OK);
            CHECK(value.present == 0U && value.time.present == 0U && value.rate.present == 0U);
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
            uasset_timecode_value value{};
            CHECK(uasset_package_get_timecode_property(fixture.owner.get(), &fixture.range, 0U,
                                                       &value, nullptr) == UASSET_OK);
            CHECK(value.present == 0U);
        }
    }
    return true;
}

bool test_setters_both_endian() {
    const bool modes[2] = {true, false};
    const bool endians[2] = {false, true};
    for (const bool modern : modes) {
        for (const bool swapped : endians) {
            const std::uint32_t ue5 = modern ? kModernUe5Version : kLegacyUe5Version;
            {
                std::vector<std::uint8_t> stream;
                append_frame_time_property(stream, modern, swapped, FrameTimeOptions{});
                put_name(stream, N_NONE, swapped);
                Fixture fixture = make_fixture(std::move(stream), swapped, ue5);
                CHECK(fixture.owner != nullptr);
                uasset_frame_time_value original{};
                CHECK(uasset_package_get_frame_time_property(fixture.owner.get(), &fixture.range,
                                                             0U, &original, nullptr) == UASSET_OK);
                CHECK(uasset_package_set_frame_time_property(fixture.owner.get(), &fixture.range,
                                                             0U, &original, nullptr) == UASSET_OK);
                CHECK(export_unchanged(fixture));
                uasset_frame_time_value changed = original;
                changed.frame_number = 123;
                changed.sub_frame_bits = 0x40000000U;
                CHECK(uasset_package_set_frame_time_property(fixture.owner.get(), &fixture.range,
                                                             0U, &changed, nullptr) == UASSET_OK);
                uasset_frame_time_value read{};
                CHECK(uasset_package_get_frame_time_property(fixture.owner.get(), &fixture.range,
                                                             0U, &read, nullptr) == UASSET_OK);
                CHECK(read.frame_number == 123 && read.sub_frame_bits == 0x40000000U);
                const std::uint8_t* bytes = nullptr;
                std::size_t size = 0U;
                CHECK(uasset_package_get_export_payload(fixture.owner.get(), 0U, &bytes, &size,
                                                        nullptr) == UASSET_OK);
                CHECK(size == fixture.payload.size() && bytes[size - 1U] == 0xE5U);
                uasset_frame_time_value bad = changed;
                bad.present = 0x80U;
                const std::uint8_t* before = bytes;
                CHECK(uasset_package_set_frame_time_property(fixture.owner.get(), &fixture.range,
                                                             0U, &bad, nullptr) ==
                      UASSET_ERROR_UNSUPPORTED_OPERATION);
                const std::uint8_t* after = nullptr;
                std::size_t after_size = 0U;
                CHECK(uasset_package_get_export_payload(fixture.owner.get(), 0U, &after,
                                                        &after_size, nullptr) == UASSET_OK);
                CHECK(after == before && after_size == size);
            }
            {
                std::vector<std::uint8_t> stream;
                append_frame_rate_property(stream, modern, swapped, FrameRateOptions{});
                put_name(stream, N_NONE, swapped);
                Fixture fixture = make_fixture(std::move(stream), swapped, ue5);
                CHECK(fixture.owner != nullptr);
                uasset_frame_rate_value changed{};
                changed.present = UASSET_FRAME_RATE_NUMERATOR | UASSET_FRAME_RATE_DENOMINATOR;
                changed.numerator = 24U;
                changed.denominator = 2U;
                CHECK(uasset_package_set_frame_rate_property(fixture.owner.get(), &fixture.range,
                                                             0U, &changed, nullptr) == UASSET_OK);
                uasset_frame_rate_value read{};
                CHECK(uasset_package_get_frame_rate_property(fixture.owner.get(), &fixture.range,
                                                             0U, &read, nullptr) == UASSET_OK);
                CHECK(read.numerator == 24U && read.denominator == 2U);
                const std::uint8_t* bytes = nullptr;
                std::size_t size = 0U;
                CHECK(uasset_package_get_export_payload(fixture.owner.get(), 0U, &bytes, &size,
                                                        nullptr) == UASSET_OK);
                CHECK(size == fixture.payload.size() && bytes[size - 1U] == 0xE5U);
                FrameRateOptions missing;
                missing.include_den = false;
                std::vector<std::uint8_t> partial;
                append_frame_rate_property(partial, modern, swapped, missing);
                put_name(partial, N_NONE, swapped);
                Fixture partial_fixture = make_fixture(std::move(partial), swapped, ue5);
                CHECK(partial_fixture.owner != nullptr);
                CHECK(uasset_package_set_frame_rate_property(
                          partial_fixture.owner.get(), &partial_fixture.range, 0U, &changed,
                          nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
                CHECK(export_unchanged(partial_fixture));
            }
            {
                std::vector<std::uint8_t> stream;
                append_timecode_property(stream, modern, swapped, default_timecode_options());
                put_name(stream, N_NONE, swapped);
                Fixture fixture = make_fixture(std::move(stream), swapped, ue5);
                CHECK(fixture.owner != nullptr);
                uasset_timecode_value changed{};
                changed.present = UASSET_TIMECODE_HOURS | UASSET_TIMECODE_MINUTES |
                                  UASSET_TIMECODE_SECONDS | UASSET_TIMECODE_FRAMES |
                                  UASSET_TIMECODE_DROP_FRAME;
                changed.hours = 4;
                changed.minutes = 5;
                changed.seconds = 6;
                changed.frames = 30;
                changed.drop_frame = 0U;
                CHECK(uasset_package_set_timecode_property(fixture.owner.get(), &fixture.range, 0U,
                                                           &changed, nullptr) == UASSET_OK);
                uasset_timecode_value read{};
                CHECK(uasset_package_get_timecode_property(fixture.owner.get(), &fixture.range, 0U,
                                                           &read, nullptr) == UASSET_OK);
                CHECK(read.hours == 4 && read.minutes == 5 && read.seconds == 6 &&
                      read.frames == 30 && read.drop_frame == 0U);
                const std::uint8_t* bytes = nullptr;
                std::size_t size = 0U;
                CHECK(uasset_package_get_export_payload(fixture.owner.get(), 0U, &bytes, &size,
                                                        nullptr) == UASSET_OK);
                CHECK(size == fixture.payload.size() && bytes[size - 1U] == 0xE5U);
                uasset_timecode_value bad = changed;
                bad.drop_frame = 2U;
                CHECK(uasset_package_set_timecode_property(fixture.owner.get(), &fixture.range, 0U,
                                                           &bad, nullptr) ==
                      UASSET_ERROR_INVALID_ARGUMENT);
                bad = changed;
                bad.present |= 0x80U;
                CHECK(uasset_package_set_timecode_property(fixture.owner.get(), &fixture.range, 0U,
                                                           &bad, nullptr) ==
                      UASSET_ERROR_INVALID_ARGUMENT);
                uasset_timecode_value same_before{};
                CHECK(uasset_package_get_timecode_property(fixture.owner.get(), &fixture.range, 0U,
                                                           &same_before, nullptr) == UASSET_OK);
                CHECK(same_before.hours == 4 && same_before.drop_frame == 0U);
            }
            {
                std::vector<std::uint8_t> stream;
                append_qualified_property(stream, modern, swapped, QualifiedOptions{});
                put_name(stream, N_NONE, swapped);
                Fixture fixture = make_fixture(std::move(stream), swapped, ue5);
                CHECK(fixture.owner != nullptr);
                uasset_qualified_frame_time_value changed{};
                changed.present =
                    UASSET_QUALIFIED_FRAME_TIME_TIME | UASSET_QUALIFIED_FRAME_TIME_RATE;
                changed.time.present = UASSET_FRAME_TIME_FRAME_NUMBER | UASSET_FRAME_TIME_SUB_FRAME;
                changed.time.frame_number = -7;
                changed.time.sub_frame_bits = 0x40400000U;
                changed.rate.present = UASSET_FRAME_RATE_NUMERATOR | UASSET_FRAME_RATE_DENOMINATOR;
                changed.rate.numerator = 50U;
                changed.rate.denominator = 2U;
                CHECK(uasset_package_set_qualified_frame_time_property(
                          fixture.owner.get(), &fixture.range, 0U, &changed, nullptr) == UASSET_OK);
                uasset_qualified_frame_time_value read{};
                CHECK(uasset_package_get_qualified_frame_time_property(
                          fixture.owner.get(), &fixture.range, 0U, &read, nullptr) == UASSET_OK);
                CHECK(read.time.frame_number == -7 && read.time.sub_frame_bits == 0x40400000U &&
                      read.rate.numerator == 50U && read.rate.denominator == 2U);
                const std::uint8_t* bytes = nullptr;
                std::size_t size = 0U;
                CHECK(uasset_package_get_export_payload(fixture.owner.get(), 0U, &bytes, &size,
                                                        nullptr) == UASSET_OK);
                CHECK(size == fixture.payload.size() && bytes[size - 1U] == 0xE5U);

                QualifiedOptions missing;
                missing.include_rate = false;
                std::vector<std::uint8_t> partial;
                append_qualified_property(partial, modern, swapped, missing);
                put_name(partial, N_NONE, swapped);
                Fixture partial_fixture = make_fixture(std::move(partial), swapped, ue5);
                CHECK(partial_fixture.owner != nullptr);
                CHECK(uasset_package_set_qualified_frame_time_property(
                          partial_fixture.owner.get(), &partial_fixture.range, 0U, &changed,
                          nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
                CHECK(export_unchanged(partial_fixture));
            }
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
    if (!test_setters_both_endian()) {
        return 1;
    }
    return 0;
}
