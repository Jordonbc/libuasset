// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "package/package.h"

namespace libuasset {

/** Shared private canonical engine class paths used by world semantics. */
inline constexpr std::string_view GWorldActorClassPath = "/Script/Engine.Actor";
inline constexpr std::string_view GWorldActorComponentClassPath = "/Script/Engine.ActorComponent";
inline constexpr std::string_view GWorldSceneComponentClassPath = "/Script/Engine.SceneComponent";
inline constexpr std::string_view GWorldLevelClassPath = "/Script/Engine.Level";

/** Shared private canonical CoreUObject class paths. */
inline constexpr std::string_view GWorldUClassPath = "/Script/CoreUObject.Class";
inline constexpr std::string_view GWorldCoreUObjectPackagePath = "/Script/CoreUObject";
inline constexpr std::string_view GWorldEnginePackagePath = "/Script/Engine";

/** Shared private bound for import/outer chain traversal. */
inline constexpr std::size_t GWorldMaxOuterChainDepth = 1024U;
/** Shared private bound for attachment chain traversal. */
inline constexpr std::size_t GWorldMaxAttachmentChainDepth = 1024U;

/** Shared private sentinel for a missing export index. */
inline constexpr std::uint32_t GWorldNoExport = UINT32_MAX;
/** Shared private sentinel for a missing package identity. */
inline constexpr std::uint64_t GWorldNoPackageId = UINT64_MAX;

/** Returns the local package path segment from the summary package name. */
inline std::string local_package_path(const Package& package) {
    if (!package.summary.package_name.is_semantically_empty()) {
        return package.summary.package_name.to_utf8();
    }
    return {};
}

} // namespace libuasset
