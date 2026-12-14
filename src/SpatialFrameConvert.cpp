#include "SpatialFrameConvert.h"

#include "ecs/MEcs.h"
#include "CCamera.h"
#include "CLight.h"
#include "CMesh.h"
#include "CNurbsSurface.h"
#include "CPath3d.h"
#include "CRelationship.h"
#include "CSpline3d.h"
#include "CTransform.h"
#include "ComponentSerializerRegistry.h"
#include "MeshFaces.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <vector>

namespace rigkit {
namespace project {

float unitToMeters(const std::string& unit) {
	if (unit == "m") {
		return 1.f;
	}
	if (unit == "cm") {
		return 0.01f;
	}
	if (unit == "mm") {
		return 0.001f;
	}
	if (unit == "in") {
		return 0.0254f;
	}
	if (unit == "pt") {
		return 0.0254f / 72.f;
	}
	if (unit == "ft") {
		return 0.3048f;
	}
	return 0.f;
}

glm::mat3 frameBasisMatrix(const ecs::CSpatialFrame& frame) {
	const glm::vec3 u = ecs::CSpatialFrame::axisToVec3(frame.up);
	if (frame.space == ecs::CSpatialFrame::kSpace2D) {
		const glm::vec3 r = ecs::CSpatialFrame::axisToVec3(frame.right);
		const glm::vec3 f = glm::cross(r, u);
		return glm::mat3(r, u, f);
	}
	const glm::vec3 f = ecs::CSpatialFrame::axisToVec3(frame.forward);
	const glm::vec3 r = (frame.handedness == ecs::CSpatialFrame::kHandedRight) ? glm::cross(f, u)
																			   : glm::cross(u, f);
	return glm::mat3(r, u, f);
}

SpatialFrameConversion makeFrameConversion(const ecs::CSpatialFrame& from,
										   const ecs::CSpatialFrame& to) {
	SpatialFrameConversion conv;
	if (!from.isValid() || !to.isValid()) {
		return conv;
	}
	const glm::mat3 bFrom = frameBasisMatrix(from);
	const glm::mat3 bTo = frameBasisMatrix(to);
	conv.basisChange = bTo * glm::transpose(bFrom);
	for (int c = 0; c < 3; ++c) {
		for (int r = 0; r < 3; ++r) {
			conv.absBasisChange[c][r] = std::fabs(conv.basisChange[c][r]);
		}
	}
	conv.det = glm::determinant(conv.basisChange) >= 0.f ? 1.f : -1.f;

	const float fromM = unitToMeters(from.unit);
	const float toM = unitToMeters(to.unit);
	conv.scale = (fromM > 0.f && toM > 0.f) ? (fromM / toM) : 1.f;
	conv.flipWinding = (from.frontFace != to.frontFace);

	bool matIsIdentity = true;
	for (int c = 0; c < 3; ++c) {
		for (int r = 0; r < 3; ++r) {
			const float expected = (c == r) ? 1.f : 0.f;
			if (std::fabs(conv.basisChange[c][r] - expected) > 1e-4f) {
				matIsIdentity = false;
			}
		}
	}
	conv.identity = matIsIdentity && std::fabs(conv.scale - 1.f) < 1e-5f && !conv.flipWinding;
	return conv;
}

glm::vec3 SpatialFrameConversion::normal(const glm::vec3& n) const {
	const glm::vec3 out = basisChange * n;
	const float len = glm::length(out);
	return len > 1e-6f ? (out / len) : out;
}

glm::quat SpatialFrameConversion::rotation(const glm::quat& q) const {
	const glm::vec3 v = det * (basisChange * glm::vec3(q.x, q.y, q.z));
	return glm::normalize(glm::quat(q.w, v.x, v.y, v.z));
}

glm::mat4 SpatialFrameConversion::inverseBind(const glm::mat4& m) const {
	const glm::mat3 rot3(m);
	const glm::mat3 newRot3 = basisChange * rot3 * glm::transpose(basisChange);
	glm::mat4 out(1.f);
	for (int c = 0; c < 3; ++c) {
		for (int r = 0; r < 3; ++r) {
			out[c][r] = newRot3[c][r];
		}
	}
	const glm::vec3 t(m[3][0], m[3][1], m[3][2]);
	const glm::vec3 newT = scale * (basisChange * t);
	out[3][0] = newT.x;
	out[3][1] = newT.y;
	out[3][2] = newT.z;
	return out;
}

void SpatialFrameConversion::applyTransform(ecs::CTransform& xf) const {
	if (identity) {
		return;
	}
	xf.position = point(xf.position);
	xf.setRotationQuat(rotation(xf.rotation));
	xf.scale = scaleVec(xf.scale);
}

void SpatialFrameConversion::applyMesh(ecs::CMesh& mesh) const {
	if (identity) {
		return;
	}
	for (auto& p : mesh.positions) {
		p = point(p);
	}
	for (auto& n : mesh.normals) {
		n = normal(n);
	}
	for (auto& t : mesh.tangents) {
		const glm::vec3 dir = normal({t.x, t.y, t.z});
		t.x = dir.x;
		t.y = dir.y;
		t.z = dir.z;
		// Handedness flips with an odd basis change.
		t.w *= det;
	}
	if (flipWinding) {
		if (!mesh.loopSizes.empty()) {
			size_t offset = 0;
			for (uint32_t sz : mesh.loopSizes) {
				if (sz >= 3 && offset + sz <= mesh.loops.size()) {
					std::reverse(mesh.loops.begin() + static_cast<ptrdiff_t>(offset + 1),
								 mesh.loops.begin() + static_cast<ptrdiff_t>(offset + sz));
				}
				offset += sz;
			}
			ecs::meshTriangulate(mesh);
		} else if (mesh.mode == ecs::CMesh::Mode::Triangles) {
			if (!mesh.indices.empty()) {
				for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
					std::swap(mesh.indices[i + 1], mesh.indices[i + 2]);
				}
			} else if (mesh.positions.size() >= 3) {
				for (size_t i = 0; i + 2 < mesh.positions.size(); i += 3) {
					std::swap(mesh.positions[i + 1], mesh.positions[i + 2]);
					if (i + 2 < mesh.normals.size()) {
						std::swap(mesh.normals[i + 1], mesh.normals[i + 2]);
					}
					if (i + 2 < mesh.texcoords.size()) {
						std::swap(mesh.texcoords[i + 1], mesh.texcoords[i + 2]);
					}
					if (i + 2 < mesh.tangents.size()) {
						std::swap(mesh.tangents[i + 1], mesh.tangents[i + 2]);
					}
				}
			}
		}
		for (auto& t : mesh.tangents) {
			t.w = -t.w;
		}
	}
	++mesh.revision;
}

namespace {

entt::entity rootOf(MEcs& ecs, entt::entity e) {
	entt::entity cur = e;
	int guard = 0;
	while (cur != entt::null && guard++ < 128) {
		if (!ecs.hasComponent<ecs::CRelationship>(cur)) {
			return cur;
		}
		const entt::entity parent = ecs.getComponent<ecs::CRelationship>(cur).parent;
		if (parent == entt::null) {
			return cur;
		}
		cur = parent;
	}
	return cur;
}

} // namespace

int convertRootSubtree(MEcs& ecs, entt::entity root, const ecs::CSpatialFrame& from,
					   const ecs::CSpatialFrame& to, bool includeUnparented) {
	const SpatialFrameConversion conv = makeFrameConversion(from, to);
	if (conv.identity) {
		return 0;
	}

	std::vector<entt::entity> members;
	for (entt::entity e : ecs.getAllEntities()) {
		const entt::entity top = rootOf(ecs, e);
		if (top == root || (includeUnparented && !ecs.hasComponent<ecs::CSpatialFrame>(top))) {
			members.push_back(e);
		}
	}

	for (entt::entity e : members) {
		if (ecs.hasComponent<ecs::CTransform>(e)) {
			conv.applyTransform(ecs.getComponent<ecs::CTransform>(e));
		}
		if (ecs.hasComponent<ecs::CMesh>(e)) {
			conv.applyMesh(ecs.getComponent<ecs::CMesh>(e));
		}
		if (ecs.hasComponent<ecs::CSpline3d>(e)) {
			auto& sp = ecs.getComponent<ecs::CSpline3d>(e);
			for (auto& p : sp.controlPoints) {
				p = conv.point(p);
			}
			for (auto& p : sp.fitPoints) {
				p = conv.point(p);
			}
		}
		if (ecs.hasComponent<ecs::CNurbsSurface>(e)) {
			auto& n = ecs.getComponent<ecs::CNurbsSurface>(e);
			for (auto& p : n.controlPoints) {
				p = conv.point(p);
			}
		}
		if (ecs.hasComponent<ecs::CPath3d>(e)) {
			auto& path = ecs.getComponent<ecs::CPath3d>(e);
			for (auto& cmd : path.commands) {
				cmd.p = conv.point(cmd.p);
				cmd.c1 = conv.point(cmd.c1);
				cmd.c2 = conv.point(cmd.c2);
			}
		}
		if (ecs.hasComponent<ecs::CLight>(e) && conv.scale != 1.f) {
			auto& light = ecs.getComponent<ecs::CLight>(e);
			if (light.range > 0.f) {
				light.range *= conv.scale;
			}
		}
		if (ecs.hasComponent<ecs::CCamera>(e) && conv.scale != 1.f) {
			auto& cam = ecs.getComponent<ecs::CCamera>(e);
			cam.nearClip *= conv.scale;
			cam.farClip *= conv.scale;
			cam.orthoHeight *= conv.scale;
		}
	}

	{
		std::unordered_set<entt::entity> memberSet(members.begin(), members.end());
		ecs.serializers().applySpatialFrameConversion(ecs.registry(), memberSet, conv);
	}

	ecs.registry().emplace_or_replace<ecs::CSpatialFrame>(root, to);
	return static_cast<int>(members.size());
}

} // namespace project
} // namespace rigkit
