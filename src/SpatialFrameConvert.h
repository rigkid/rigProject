#pragma once

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <string>
#include "CSpatialFrame.h"

namespace rigkit {
class MEcs;
namespace ecs {
struct CMesh;
struct CTransform;
} // namespace ecs

namespace project {

class ComponentSerializerRegistry;

/**
 * @brief Linear change-of-basis and unit-scale conversion between two `CSpatialFrame`s.
 * @details Pure math over `rig.spatial.frame`. Converts points, directions, normals,
 * local scales, unit quaternions, 4x4 inverse-bind matrices, and triangle/loop winding
 * without touching GPU or renderer state.
 */
struct SpatialFrameConversion {
	glm::mat3 basisChange{1.f}; ///< C = B_to * B_from^T (signed permutation matrix)
	glm::mat3 absBasisChange{1.f}; ///< |C| for permuting local scale components
	float det = 1.f;			///< +1 same handedness, -1 opposite handedness
	float scale = 1.f;			///< Physical unit ratio (1.0 when either unit is px/upm)
	bool flipWinding = false;	///< True iff from.frontFace != to.frontFace
	bool identity = true;		///< True when no change is required

	glm::vec3 point(const glm::vec3& p) const { return scale * (basisChange * p); }
	glm::vec3 vector(const glm::vec3& v) const { return scale * (basisChange * v); }
	glm::vec3 normal(const glm::vec3& n) const;
	glm::vec3 scaleVec(const glm::vec3& s) const { return absBasisChange * s; }
	glm::quat rotation(const glm::quat& q) const;
	glm::mat4 inverseBind(const glm::mat4& m) const;

	void applyTransform(ecs::CTransform& xf) const;
	void applyMesh(ecs::CMesh& mesh) const;
};

/** @brief Physical scale in metres for a `rig.spatial.frame.unit` token, or 0 for dimensionless (`px`, `upm`). */
float unitToMeters(const std::string& unit);

/** @brief 3x3 orthonormal basis `[right, up, forward]` for a valid `CSpatialFrame`. */
glm::mat3 frameBasisMatrix(const ecs::CSpatialFrame& frame);

/** @brief Build the exact conversion from @p from to @p to. */
SpatialFrameConversion makeFrameConversion(const ecs::CSpatialFrame& from,
										   const ecs::CSpatialFrame& to);

/**
 * @brief Convert @p root and its member entities from @p from to @p to.
 * @details Updates transforms, meshes (positions, normals, winding), 3D splines,
 * NURBS surfaces, 3D paths, light range, camera clips/orthoHeight, and any
 * registered codec `convertSpatialFrame` hooks (bind poses, skin inverseBind,
 * animation tracks). When @p includeUnparented is true (single-frame-root
 * document), unparented siblings without their own `CSpatialFrame` are converted
 * too. Updates `CSpatialFrame` on @p root to @p to. Returns converted entity count.
 */
int convertRootSubtree(MEcs& ecs, entt::entity root, const ecs::CSpatialFrame& from,
					   const ecs::CSpatialFrame& to, bool includeUnparented = false,
					   const ComponentSerializerRegistry* codecs = nullptr);

} // namespace project
} // namespace rigkit

