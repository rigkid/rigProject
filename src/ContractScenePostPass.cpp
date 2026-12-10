#include "ecs/MEcs.h"
#include "CCamera.h"
#include "CLight.h"
#include "CMesh.h"
#include "CRelationship.h"
#include "CSpatialFrame.h"
#include "CTransform.h"
#include "PrimitiveBounds.h"
#include "SpatialFrameConvert.h"
#include "rig/create.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cmath>
#include <sstream>
#include <string>
#include <vector>

namespace rigkit {
namespace project {
namespace {

bool isIdentityRotation(const glm::quat& q) {
	return std::fabs(q.x) < 1e-5f && std::fabs(q.y) < 1e-5f && std::fabs(q.z) < 1e-5f &&
		   std::fabs(q.w) > 0.999f;
}

/// Aim local -Z at the origin when the light only carried a position (identity
/// rotation). Authored rotations (Blender sun, USD, etc.) stay untouched.
void aimDirectionalAtOrigin(rigkit::ecs::CTransform& transform) {
	if (!isIdentityRotation(transform.rotation)) {
		return;
	}
	const float len = glm::length(transform.position);
	if (len < 1e-4f) {
		return;
	}
	const glm::vec3 zAxis = transform.position / len;
	glm::vec3 up(0.f, 1.f, 0.f);
	if (std::fabs(glm::dot(zAxis, up)) > 0.95f) {
		up = glm::vec3(1.f, 0.f, 0.f);
	}
	const glm::vec3 xAxis = glm::normalize(glm::cross(up, zAxis));
	const glm::vec3 yAxis = glm::cross(zAxis, xAxis);
	transform.rotation = glm::normalize(glm::quat_cast(glm::mat3(xAxis, yAxis, zAxis)));
}

} // namespace

void applyContractScenePostPass(MEcs& ecs, std::vector<std::string>& notes) {
	// Convert any foreign 3D root spatial frame (e.g. Blender +Z/+Y, Unreal LH +Z/+X cm cw)
	// into RigKit's native 3D frame (right-handed, +Y up, -Z forward, ccw, metres).
	// Runs after entity-reference resolution so animation tracks know their target entity.
	{
		std::vector<entt::entity> frameRoots;
		for (auto entity : ecs.view<rigkit::ecs::CSpatialFrame>()) {
			const bool parented =
				ecs.hasComponent<rigkit::ecs::CRelationship>(entity) &&
				ecs.getComponent<rigkit::ecs::CRelationship>(entity).parent != entt::null;
			if (!parented) {
				frameRoots.push_back(entity);
			}
		}
		const bool singleFrameRoot = frameRoots.size() == 1;
		for (auto rootEntity : frameRoots) {
			const auto frame = ecs.getComponent<rigkit::ecs::CSpatialFrame>(rootEntity);
			if (frame.space != rigkit::ecs::CSpatialFrame::kSpace3D || !frame.isValid()) {
				continue;
			}
			const std::string targetUnit = unitToMeters(frame.unit) > 0.f ? "m" : frame.unit;
			const auto target = rigkit::ecs::CSpatialFrame::native3D(targetUnit);
			if (frame != target) {
				const int moved =
					convertRootSubtree(ecs, rootEntity, frame, target, singleFrameRoot);
				std::ostringstream note;
				note << "converted 3D frame (" << frame.unit << " "
					 << rigkit::ecs::CSpatialFrame::handedToId(frame.handedness)
					 << " up=" << rigkit::ecs::CSpatialFrame::axisToId(frame.up)
					 << " fwd=" << rigkit::ecs::CSpatialFrame::axisToId(frame.forward) << " "
					 << rigkit::ecs::CSpatialFrame::frontToId(frame.frontFace)
					 << ") to RigKit native 3D (" << moved << " entities)";
				notes.push_back(note.str());
			}
		}
	}

	// Aim unrotated directional lights at the origin (after frame conversion so
	// authored foreign rotations survive intact).
	for (auto entity : ecs.view<rigkit::ecs::CLight, rigkit::ecs::CTransform>()) {
		const auto& L = ecs.getComponent<rigkit::ecs::CLight>(entity);
		if (L.type == rigkit::ecs::CLight::Type::Directional) {
			aimDirectionalAtOrigin(ecs.getComponent<rigkit::ecs::CTransform>(entity));
		}
	}

	// Contract docs often leave camera rotation as identity; host view is local -Z.
	// Web always lookAt(scene). Aim identity cameras at the imported geometry AABB.
	{
		glm::vec3 bmin(0.f);
		glm::vec3 bmax(0.f);
		bool any = false;
		auto expand = [&](const glm::vec3& p) {
			if (!any) {
				bmin = bmax = p;
				any = true;
				return;
			}
			bmin = glm::min(bmin, p);
			bmax = glm::max(bmax, p);
		};
		for (auto entity : ecs.view<rigkit::ecs::CTransform, rigkit::ecs::CMesh>()) {
			const auto& xf = ecs.getComponent<rigkit::ecs::CTransform>(entity);
			const auto& mesh = ecs.getComponent<rigkit::ecs::CMesh>(entity);
			if (mesh.positions.empty()) {
				expand(xf.position);
				continue;
			}
			for (const auto& p : mesh.positions) {
				expand(xf.position + glm::vec3(p) * xf.scale);
			}
		}
		for (auto entity : ecs.view<rigkit::ecs::CTransform>()) {
			const auto bounds = rigkit::ecs::shapeBounds2D(ecs, entity);
			if (!bounds.valid) {
				continue;
			}
			const auto& xf = ecs.getComponent<rigkit::ecs::CTransform>(entity);
			expand(xf.position + glm::vec3(bounds.min, 0.f) * xf.scale);
			expand(xf.position + glm::vec3(bounds.max, 0.f) * xf.scale);
		}
		const glm::vec3 center = any ? (bmin + bmax) * 0.5f : glm::vec3(0.f);

		for (auto entity : ecs.view<rigkit::ecs::CTransform, rigkit::ecs::CCamera>()) {
			auto& cam = ecs.getComponent<rigkit::ecs::CCamera>(entity);
			if (!cam.active) {
				continue;
			}
			auto& xf = ecs.getComponent<rigkit::ecs::CTransform>(entity);
			// Near-identity quat (Contract default) to aim at scene like the web viewer.
			if (std::fabs(xf.rotation.w) < 0.999f) {
				continue;
			}
			glm::vec3 target = center;
			if (cam.projection == rigkit::ecs::CCamera::Projection::Orthographic) {
				target = {xf.position.x, xf.position.y, center.z};
			}
			if (glm::length(xf.position - target) < 1e-3f) {
				target = xf.position + glm::vec3(0.f, 0.f, -1.f);
			}
			rig::lookAt(xf, xf.position, target);
			notes.push_back("camera aimed at scene (identity rotation to lookAt)");
		}
	}
}

} // namespace project
} // namespace rigkit
