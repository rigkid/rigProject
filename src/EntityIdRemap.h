#pragma once

/**
 * @file
 * @brief Entity id string helpers (host) plus relationship remap after load.
 */

#include "ecs/EntityIdRemap.h"

namespace rigkit {
namespace project {

/// Rewrite entity references (e.g. CRelationship::parent) after load.
void remapEntityReferences(entt::registry& reg, const EntityIdMap& idMap);

} // namespace project
} // namespace rigkit
