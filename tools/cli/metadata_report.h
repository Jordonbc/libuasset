// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <iosfwd>

#include "format.h"
#include "metadata_snapshot.h"

namespace cli {

/**
 * Renders the compact default dashboard for a package.
 *
 * Uses ANSI colour and restrained Unicode decoration only on an interactive
 * colour-capable terminal; redirected output falls back to plain text.
 *
 * @param snapshot Package metadata snapshot.
 * @param style Terminal style capabilities.
 * @param out Destination stream.
 */
void render_dashboard(const PackageSnapshot& snapshot, const TerminalStyle& style,
                      std::ostream& out);

/**
 * Renders comprehensive human-readable metadata for --verbose.
 *
 * @param snapshot Package metadata snapshot including exhaustive sections.
 * @param style Terminal style capabilities.
 * @param out Destination stream.
 */
void render_verbose_text(const PackageSnapshot& snapshot, const TerminalStyle& style,
                         std::ostream& out);

/**
 * Renders complete machine-readable metadata as JSON.
 *
 * @param snapshot Package metadata snapshot including exhaustive sections.
 * @param out Destination stream.
 */
void render_json(const PackageSnapshot& snapshot, std::ostream& out);

} // namespace cli
