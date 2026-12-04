#pragma once

/**
 * @file
 * @brief Editable `CCode` + `CAssetRef` file sync for every RigKit app.
 * @details Stateless helpers. Snippet / G-code job buffers that also carry
 * `CSnippet` stay owned by domain packs (`rigGCode`); this module only syncs
 * plain code entities that point at a disk path via `CAssetRef`.
 */

#include <string>

#include <entt/entt.hpp>

#include "ecs/MEcs.h"

namespace rigkit {
namespace project {

/** @brief Infer a lowercase language id from a file extension (empty = plain). */
std::string languageFromPath(const std::string& path);

/** @brief Read a whole text file (empty on failure). */
std::string loadTextFile(const std::string& path);

/**
 * @brief Ensure a `CCode` + `CAssetRef` entity exists for @p path.
 * @details Returns an existing match, or creates one and loads the file.
 * Does not know about domain snippet PODs - callers that own those should
 * resolve them first.
 */
entt::entity ensureCodeAsset(MEcs& ecs, const std::string& path, const std::string& displayName = {},
							 const std::string& language = {});

/** @brief Write every dirty `CCode` that has a non-empty `CAssetRef::path`. */
void flushDirtyCodeAssets(MEcs& ecs);

/**
 * @brief Write one `CCode` buffer to disk.
 * @param overridePath When non-empty, Save-As: write there and retarget the
 * entity's `CAssetRef` (and bump `CCode::epoch`).
 */
bool saveCodeAsset(MEcs& ecs, entt::entity e, const std::string& overridePath = {});

} // namespace project
} // namespace rigkit
