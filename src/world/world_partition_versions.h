// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>

namespace libuasset {

/** Private stored World Partition gate-version values. */
struct WorldPartitionVersions {
    /** FFortniteMainBranchObjectVersion value. */
    std::int32_t fortnite_main = 0;
    /** FFortniteSeasonBranchObjectVersion value. */
    std::int32_t fortnite_season = 0;
    /** FUE5ReleaseStreamObjectVersion value. */
    std::int32_t ue5_release = 0;
    /** FUE5MainStreamObjectVersion value. */
    std::int32_t ue5_main = 0;
    /** FUE5SpecialProjectStreamObjectVersion value. */
    std::int32_t ue5_special = 0;
    /** FFortniteReleaseBranchCustomObjectVersion value. */
    std::int32_t fortnite_release = 0;
    /** FReleaseObjectVersion value. */
    std::int32_t release = 0;
    /** FEditorObjectVersion value. */
    std::int32_t editor = 0;
    /** FBlueprintsObjectVersion value. */
    std::int32_t blueprints = 0;
    /** FCoreObjectVersion value. */
    std::int32_t core = 0;
    /** WorldSettingVer value. */
    std::int32_t world_setting = 0;
    /** Nonzero when fortnite_main holds a stored value. */
    bool has_fortnite_main = false;
    /** Nonzero when fortnite_season holds a stored value. */
    bool has_fortnite_season = false;
    /** Nonzero when ue5_release holds a stored value. */
    bool has_ue5_release = false;
    /** Nonzero when ue5_main holds a stored value. */
    bool has_ue5_main = false;
    /** Nonzero when ue5_special holds a stored value. */
    bool has_ue5_special = false;
    /** Nonzero when fortnite_release holds a stored value. */
    bool has_fortnite_release = false;
    /** Nonzero when release holds a stored value. */
    bool has_release = false;
    /** Nonzero when editor holds a stored value. */
    bool has_editor = false;
    /** Nonzero when blueprints holds a stored value. */
    bool has_blueprints = false;
    /** Nonzero when core holds a stored value. */
    bool has_core = false;
    /** Nonzero when world_setting holds a stored value. */
    bool has_world_setting = false;
};

} // namespace libuasset
