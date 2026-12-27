// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "json_writer.h"
#include "metadata_snapshot.h"

namespace cli {

/**
 * Writes the package structure JSON object.
 *
 * @param writer Destination JSON writer.
 * @param snapshot Package metadata snapshot.
 */
void write_json_structure(JsonWriter& writer, const PackageSnapshot& snapshot);

/**
 * Writes the world tile JSON object.
 *
 * @param writer Destination JSON writer.
 * @param world_tile World tile metadata.
 */
void write_json_world_tile(JsonWriter& writer, const WorldTileMetadata& world_tile);

/**
 * Writes the package trailer JSON object.
 *
 * @param writer Destination JSON writer.
 * @param trailer Trailer metadata.
 */
void write_json_trailer(JsonWriter& writer, const TrailerMetadata& trailer);

/**
 * Writes the validation JSON object.
 *
 * @param writer Destination JSON writer.
 * @param snapshot Package metadata snapshot.
 */
void write_json_validation(JsonWriter& writer, const PackageSnapshot& snapshot);

/**
 * Writes exhaustive auxiliary section JSON members (gatherable text, import
 * type hierarchies, offset table and preload dependencies).
 *
 * @param writer Destination JSON writer.
 * @param snapshot Package metadata snapshot.
 */
void write_json_extra_sections(JsonWriter& writer, const PackageSnapshot& snapshot);

} // namespace cli
