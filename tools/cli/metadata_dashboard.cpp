// SPDX-License-Identifier: MPL-2.0

#include "metadata_report.h"

#include <algorithm>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "format.h"
#include "metadata_values.h"

namespace cli {

namespace {

constexpr std::size_t kCellLabelWidth = 16U;
constexpr std::size_t kFullLabelWidth = 26U;
constexpr std::size_t kColumnGap = 2U;
constexpr std::size_t kNarrowThreshold = 62U;
constexpr std::size_t kPlainIndentWidth = 2U;
constexpr std::size_t kPlainContinuationIndent = 4U;
constexpr std::size_t kPlainColumnGap = 4U;

struct Cell {
    std::string label;
    std::string value;
    TextStyle value_style = TextStyle::value;
};

struct Segment {
    std::string text;
    TextStyle role = TextStyle::value;
};

std::string format_dashboard_size(std::uint64_t bytes) {
    if (bytes < 1024ULL) {
        return format_uint_with_commas(bytes) + " bytes";
    }
    return format_size_human(bytes) + " (" + std::to_string(bytes) + " B)";
}

std::string repeat_unit(const char* unit, std::size_t count) {
    std::string out;
    const std::string_view view(unit);
    out.reserve(view.size() * count);
    for (std::size_t index = 0U; index < count; ++index) {
        out += unit;
    }
    return out;
}

void write_plain_heading(std::ostream& out, const TerminalStyle& style, const std::string& title) {
    out << apply_style(style, TextStyle::heading, title) << "\n";
}

void write_plain_full_row(std::ostream& out, const TerminalStyle& style, const Cell& cell) {
    const std::string label_text = cell.label + ": ";
    const std::size_t line_width =
        kPlainIndentWidth + display_width(label_text) + display_width(cell.value);
    const std::size_t width = static_cast<std::size_t>(style.width);
    const std::size_t available = width > kPlainIndentWidth + display_width(label_text)
                                      ? width - kPlainIndentWidth - display_width(label_text)
                                      : 0U;
    const std::string shown_value =
        line_width <= width ? cell.value : ellipsize(cell.value, available);
    out << "  " << apply_style(style, TextStyle::label, label_text)
        << apply_style(style, cell.value_style, shown_value) << "\n";
}

void write_plain_row(std::ostream& out, const TerminalStyle& style,
                     const std::vector<Cell>& cells) {
    const std::size_t columns = cells.size();
    if (columns == 0U) {
        return;
    }
    if (columns == 1U) {
        write_plain_full_row(out, style, cells[0]);
        return;
    }
    std::size_t line_width = kPlainIndentWidth;
    for (std::size_t index = 0U; index < columns; ++index) {
        if (index > 0U) {
            line_width += kPlainColumnGap;
        }
        line_width += display_width(cells[index].label) + 2U + display_width(cells[index].value);
    }
    if (line_width > static_cast<std::size_t>(style.width)) {
        for (const Cell& cell : cells) {
            write_plain_full_row(out, style, cell);
        }
        return;
    }
    out << "  ";
    for (std::size_t index = 0U; index < columns; ++index) {
        if (index > 0U) {
            out << "    ";
        }
        out << apply_style(style, TextStyle::label, cells[index].label + ": ")
            << apply_style(style, cells[index].value_style, cells[index].value);
    }
    out << "\n";
}

void write_plain_path_row(std::ostream& out, const TerminalStyle& style, const std::string& label,
                          const std::string& path) {
    const std::string label_text = label + ": ";
    const std::size_t prefix_width = kPlainIndentWidth + display_width(label_text);
    const std::size_t width = static_cast<std::size_t>(style.width);
    if (path.empty() || prefix_width + display_width(path) <= width) {
        out << "  " << apply_style(style, TextStyle::label, label_text)
            << apply_style(style, TextStyle::value, path) << "\n";
        return;
    }
    std::vector<std::string> parts;
    std::size_t position = 0U;
    while (position < path.size()) {
        const std::size_t slash = path.find('/', position);
        if (slash == std::string::npos) {
            parts.push_back(path.substr(position));
            break;
        }
        parts.push_back(path.substr(position, slash - position + 1U));
        position = slash + 1U;
    }
    out << "  " << apply_style(style, TextStyle::label, label_text);
    std::size_t line_width = prefix_width;
    for (const std::string& part : parts) {
        const std::size_t part_width = display_width(part);
        if (line_width > kPlainIndentWidth && line_width + part_width > width) {
            out << "\n    ";
            line_width = kPlainContinuationIndent;
        }
        const std::size_t available = width > line_width ? width - line_width : 1U;
        const std::string shown = part_width > available ? ellipsize(part, available) : part;
        out << apply_style(style, TextStyle::value, shown);
        line_width += display_width(shown);
    }
    out << "\n";
}

void write_box_segments(std::ostream& out, const TerminalStyle& style,
                        const std::vector<Segment>& segments, std::size_t inner_width) {
    const BoxChars& box = box_chars(style);
    std::size_t width = 0U;
    for (const Segment& segment : segments) {
        width += display_width(segment.text);
    }
    out << apply_style(style, TextStyle::dim, box.vertical);
    for (const Segment& segment : segments) {
        out << apply_style(style, segment.role, segment.text);
    }
    if (width < inner_width) {
        out << std::string(inner_width - width, ' ');
    }
    out << apply_style(style, TextStyle::dim, box.vertical) << "\n";
}

void write_box_border(std::ostream& out, const TerminalStyle& style, const std::string& title) {
    const BoxChars& box = box_chars(style);
    const std::size_t inner_width = static_cast<std::size_t>(style.width - 2);
    const std::size_t title_budget = inner_width > 4U ? inner_width - 4U : 0U;
    const std::string shown_title = ellipsize(title, title_budget);
    const std::size_t title_width = display_width(shown_title);
    const std::size_t used = title_width + 4U;
    const std::size_t remaining = inner_width > used ? inner_width - used : 0U;
    out << apply_style(style, TextStyle::dim, box.top_left)
        << apply_style(style, TextStyle::dim, box.horizontal) << " "
        << apply_style(style, TextStyle::title, shown_title) << " "
        << apply_style(style, TextStyle::dim, repeat_unit(box.horizontal, remaining))
        << apply_style(style, TextStyle::dim, box.top_right) << "\n";
}

void write_box_bottom(std::ostream& out, const TerminalStyle& style) {
    const BoxChars& box = box_chars(style);
    const std::size_t inner_width = static_cast<std::size_t>(style.width - 2);
    out << apply_style(style, TextStyle::dim, box.bottom_left)
        << repeat_unit(box.horizontal, inner_width)
        << apply_style(style, TextStyle::dim, box.bottom_right) << "\n";
}

void write_box_section(std::ostream& out, const TerminalStyle& style, const std::string& label) {
    const BoxChars& box = box_chars(style);
    const std::size_t inner_width = static_cast<std::size_t>(style.width - 2);
    const std::string prefix = std::string(box.horizontal) + " " + label + " ";
    const std::size_t prefix_width = display_width(prefix);
    const std::size_t fill = inner_width > prefix_width ? inner_width - prefix_width : 0U;
    out << apply_style(style, TextStyle::dim, box.tee_left) << box.horizontal << " "
        << apply_style(style, TextStyle::heading, label) << " "
        << apply_style(style, TextStyle::dim, repeat_unit(box.horizontal, fill))
        << apply_style(style, TextStyle::dim, box.tee_right) << "\n";
}

void write_box_row(std::ostream& out, const TerminalStyle& style, const std::vector<Cell>& cells) {
    const std::size_t inner_width = static_cast<std::size_t>(style.width - 2);
    if (cells.empty()) {
        return;
    }
    const std::size_t content_width = inner_width > 1U ? inner_width - 1U : inner_width;
    if (inner_width < kNarrowThreshold || cells.size() == 1U) {
        for (const Cell& cell : cells) {
            const std::size_t label_text_width = display_width(cell.label) + 1U;
            const std::size_t label_width = inner_width >= kNarrowThreshold
                                                ? kFullLabelWidth
                                                : std::min(content_width, label_text_width);
            const std::string label = pad_to_width(cell.label + ":", label_width) + " ";
            const std::size_t value_width =
                content_width > label_width + 1U ? content_width - label_width - 1U : 0U;
            const std::string value = ellipsize(cell.value, value_width);
            const std::size_t used = 1U + label_width + 1U + display_width(value);
            std::vector<Segment> segments;
            segments.push_back(Segment{" ", TextStyle::value});
            segments.push_back(Segment{label, TextStyle::label});
            segments.push_back(Segment{value, cell.value_style});
            if (used < inner_width) {
                segments.push_back(Segment{std::string(inner_width - used, ' '), TextStyle::value});
            }
            write_box_segments(out, style, segments, inner_width);
        }
        return;
    }
    const std::size_t column_width = (content_width - kColumnGap) / 2U;
    const std::size_t value_width =
        column_width > kCellLabelWidth ? column_width - kCellLabelWidth : 0U;
    std::vector<Segment> segments;
    segments.push_back(Segment{" ", TextStyle::value});
    for (std::size_t index = 0U; index < 2U; ++index) {
        if (index < cells.size()) {
            const Cell& cell = cells[index];
            segments.push_back(
                Segment{pad_to_width(cell.label + ":", kCellLabelWidth), TextStyle::label});
            segments.push_back(Segment{
                pad_to_width(ellipsize(cell.value, value_width), value_width), cell.value_style});
        } else {
            segments.push_back(Segment{std::string(column_width, ' '), TextStyle::value});
        }
        if (index == 0U) {
            segments.push_back(Segment{std::string(kColumnGap, ' '), TextStyle::value});
        }
    }
    std::size_t width = 0U;
    for (const Segment& segment : segments) {
        width += display_width(segment.text);
    }
    if (width < inner_width) {
        segments.push_back(Segment{std::string(inner_width - width, ' '), TextStyle::value});
    }
    write_box_segments(out, style, segments, inner_width);
}

std::vector<Cell> package_rows(const PackageSnapshot& snapshot) {
    std::vector<Cell> cells;
    cells.push_back(Cell{"Package type", package_type_label(snapshot), TextStyle::value});
    cells.push_back(Cell{"Asset class", asset_class_summary(snapshot), TextStyle::value});
    cells.push_back(
        Cell{"File size", format_dashboard_size(snapshot.file.size_bytes), TextStyle::value});
    cells.push_back(Cell{"Header size",
                         format_dashboard_size(static_cast<std::uint64_t>(
                             std::max<std::int32_t>(snapshot.info.total_header_size, 0))),
                         TextStyle::value});
    cells.push_back(Cell{"Cooked", snapshot.details.is_cooked != 0U ? "yes" : "no",
                         snapshot.details.is_cooked != 0U ? TextStyle::warning : TextStyle::value});
    cells.push_back(Cell{"Asset Registry",
                         std::to_string(snapshot.details.asset_registry_tag_total_count) + " tags",
                         TextStyle::value});
    return cells;
}

std::vector<Cell> structure_rows(const PackageSnapshot& snapshot) {
    std::vector<Cell> cells;
    cells.push_back(Cell{"Names", std::to_string(snapshot.info.name_count), TextStyle::value});
    cells.push_back(Cell{"Imports", std::to_string(snapshot.info.import_count), TextStyle::value});
    cells.push_back(Cell{"Exports", std::to_string(snapshot.info.export_count), TextStyle::value});
    cells.push_back(Cell{"Dependencies", std::to_string(snapshot.details.depends_entry_count),
                         TextStyle::value});
    cells.push_back(Cell{"Soft refs", std::to_string(snapshot.info.soft_package_reference_count),
                         TextStyle::value});
    cells.push_back(
        Cell{"Soft paths", std::to_string(snapshot.info.soft_object_path_count), TextStyle::value});
    cells.push_back(Cell{"Thumbnails",
                         snapshot.details.thumbnail_count == 0U
                             ? std::string("absent")
                             : "present (" + std::to_string(snapshot.details.thumbnail_count) + ")",
                         TextStyle::value});
    cells.push_back(
        Cell{"Bulk data",
             snapshot.details.bulk_data_region_size == 0U
                 ? std::string("absent")
                 : "present (" + format_size_human(snapshot.details.bulk_data_region_size) + ")",
             TextStyle::value});
    return cells;
}

} // namespace

void render_dashboard(const PackageSnapshot& snapshot, const TerminalStyle& style,
                      std::ostream& out) {
    const std::vector<Cell> package = package_rows(snapshot);
    const std::string asset_summary = asset_summary_text(snapshot);
    const std::string saved_engine = format_engine_version(snapshot.saved_engine);
    const std::string compatible_engine = format_engine_version(snapshot.compatible_engine);
    const std::string validation_text = snapshot.validation_ok ? "OK" : "FAILED";
    const TextStyle validation_style =
        snapshot.validation_ok ? TextStyle::success : TextStyle::error;
    const TextStyle warning_style =
        snapshot.warning_count > 0U ? TextStyle::warning : TextStyle::value;
    const TextStyle error_style = snapshot.error_count > 0U ? TextStyle::error : TextStyle::value;

    const std::vector<Cell> version_short = {
        Cell{"UE4 version", std::to_string(snapshot.info.file_version_ue4), TextStyle::value},
        Cell{"UE5 version", std::to_string(snapshot.info.file_version_ue5), TextStyle::value},
    };
    const std::vector<Cell> structure = structure_rows(snapshot);
    const std::vector<Cell> validation = {
        Cell{"Warnings", std::to_string(snapshot.warning_count), warning_style},
        Cell{"Errors", std::to_string(snapshot.error_count), error_style},
    };

    if (!style.interactive) {
        out << "Filename: " << snapshot.file.filename << "\n";
        write_plain_path_row(out, style, "Path", snapshot.file.path);
        write_plain_heading(out, style, "PACKAGE");
        write_plain_row(out, style, {package[0], package[1]});
        write_plain_row(out, style, {package[2], package[3]});
        write_plain_row(out, style, {package[4], package[5]});
        write_plain_full_row(out, style, Cell{"Asset summary", asset_summary, TextStyle::value});
        write_plain_heading(out, style, "VERSION");
        write_plain_full_row(out, style,
                             Cell{"Saved engine version", saved_engine, TextStyle::value});
        write_plain_full_row(
            out, style, Cell{"Compatible engine version", compatible_engine, TextStyle::value});
        write_plain_row(out, style, version_short);
        write_plain_full_row(out, style,
                             Cell{"Custom versions",
                                  std::to_string(snapshot.info.custom_version_count),
                                  TextStyle::value});
        write_plain_heading(out, style, "STRUCTURE");
        write_plain_row(out, style, {structure[0], structure[1]});
        write_plain_row(out, style, {structure[2], structure[3]});
        write_plain_row(out, style, {structure[4], structure[5]});
        write_plain_row(out, style, {structure[6], structure[7]});
        write_plain_heading(out, style, "VALIDATION");
        write_plain_full_row(out, style,
                             Cell{"Structural validation", validation_text, validation_style});
        write_plain_row(out, style, validation);
        return;
    }

    const std::size_t inner_width = static_cast<std::size_t>(style.width - 2);
    write_box_border(out, style, "libuasset - " + snapshot.file.filename);
    {
        const std::string label = "Path: ";
        const std::size_t value_width =
            inner_width > display_width(label) + 2U ? inner_width - display_width(label) - 2U : 0U;
        write_box_segments(out, style,
                           {Segment{" ", TextStyle::value}, Segment{label, TextStyle::label},
                            Segment{ellipsize(snapshot.file.path, value_width), TextStyle::value}},
                           inner_width);
    }
    write_box_section(out, style, "PACKAGE");
    write_box_row(out, style, {package[0], package[1]});
    write_box_row(out, style, {package[2], package[3]});
    write_box_row(out, style, {package[4], package[5]});
    write_box_row(out, style, {Cell{"Asset summary", asset_summary, TextStyle::value}});
    write_box_section(out, style, "VERSION");
    write_box_row(out, style, {Cell{"Saved engine version", saved_engine, TextStyle::value}});
    write_box_row(out, style,
                  {Cell{"Compatible engine version", compatible_engine, TextStyle::value}});
    write_box_row(out, style, version_short);
    write_box_row(out, style,
                  {Cell{"Custom versions", std::to_string(snapshot.info.custom_version_count),
                        TextStyle::value}});
    write_box_section(out, style, "STRUCTURE");
    write_box_row(out, style, {structure[0], structure[1]});
    write_box_row(out, style, {structure[2], structure[3]});
    write_box_row(out, style, {structure[4], structure[5]});
    write_box_row(out, style, {structure[6], structure[7]});
    write_box_section(out, style, "VALIDATION");
    write_box_row(out, style, {Cell{"Structural validation", validation_text, validation_style}});
    write_box_row(out, style, validation);
    write_box_bottom(out, style);
}

} // namespace cli
