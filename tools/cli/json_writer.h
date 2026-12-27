// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ostream>
#include <string_view>
#include <vector>

#include "format.h"

namespace cli {

/**
 * Streaming JSON writer with deterministic indentation and escaping.
 */
class JsonWriter {
  public:
    /**
     * Creates a writer emitting a root JSON object.
     *
     * @param out Destination output stream.
     */
    explicit JsonWriter(std::ostream& out) : out_(out) {
        out_ << "{";
        scopes_.push_back(Scope{true, true});
    }

    /**
     * Starts an object member with the given key.
     *
     * @param name Member name.
     */
    void key(std::string_view name) {
        Scope& scope = scopes_.back();
        if (!scope.first) {
            out_ << ",";
        }
        scope.first = false;
        newline_indent(scopes_.size());
        write_quoted(name);
        out_ << ": ";
        after_key_ = true;
    }

    /**
     * Emits a JSON string value.
     *
     * @param value String contents.
     */
    void string(std::string_view value) {
        before_value();
        write_quoted(value);
    }

    /**
     * Emits a JSON boolean value.
     *
     * @param value Boolean value.
     */
    void boolean(bool value) {
        before_value();
        out_ << (value ? "true" : "false");
    }

    /** Emits a JSON null value. */
    void null_value() {
        before_value();
        out_ << "null";
    }

    /**
     * Emits a JSON signed integer value.
     *
     * @param value Signed integer value.
     */
    void signed_number(std::int64_t value) {
        before_value();
        out_ << value;
    }

    /**
     * Emits a JSON unsigned integer value.
     *
     * @param value Unsigned integer value.
     */
    void unsigned_number(std::uint64_t value) {
        before_value();
        out_ << value;
    }

    /**
     * Emits a JSON floating-point value, or null when non-finite.
     *
     * @param value Floating-point value.
     */
    void real_number(double value) {
        if (!std::isfinite(value)) {
            null_value();
            return;
        }
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%.9g", value);
        before_value();
        out_ << buffer;
    }

    /** Starts a JSON object value. */
    void begin_object() {
        before_value();
        out_ << "{";
        scopes_.push_back(Scope{true, true});
    }

    /** Ends the current JSON object. */
    void end_object() {
        const Scope scope = scopes_.back();
        scopes_.pop_back();
        if (!scope.first) {
            newline_indent(scopes_.size());
        }
        out_ << "}";
        after_key_ = false;
    }

    /** Starts a JSON array value. */
    void begin_array() {
        before_value();
        out_ << "[";
        scopes_.push_back(Scope{false, true});
    }

    /** Ends the current JSON array. */
    void end_array() {
        const Scope scope = scopes_.back();
        scopes_.pop_back();
        if (!scope.first) {
            newline_indent(scopes_.size());
        }
        out_ << "]";
        after_key_ = false;
    }

    /** Writes the trailing newline after the root object. */
    void finish() {
        out_ << "\n";
    }

  private:
    struct Scope {
        bool object = true;
        bool first = true;
    };

    /**
     * Writes a newline followed by indentation for the given depth.
     *
     * @param depth Nesting depth in scopes.
     */
    void newline_indent(std::size_t depth) {
        out_ << "\n";
        for (std::size_t index = 0U; index < depth; ++index) {
            out_ << "  ";
        }
    }

    /**
     * Writes a quoted and escaped JSON string.
     *
     * @param value String contents.
     */
    void write_quoted(std::string_view value) {
        out_ << "\"" << json_escape(value) << "\"";
    }

    /**
     * Emits separators and indentation before a value.
     */
    void before_value() {
        if (after_key_) {
            after_key_ = false;
            return;
        }
        Scope& scope = scopes_.back();
        if (!scope.first) {
            out_ << ",";
        }
        scope.first = false;
        newline_indent(scopes_.size());
    }

    std::ostream& out_;
    std::vector<Scope> scopes_;
    bool after_key_ = false;
};

} // namespace cli
