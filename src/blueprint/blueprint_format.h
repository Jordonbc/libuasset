// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>

namespace libuasset {

/**
 * Shared private Blueprint wire format snapshot.
 *
 * The C adapters validate and convert the public uasset_blueprint_format
 * structure into this snapshot; both the decoder and encoder use it so
 * version gates stay identical across directions.
 */
struct BlueprintFormat {
    /** True when multi-byte fields use byte-swapped encoding. */
    bool swapped = false;
    /** UE4 object version. */
    std::int32_t file_version_ue4 = 0;
    /** FBlueprintsObjectVersion value. */
    std::int32_t blueprints_object_version = 0;
    /** FFrameworkObjectVersion value. */
    std::int32_t framework_object_version = 0;
    /** FReleaseObjectVersion value. */
    std::int32_t release_object_version = 0;
    /** FUE5MainStreamObjectVersion value. */
    std::int32_t ue5_main_stream_version = 0;
    /** FUE5ReleaseStreamObjectVersion value. */
    std::int32_t ue5_release_stream_version = 0;
    /** True when editor-only data is present and not filtered. */
    bool has_editor_only_data = false;
};

} // namespace libuasset
