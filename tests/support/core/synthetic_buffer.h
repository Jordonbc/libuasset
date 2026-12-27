// SPDX-License-Identifier: MPL-2.0

#pragma once

// Test-only synthetic state machine used to exercise RapidCheck's stateful
// testing support. This is not part of libuasset's production asset code.

#include <cstdint>
#include <ostream>
#include <vector>

#include <rapidcheck.h>
#include <rapidcheck/state.h>

namespace test_fixtures {

struct BufferModel {
    std::vector<std::uint8_t> values;
};

struct BufferSut {
    std::vector<std::uint8_t> values;

    void push(std::uint8_t value) {
        values.push_back(value);
    }
    void pop() {
        values.pop_back();
    }
    void clear() {
        values.clear();
    }
};

template <class Sut> struct Push : rc::state::Command<BufferModel, Sut> {
    std::uint8_t value;

    Push() : value(*rc::gen::arbitrary<std::uint8_t>()) {}

    void apply(BufferModel& model) const override {
        model.values.push_back(value);
    }

    void run(const BufferModel& s0, Sut& sut) const override {
        sut.push(value);
        RC_ASSERT(sut.values == this->nextState(s0).values);
    }

    void show(std::ostream& out) const override {
        out << "Push(" << static_cast<unsigned>(value) << ")";
    }
};

template <class Sut> struct Pop : rc::state::Command<BufferModel, Sut> {
    void checkPreconditions(const BufferModel& s0) const override {
        RC_PRE(!s0.values.empty());
    }

    void apply(BufferModel& model) const override {
        model.values.pop_back();
    }

    void run(const BufferModel& s0, Sut& sut) const override {
        sut.pop();
        RC_ASSERT(sut.values == this->nextState(s0).values);
    }

    void show(std::ostream& out) const override {
        out << "Pop";
    }
};

template <class Sut> struct Clear : rc::state::Command<BufferModel, Sut> {
    void apply(BufferModel& model) const override {
        model.values.clear();
    }

    void run(const BufferModel& s0, Sut& sut) const override {
        sut.clear();
        RC_ASSERT(sut.values == this->nextState(s0).values);
    }

    void show(std::ostream& out) const override {
        out << "Clear";
    }
};

} // namespace test_fixtures
