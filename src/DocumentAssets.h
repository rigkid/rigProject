#pragma once

/**
 * @file
 * @brief Per-document ordered file refs over `CAssetRef` + display name.
 * @details Stateless helpers over `CDocumentAssets` on the document entity.
 * Each row is its own entity with `CAssetRef` (and usually a display name via
 * `MEcs::setEntityName` / `CName`). App-specific path retargeting (rasters,
 * snippets, OBJ props) is an optional callback - this module only updates the
 * asset list and any matching `CAssetRef` / dirty `CCode` buffers.
 */

#include <functional>
#include <string>

#include <entt/entt.hpp>

#include "CAssetRef.h"
#include "CDocumentAssets.h"
#include "ecs/MEcs.h"

namespace rigkit {
namespace project {

/** @brief Optional domain hook when an asset path is retargeted. */
using AssetPathRetargetFn = std::function<void(MEcs& ecs, const std::string& oldPath,
											   const std::string& newPath)>;

/** @brief Ensure @p docEntity carries `CDocumentAssets`; return it. */
ecs::CDocumentAssets& assets(MEcs& ecs, entt::entity docEntity);
const ecs::CDocumentAssets& assets(const MEcs& ecs, entt::entity docEntity);

/** @brief `CAssetRef` for library index @p index, or null. */
ecs::CAssetRef* assetAt(MEcs& ecs, entt::entity docEntity, int index);
const ecs::CAssetRef* assetAt(const MEcs& ecs, entt::entity docEntity, int index);

/** @brief Display name for library index @p index (entity name, else empty). */
std::string assetName(const MEcs& ecs, entt::entity docEntity, int index);

/** @brief Entity id for library index @p index, or `entt::null`. */
entt::entity assetEntity(const MEcs& ecs, entt::entity docEntity, int index);

/** @brief Index of an asset with @p path, or -1. */
int findAsset(const MEcs& ecs, entt::entity docEntity, const std::string& path);

/**
 * @brief Add a library row (or return the existing index for @p path).
 * @details Does not mark the document dirty - callers decide.
 */
int addAsset(MEcs& ecs, entt::entity docEntity, ecs::CAssetRef::Kind kind, const std::string& path,
			 const std::string& name = {});

/** @brief Remove library index @p index and destroy its entity. */
void removeAsset(MEcs& ecs, entt::entity docEntity, int index);

/**
 * @brief Relink library index @p index to @p newPath / @p kind.
 * @details Updates the row, then calls @p onRetarget (when set) and also
 * retargets matching `CAssetRef` / reloads clean `CCode` buffers.
 */
bool relinkAsset(MEcs& ecs, entt::entity docEntity, int index, const std::string& newPath,
				 ecs::CAssetRef::Kind kind, const AssetPathRetargetFn& onRetarget = {});

/**
 * @brief Point every matching `CAssetRef` (and library row) at @p newPath.
 * @details Reloads clean `CCode` buffers from disk. Invokes @p onRetarget for
 * domain-specific refs (rasters, snippets, images) when set.
 */
void retargetAssetPath(MEcs& ecs, entt::entity docEntity, const std::string& oldPath,
					   const std::string& newPath, const AssetPathRetargetFn& onRetarget = {});

/** @brief Destroy every library row entity and clear the list. */
void destroyAssets(MEcs& ecs, entt::entity docEntity);

/** @brief Infer `CAssetRef::Kind` from a file extension. */
ecs::CAssetRef::Kind assetKindFromPath(const std::string& path);

} // namespace project
} // namespace rigkit
