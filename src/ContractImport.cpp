#include "ContractImport.h"

#include "core/TypeJson.h"
#include "core/json.h"
#include "ecs/MEcs.h"
#include "ecs/PropertyReflection.h"
#include "CAnchor.h"
#include "CArc.h"
#include "CCamera.h"
#include "CCode.h"
#include "CDrawStyle.h"
#include "CEllipse.h"
#include "CLight.h"
#include "CLine.h"
#include "CMesh.h"
#include "CNurbsSurface.h"
#include "CPage.h"
#include "CPalette.h"
#include "CPath.h"
#include "CPolygon.h"
#include "CText.h"
#include "CRectangle.h"
#include "CRegularPolygon.h"
#include "CInstance.h"
#include "CRelationship.h"
#include "CRenderEnvironment.h"
#include "CRenderMaterial.h"
#include "CRing.h"
#include "CSelectable.h"
#include "CSpatialFrame.h"
#include "CSpline.h"
#include "CSpline3d.h"
#include "CStar.h"
#include "CTransform.h"
#include "CUiPanel.h"
#include "EntityProperty.h"
#include "FaceInsets.h"
#include "MeshFaces.h"
#include "PrimitiveBounds.h"
#include "EntityIdRemap.h"
#include "ProjectJson.h"
#include "SpatialFrameConvert.h"
#include "rig/create.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <optional>
#include <spdlog/spdlog.h>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace rigkit {
namespace project {

namespace {

using json = nlohmann::json;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

json loadFile(const std::string& path, std::string& error) {
	std::ifstream in(path);
	if (!in) {
		error = "could not open file";
		return {};
	}
	try {
		json j;
		in >> j;
		return j;
	} catch (const std::exception& e) {
		error = e.what();
		return {};
	}
}

rigkit::ecs::CDrawStyle styleFrom(const json& comps) {
	rigkit::ecs::CDrawStyle style;
	style.hasFill = false;
	style.hasStroke = false;
	style.strokeWidth = 1.f;
	if (!comps.contains("rig.paint.fill_stroke")) {
		return style;
	}
	const auto& p = comps["rig.paint.fill_stroke"];
	const bool hasFillField = p.contains("fillRgba");
	const bool hasStrokeField = p.contains("strokeRgba");
	style.hasFill = p.value("hasFill", hasFillField);
	style.hasStroke = p.value("hasStroke", hasStrokeField);
	if (hasFillField) {
		const glm::vec4 fill = rgbaFromJson(p["fillRgba"]);
		style.fillR = fill.r;
		style.fillG = fill.g;
		style.fillB = fill.b;
		style.fillA = fill.a;
	}
	if (hasStrokeField) {
		const glm::vec4 stroke = rgbaFromJson(p["strokeRgba"]);
		style.strokeR = stroke.r;
		style.strokeG = stroke.g;
		style.strokeB = stroke.b;
		style.strokeA = stroke.a;
	}
	style.strokeWidth = p.value("strokeWidth", 1.f);
	return style;
}

void applyTransform(rigkit::ecs::CTransform& t, const json& comps) {
	if (!comps.contains("rig.spatial.transform")) {
		return;
	}
	const auto& tr = comps["rig.spatial.transform"];
	if (tr.contains("position")) {
		t.position = vec3FromJson(tr["position"]);
	}
	if (tr.contains("scale")) {
		t.scale = vec3FromJson(tr["scale"], {1.f, 1.f, 1.f});
	}
	if (tr.contains("rotation")) {
		t.setRotationQuat(quatFromJson(tr["rotation"]));
	}
}

rigkit::ecs::CSpatialFrame parseSpatialFrame(const json& fj) {
	rigkit::ecs::CSpatialFrame f;
	if (fj.contains("space") && fj["space"].is_string()) {
		f.space = rigkit::ecs::CSpatialFrame::spaceFromId(fj["space"].get<std::string>());
	}
	if (fj.contains("unit") && fj["unit"].is_string()) {
		f.unit = fj["unit"].get<std::string>();
	}
	if (fj.contains("up") && fj["up"].is_string()) {
		f.up = rigkit::ecs::CSpatialFrame::axisFromId(fj["up"].get<std::string>());
	}
	if (fj.contains("right") && fj["right"].is_string()) {
		f.right = rigkit::ecs::CSpatialFrame::axisFromId(fj["right"].get<std::string>());
	}
	if (fj.contains("forward") && fj["forward"].is_string()) {
		f.forward = rigkit::ecs::CSpatialFrame::axisFromId(fj["forward"].get<std::string>());
	}
	if (fj.contains("handedness") && fj["handedness"].is_string()) {
		f.handedness = rigkit::ecs::CSpatialFrame::handedFromId(fj["handedness"].get<std::string>());
	}
	if (fj.contains("frontFace") && fj["frontFace"].is_string()) {
		f.frontFace = rigkit::ecs::CSpatialFrame::frontFromId(fj["frontFace"].get<std::string>());
	}
	return f;
}

rigkit::ecs::CMesh meshFromPoints2(const std::vector<glm::vec2>& pts, bool closed) {
	rigkit::ecs::CMesh mesh;
	if (pts.size() < 2) {
		return mesh;
	}
	if (!closed || pts.size() < 3) {
		mesh.mode = rigkit::ecs::CMesh::Mode::LineStrip;
		for (const auto& p : pts) {
			mesh.positions.emplace_back(p.x, p.y, 0.f);
		}
		return mesh;
	}
	// Fan triangulation around centroid for filled stills.
	mesh.mode = rigkit::ecs::CMesh::Mode::Triangles;
	glm::vec2 c{0.f, 0.f};
	for (const auto& p : pts) {
		c += p;
	}
	c /= static_cast<float>(pts.size());
	const uint32_t center = 0;
	mesh.positions.emplace_back(c.x, c.y, 0.f);
	for (const auto& p : pts) {
		mesh.positions.emplace_back(p.x, p.y, 0.f);
	}
	const uint32_t n = static_cast<uint32_t>(pts.size());
	for (uint32_t i = 0; i < n; ++i) {
		const uint32_t a = 1 + i;
		const uint32_t b = 1 + ((i + 1) % n);
		mesh.indices.push_back(center);
		mesh.indices.push_back(a);
		mesh.indices.push_back(b);
	}
	return mesh;
}

rigkit::ecs::CMesh meshFromContract(const json& meshJson) {
	rigkit::ecs::CMesh mesh;
	const std::string mode = meshJson.value("mode", "triangles");
	if (mode == "lines") {
		mesh.mode = rigkit::ecs::CMesh::Mode::Lines;
	} else if (mode == "line-strip") {
		mesh.mode = rigkit::ecs::CMesh::Mode::LineStrip;
	} else {
		mesh.mode = rigkit::ecs::CMesh::Mode::Triangles;
	}

	const auto& positions = meshJson["positions"];
	if (positions.is_array() && !positions.empty()) {
		if (positions[0].is_number()) {
			for (size_t i = 0; i + 2 < positions.size(); i += 3) {
				mesh.positions.emplace_back(positions[i].get<float>(),
											positions[i + 1].get<float>(),
											positions[i + 2].get<float>());
			}
		} else {
			for (const auto& v : positions) {
				mesh.positions.push_back(vec3FromJson(v));
			}
		}
	}
	if (meshJson.contains("indices") && meshJson["indices"].is_array()) {
		for (const auto& i : meshJson["indices"]) {
			mesh.indices.push_back(i.get<uint32_t>());
		}
	}
	if (meshJson.contains("loops") && meshJson["loops"].is_array()) {
		for (const auto& i : meshJson["loops"]) {
			mesh.loops.push_back(i.get<uint32_t>());
		}
	}
	if (meshJson.contains("loopSizes") && meshJson["loopSizes"].is_array()) {
		for (const auto& i : meshJson["loopSizes"]) {
			mesh.loopSizes.push_back(i.get<uint32_t>());
		}
	}
	if (meshJson.contains("faceColors") && meshJson["faceColors"].is_array()) {
		for (const auto& c : meshJson["faceColors"]) {
			if (c.is_array() && c.size() >= 3) {
				mesh.faceColors.push_back(rgbaFromJson(c));
			}
		}
	}
	if (!mesh.loopSizes.empty()) {
		rigkit::ecs::meshTriangulate(mesh);
	} else {
		rigkit::ecs::meshFinishFaces(mesh);
	}
	return mesh;
}

const std::unordered_set<std::string> kKnown = {
	"rig.meta.named",
	"rig.spatial.transform",
	"rig.spatial.frame",
	"rig.spatial.relationship",
	"rig.spatial.anchor",
	"rig.spatial.camera",
	"rig.spatial.group",
	"rig.spatial.layer",
	"rig.spatial.vertex",
	"rig.render.visibility",
	"rig.interact.selectable",
	"rig.paint.fill_stroke",
	"rig.geometry.rectangle",
	"rig.geometry.ellipse",
	"rig.geometry.line",
	"rig.geometry.polygon",
	"rig.geometry.regular_polygon",
	"rig.geometry.star",
	"rig.geometry.arc",
	"rig.geometry.spline",
	"rig.geometry.spline3d",
	"rig.geometry.nurbs_surface",
	"rig.geometry.ring",
	"rig.geometry.path",
	"rig.geometry.mesh",
	"rig.cad.cuboid",
	"rig.cad.cylinder",
	"rig.cad.sphere",
	"rig.cad.extrude",
	"rig.cad.revolve",
	"rig.cad.boolean",
	"rig.cad.fillet",
	"rig.cad.chamfer",
	"rig.cad.dimension",
	"rig.mod.lfo",
	"rig.mod.binding",
	"rig.anim.tween",
	"rig.anim.skeleton",
	"rig.anim.bind",
	"rig.anim.skin",
	"rig.anim.clip",
	"rig.anim.track",
	"rig.music.clock",
	"rig.music.transport",
	"rig.paint.solid",
	"rig.ui.panel",
	"rig.ui.group",
	"rig.ui.control",
	"rig.ui.action",
	"rig.render.material",
	"rig.render.environment",
	"rig.render.light",
	"rig.media.code",
	"rig.layout.page",
	"rig.layout.master",
	"rig.layout.applied_master",
	"rig.layout.facing",
	"rig.layout.chrome",
	"rig.layout.paragraph_style",
	"rig.layout.character_style",
	"rig.layout.frame_chain",
	"rig.layout.layer",
	"rig.layout.layer_ref",
	"rig.layout.grid",
	"rig.layout.section",
	"rig.layout.text_frame",
	"rig.layout.table_style",
	"rig.story.flow",
	"rig.story.paragraph",
	"rig.story.paragraph_style",
	"rig.story.character_style",
	"rig.story.image",
	"rig.story.table",
	"rig.pixel.palette",
	"rig.media.text",
	"rig.media.text_path",
	"rig.media.font_face",
	"rig.spatial.instance",
	"rig.paint.stroke_style",
	"rig.paint.order",
	"rig.paint.clip",
	"rig.paint.mask",
	"rig.paint.markers",
	"rig.paint.marker",
	"rig.paint.pattern",
	"rig.paint.filter",
	"rig.paint.filter_step",
	"rig.font.face",
	"rig.font.layer",
	"rig.font.glyph",
	"rig.font.component",
	"rig.font.anchor",
	"rig.font.kern",
	"rig.font.group",
	"rig.font.axis",
	"rig.font.avar",
	"rig.font.cell",
	"rig.media.asset_ref",
	"rig.meta.named",
	"rig.anim.curve",
	"x.rigkit.layer_visible",
	"x.rigkit.stroke_style",
	"x.rigkit.light_shading",
	"x.rigkit.palette_shade",
	"x.rigkit.swatch_library",
};

/// Any geometry schema at all - the paint-only fallback must not fire when the
/// entity already carries something drawable.
bool hasGeometry(const json& comps) {
	for (auto it = comps.begin(); it != comps.end(); ++it) {
		if (it.key().rfind("rig.geometry.", 0) == 0 ||
			(it.key().rfind("rig.cad.", 0) == 0 && it.key() != "rig.cad.dimension")) {
			return true;
		}
	}
	return false;
}

bool importSplineAndNurbs(rigkit::MEcs& ecs, entt::entity entity, const json& comps) {
	bool wrote = false;
	if (comps.contains("rig.geometry.spline3d")) {
		const auto& sp = comps["rig.geometry.spline3d"];
		rigkit::ecs::CSpline3d shape;
		shape.degree = sp.value("degree", 3);
		shape.closed = sp.value("closed", false);
		if (sp.contains("controlPoints") && sp["controlPoints"].is_array()) {
			for (const auto& p : sp["controlPoints"]) {
				shape.controlPoints.push_back(vec3FromJson(p));
			}
		}
		if (sp.contains("knots") && sp["knots"].is_array()) {
			for (const auto& k : sp["knots"]) {
				shape.knots.push_back(k.get<float>());
			}
		}
		if (sp.contains("weights") && sp["weights"].is_array()) {
			for (const auto& w : sp["weights"]) {
				shape.weights.push_back(w.get<float>());
			}
		}
		if (sp.contains("fitPoints") && sp["fitPoints"].is_array()) {
			for (const auto& p : sp["fitPoints"]) {
				shape.fitPoints.push_back(vec3FromJson(p));
			}
		}
		ecs.addComponent(entity, std::move(shape));
		wrote = true;
	}
	if (comps.contains("rig.geometry.nurbs_surface")) {
		const auto& n = comps["rig.geometry.nurbs_surface"];
		rigkit::ecs::CNurbsSurface s;
		s.degreeU = n.value("degreeU", 3);
		s.degreeV = n.value("degreeV", 3);
		s.countU = n.value("countU", 0);
		s.countV = n.value("countV", 0);
		s.closedU = n.value("closedU", false);
		s.closedV = n.value("closedV", false);
		if (n.contains("controlPoints") && n["controlPoints"].is_array()) {
			for (const auto& p : n["controlPoints"]) {
				s.controlPoints.push_back(vec3FromJson(p));
			}
		}
		if (n.contains("knotsU") && n["knotsU"].is_array()) {
			for (const auto& k : n["knotsU"]) {
				s.knotsU.push_back(k.get<float>());
			}
		}
		if (n.contains("knotsV") && n["knotsV"].is_array()) {
			for (const auto& k : n["knotsV"]) {
				s.knotsV.push_back(k.get<float>());
			}
		}
		if (n.contains("weights") && n["weights"].is_array()) {
			for (const auto& w : n["weights"]) {
				s.weights.push_back(w.get<float>());
			}
		}
		ecs.addComponent(entity, std::move(s));
		wrote = true;
	}
	return wrote;
}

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

void readPageEdges(const json& j, const char* key, float& top, float& right, float& bottom,
				   float& left, float& zFloor, float& zCeiling) {
	if (!j.contains(key)) {
		return;
	}
	FaceInsets in;
	if (!expandFaceInsets(j[key], in)) {
		return;
	}
	top = in.top;
	right = in.right;
	bottom = in.bottom;
	left = in.left;
	zFloor = in.floor;
	zCeiling = in.ceiling;
}

void readRenderMaterial(const json& comps, rigkit::ecs::CRenderMaterial& out, std::string& albedoId) {
	out = {};
	albedoId.clear();
	if (!comps.contains("rig.render.material") || !comps["rig.render.material"].is_object()) {
		return;
	}
	const auto& m = comps["rig.render.material"];
	if (m.contains("albedoRgb") && m["albedoRgb"].is_array() && m["albedoRgb"].size() >= 3) {
		const glm::vec3 albedo = rgbFromJson(m["albedoRgb"]);
		out.albedoR = albedo.r;
		out.albedoG = albedo.g;
		out.albedoB = albedo.b;
	}
	if (m.contains("metallic") && m["metallic"].is_number()) {
		out.metallic = m["metallic"].get<float>();
	}
	if (m.contains("roughness") && m["roughness"].is_number()) {
		out.roughness = m["roughness"].get<float>();
	}
	if (m.contains("emissive")) {
		const glm::vec3 emissive = rgbFromJson(m["emissive"]);
		out.emissiveR = emissive.r;
		out.emissiveG = emissive.g;
		out.emissiveB = emissive.b;
	}
	if (m.contains("albedoMap") && m["albedoMap"].is_string()) {
		albedoId = m["albedoMap"].get<std::string>();
	}
}

void attachRenderEnvironment(rigkit::MEcs& ecs, entt::entity entity, const json& comps,
							  std::vector<std::pair<entt::entity, std::string>>& pendingHdri) {
	if (!comps.contains("rig.render.environment") || !comps["rig.render.environment"].is_object()) {
		return;
	}
	const auto& envJson = comps["rig.render.environment"];
	rigkit::ecs::CRenderEnvironment env;
	if (ecs.hasComponent<rigkit::ecs::CRenderEnvironment>(entity)) {
		env = ecs.getComponent<rigkit::ecs::CRenderEnvironment>(entity);
	}
	env.intensity = envJson.value("intensity", 1.f);
	if (ecs.hasComponent<rigkit::ecs::CRenderEnvironment>(entity)) {
		ecs.getComponent<rigkit::ecs::CRenderEnvironment>(entity) = env;
	} else {
		ecs.addComponent(entity, env);
	}
	if (envJson.contains("hdri") && envJson["hdri"].is_string()) {
		const auto id = envJson["hdri"].get<std::string>();
		if (!id.empty()) {
			pendingHdri.emplace_back(entity, id);
		}
	}
}

void attachRenderMaterial(rigkit::MEcs& ecs, entt::entity entity, const json& comps,
						  std::vector<std::pair<entt::entity, std::string>>& pendingAlbedo) {
	if (!comps.contains("rig.render.material")) {
		return;
	}
	rigkit::ecs::CRenderMaterial material;
	std::string albedoId;
	readRenderMaterial(comps, material, albedoId);
	if (ecs.hasComponent<rigkit::ecs::CRenderMaterial>(entity)) {
		ecs.getComponent<rigkit::ecs::CRenderMaterial>(entity) = material;
	} else {
		ecs.addComponent(entity, material);
	}
	if (!albedoId.empty()) {
		pendingAlbedo.emplace_back(entity, albedoId);
	}
}

void applyMaterialAlbedo(rigkit::ecs::CDrawStyle& style, const json& comps) {
	if (!comps.contains("rig.render.material")) {
		return;
	}
	const auto& m = comps["rig.render.material"];
	if (!m.contains("albedoRgb") || !m["albedoRgb"].is_array() || m["albedoRgb"].size() < 3) {
		return;
	}
	const glm::vec3 albedo = rgbFromJson(m["albedoRgb"]);
	style.hasFill = true;
	style.fillR = albedo.r;
	style.fillG = albedo.g;
	style.fillB = albedo.b;
	style.fillA = 1.f;
	if (m.contains("emissive")) {
		const glm::vec3 em = rgbFromJson(m["emissive"]);
		style.fillR = std::min(1.f, style.fillR + em.r);
		style.fillG = std::min(1.f, style.fillG + em.g);
		style.fillB = std::min(1.f, style.fillB + em.b);
	}
	style.hasStroke = false;
}

entt::entity resolveEntity(const ContractImportResult& doc, const std::string& entityId) {
	auto it = doc.entities.find(entityId);
	if (it == doc.entities.end()) {
		return entt::null;
	}
	return it->second;
}

ContractImportResult importContractJsonImpl(rigkit::MEcs& ecs, const std::string& jsonText,
											const std::string& sourceLabel,
											const ComponentSerializerRegistry* codecs) {
	ContractImportResult result;
	json root;
	try {
		root = json::parse(jsonText);
	} catch (const std::exception& e) {
		result.error = e.what();
		return result;
	}

	if (!root.contains("rig")) {
		result.error = "missing required \"rig\" version field";
		return result;
	}

	ecs.clear();
	// Registry ctx survives clear(); wipe staged layout/story refs from any
	// prior incomplete load on this ECS before deserialize appends again.
	if (codecs) {
		codecs->clearContractEntityStaging(ecs.registry());
	}
	result.title = root.value("document", json::object())
					   .value("title", sourceLabel.empty() ? "Rig document" : sourceLabel);
	result.language = root.value("document", json::object()).value("language", "");

	if (!root.contains("entities") || !root["entities"].is_array()) {
		result.ok = true;
		return result;
	}

	std::unordered_map<std::string, entt::entity> idMap;
	struct PendingParent {
		entt::entity entity{entt::null};
		std::string parentId;
		int order = 0;
	};
	std::vector<PendingParent> pendingParents;
	std::vector<std::pair<entt::entity, std::string>> pendingAlbedo;
	std::vector<std::pair<entt::entity, std::string>> pendingHdri;
	std::vector<std::pair<entt::entity, std::string>> pendingInstances;

	// A host with a rig.paint.solid codec keeps paint-only entities as data
	// (table inks, swatches). The LED-ellipse presentation below is only for
	// hosts that would otherwise show nothing.
	bool hostSpeaksPaint = false;
	if (codecs) {
		for (const auto& ser : codecs->serializers()) {
			if (ser.schemaId == "rig.paint.solid") {
				hostSpeaksPaint = true;
				break;
			}
		}
	}

	for (const auto& ent : root["entities"]) {
		const std::string id = ent.value("id", "");
		const json comps = ent.value("components", json::object());

		for (auto it = comps.begin(); it != comps.end(); ++it) {
			if (!kKnown.count(it.key())) {
				result.skipped.push_back(it.key());
			}
		}

		// Hidden entities still import: present honours `rig.render.visibility`.
		// Dropping them here made Blender guides and linked-hide flags disappear.

		std::string name = id;
		if (comps.contains("rig.meta.named")) {
			name = comps["rig.meta.named"].value("name", id);
		}

		auto entity = ecs.createEntity(name);
		if (!id.empty()) {
			idMap[id] = entity;
			result.entities[id] = entity;
		}
		++result.entityCount;

		if (!codecs) {
			if (comps.contains("rig.layout.page")) {
				const auto& p = comps["rig.layout.page"];
				rigkit::ecs::CPage page;
				page.name = name;
				page.index = p.value("index", page.index);
				page.unit = p.value("unit", page.unit);
				page.width = p.value("width", page.width);
				page.height = p.value("height", page.height);
				readPageEdges(p, "margins", page.marginTop, page.marginRight, page.marginBottom,
							  page.marginLeft, page.marginFloor, page.marginCeiling);
				readPageEdges(p, "bleed", page.bleedTop, page.bleedRight, page.bleedBottom,
							  page.bleedLeft, page.bleedFloor, page.bleedCeiling);
				readPageEdges(p, "slug", page.slugTop, page.slugRight, page.slugBottom,
							  page.slugLeft, page.slugFloor, page.slugCeiling);
				page.keepWithNext = p.value("keepWithNext", false);
				ecs.addComponent(entity, page);
			}

			if (comps.contains("rig.spatial.anchor")) {
				const auto& aj = comps["rig.spatial.anchor"];
				rigkit::ecs::CAnchor a;
				if (aj.contains("point") && aj["point"].is_string()) {
					a.point = rigkit::ecs::CAnchor::pointFromId(aj["point"].get<std::string>());
				}
				if (aj.contains("height") && aj["height"].is_string()) {
					a.height = rigkit::ecs::CAnchor::heightFromId(aj["height"].get<std::string>());
				}
				if (aj.contains("offset")) {
					a.offset = vec2FromJson(aj["offset"], a.offset);
				}
				ecs.addComponent(entity, a);
			}

			if (comps.contains("rig.spatial.frame") && comps["rig.spatial.frame"].is_object()) {
				ecs.addComponent(entity, parseSpatialFrame(comps["rig.spatial.frame"]));
			}

			if (comps.contains("rig.pixel.palette")) {
				const auto& pal = comps["rig.pixel.palette"];
				rigkit::ecs::CPalette palette = rigkit::ecs::CPalette::default16();
				if (pal.contains("colors") && pal["colors"].is_array()) {
					const size_t n = std::min(pal["colors"].size(),
											  static_cast<size_t>(rigkit::ecs::CPalette::kCount));
					for (size_t i = 0; i < n; ++i) {
						const glm::vec4 c = rgbaFromJson(pal["colors"][i]);
						palette.colors[i] = c;
					}
				}
				ecs.addComponent(entity, palette);
			}
		} // !codecs - POD blobs come from applyDeserializers when a registry is passed

		if (comps.contains("rig.ui.panel")) {
			const auto& p = comps["rig.ui.panel"];
			ContractImportResult::Panel panel;
			panel.id = id;
			panel.name = name;
			panel.role = p.value("role", "");
			panel.surface = p.value("surface", "tool");
			panel.order = p.value("order", 0);
			panel.visible = p.value("visible", true);
			panel.preferredWidth = p.value("preferredWidth", 320.f);
			panel.preferredHeight = p.value("preferredHeight", 240.f);
			result.panels.push_back(panel);
		}
		if (comps.contains("rig.ui.group")) {
			const auto& g = comps["rig.ui.group"];
			ContractImportResult::Group group;
			group.id = id;
			group.name = name;
			group.panel = g.value("panel", "");
			if (g.contains("parent") && g["parent"].is_string()) {
				group.parent = g["parent"].get<std::string>();
			}
			group.order = g.value("order", 0);
			group.orientation = g.value("orientation", "vertical");
			group.collapsed = g.value("collapsed", false);
			result.groups.push_back(group);
		}
		if (comps.contains("rig.ui.control")) {
			const auto& c = comps["rig.ui.control"];
			ContractImportResult::Control ctrl;
			ctrl.id = id;
			ctrl.name = name;
			ctrl.panel = c.value("panel", "");
			if (c.contains("group") && c["group"].is_string()) {
				ctrl.group = c["group"].get<std::string>();
			}
			ctrl.order = c.value("order", 0);
			ctrl.target = c.value("target", "");
			ctrl.propertyKey = c.value("propertyKey", "");
			ctrl.type = c.value("type", "float");
			if (c.contains("min")) {
				ctrl.min = c["min"].get<float>();
			}
			if (c.contains("max")) {
				ctrl.max = c["max"].get<float>();
			}
			if (c.contains("step")) {
				ctrl.step = c["step"].get<float>();
			}
			ctrl.enabled = c.value("enabled", true);
			ctrl.readOnly = c.value("readOnly", false);
			ctrl.widget = c.value("widget", "auto");
			if (c.contains("options") && c["options"].is_array()) {
				for (const auto& opt : c["options"]) {
					if (opt.is_string()) {
						ctrl.options.push_back(opt.get<std::string>());
					}
				}
			}
			result.controls.push_back(ctrl);
		}
		if (comps.contains("rig.ui.action")) {
			const auto& a = comps["rig.ui.action"];
			ContractImportResult::Action act;
			act.id = id;
			act.name = name;
			act.panel = a.value("panel", "");
			if (a.contains("group") && a["group"].is_string()) {
				act.group = a["group"].get<std::string>();
			}
			act.order = a.value("order", 0);
			act.actionId = a.value("actionId", "");
			act.enabled = a.value("enabled", true);
			result.actions.push_back(act);
		}

		if (comps.contains("rig.spatial.instance") && comps["rig.spatial.instance"].is_object()) {
			const auto& inst = comps["rig.spatial.instance"];
			if (inst.contains("source") && inst["source"].is_string()) {
				const auto sourceId = inst["source"].get<std::string>();
				if (!sourceId.empty()) {
					pendingInstances.emplace_back(entity, sourceId);
				}
			}
		}

		if (codecs) {
			ordered_json blob = comps;
			codecs->applyDeserializers(ecs.registry(), entity, blob,
									  {"rig.spatial.relationship", "rig.spatial.instance"});
			if (ecs.hasComponent<rigkit::ecs::CPage>(entity)) {
				ecs.getComponent<rigkit::ecs::CPage>(entity).name = name;
			}
			if (ecs.hasComponent<rigkit::ecs::CCode>(entity)) {
				ecs.getComponent<rigkit::ecs::CCode>(entity).name = name;
			}
			if (!ecs.hasComponent<rigkit::ecs::CTransform>(entity)) {
				rigkit::ecs::CTransform transform;
				applyTransform(transform, comps);
				ecs.addComponent(entity, transform);
			}
			if (comps.contains("rig.spatial.relationship")) {
				const auto& rel = comps["rig.spatial.relationship"];
				if (rel.contains("parent") && rel["parent"].is_string()) {
					const auto parentId = rel["parent"].get<std::string>();
					if (!parentId.empty()) {
						pendingParents.push_back({entity, parentId, rel.value("order", 0)});
					}
				}
			}
			if (comps.contains("rig.media.code") && !ecs.hasComponent<rigkit::ecs::CCode>(entity)) {
				const auto& code = comps["rig.media.code"];
				rigkit::ecs::CCode buffer;
				buffer.name = name;
				buffer.text = code.value("text", "");
				buffer.language = code.value("language", "");
				buffer.readOnly = code.value("readOnly", false);
				ecs.addComponent(entity, buffer);
			}

			auto style = styleFrom(comps);
			applyMaterialAlbedo(style, comps);
			attachRenderMaterial(ecs, entity, comps, pendingAlbedo);
			attachRenderEnvironment(ecs, entity, comps, pendingHdri);
			if (comps.contains("rig.paint.solid") && !hasGeometry(comps) && !hostSpeaksPaint) {
				const auto& solid = comps["rig.paint.solid"];
				rigkit::ecs::CEllipse shape;
				shape.rx = 80.f;
				shape.ry = 80.f;
				ecs.addComponent(entity, shape);
				if (solid.contains("rgba") && solid["rgba"].is_array() &&
					solid["rgba"].size() >= 3) {
					const glm::vec4 rgba = rgbaFromJson(solid["rgba"]);
					style.hasFill = true;
					style.fillR = rgba.r;
					style.fillG = rgba.g;
					style.fillB = rgba.b;
					style.fillA = rgba.a;
					style.hasStroke = false;
				}
				if (!comps.contains("rig.spatial.transform")) {
					auto& xf = ecs.getComponent<rigkit::ecs::CTransform>(entity);
					xf.position = {320.f + static_cast<float>(result.geometryCount) * 200.f, 280.f,
								   0.f};
				}
				ecs.addComponent(entity, style);
				++result.geometryCount;
				result.notes.push_back(id + ": paint.solid presented as LED ellipse");
			} else if (hasGeometry(comps)) {
				if (comps.contains("rig.render.material")) {
					auto& d = ecs.registry().get_or_emplace<rigkit::ecs::CDrawStyle>(entity);
					d = style;
				}
				++result.geometryCount;
			}
			if (comps.contains("rig.spatial.frame") && comps["rig.spatial.frame"].is_object() &&
				!ecs.hasComponent<rigkit::ecs::CSpatialFrame>(entity)) {
				ecs.addComponent(entity, parseSpatialFrame(comps["rig.spatial.frame"]));
			}
			continue;
		}

		rigkit::ecs::CTransform transform;
		applyTransform(transform, comps);
		ecs.addComponent(entity, transform);

		if (comps.contains("rig.spatial.relationship")) {
			const auto& rel = comps["rig.spatial.relationship"];
			const auto parentId = rel.value("parent", "");
			if (!parentId.empty()) {
				pendingParents.push_back({entity, parentId, rel.value("order", 0)});
			}
		}

		if (comps.contains("rig.interact.selectable")) {
			rigkit::ecs::CSelectable sel;
			sel.enabled = comps["rig.interact.selectable"].value("enabled", true);
			ecs.addComponent(entity, sel);
		}

		if (comps.contains("rig.spatial.camera")) {
			const auto& cam = comps["rig.spatial.camera"];
			rigkit::ecs::CCamera camera;
			camera.active = cam.value("active", true);
			const std::string proj = cam.value("projection", "perspective");
			camera.projection = (proj == "orthographic")
									? rigkit::ecs::CCamera::Projection::Orthographic
									: rigkit::ecs::CCamera::Projection::Perspective;
			camera.fovYDegrees = cam.value("fovYDegrees", 60.f);
			camera.orthoHeight = cam.value("orthoHeight", 10.f);
			camera.nearClip = cam.value("nearClip", 0.1f);
			camera.farClip = cam.value("farClip", 1000.f);
			camera.aspect = cam.value("aspect", 0.f);
			ecs.addComponent(entity, camera);
		}

		if (comps.contains("rig.media.text") && !ecs.hasComponent<rigkit::ecs::CText>(entity)) {
			const auto& t = comps["rig.media.text"];
			rigkit::ecs::CText text;
			text.text = t.value("text", "");
			text.fontSize = t.value("fontSize", text.fontSize);
			text.tracking = t.value("tracking", text.tracking);
			text.useKerning = t.value("useKerning", text.useKerning);
			text.features = t.value("features", text.features);
			const std::string a = t.value("anchor", std::string("start"));
			text.anchor = a == "middle" ? rigkit::ecs::CText::Anchor::Middle
						  : a == "end"	? rigkit::ecs::CText::Anchor::End
										: rigkit::ecs::CText::Anchor::Start;
			ecs.addComponent(entity, std::move(text));
		}

		if (comps.contains("rig.media.code")) {
			const auto& code = comps["rig.media.code"];
			rigkit::ecs::CCode buffer;
			buffer.name = name;
			buffer.text = code.value("text", "");
			buffer.language = code.value("language", "");
			buffer.readOnly = code.value("readOnly", false);
			ecs.addComponent(entity, buffer);
		}

		auto style = styleFrom(comps);
		applyMaterialAlbedo(style, comps);
		attachRenderMaterial(ecs, entity, comps, pendingAlbedo);
		attachRenderEnvironment(ecs, entity, comps, pendingHdri);
		bool wroteGeometry = false;

		if (comps.contains("rig.render.light")) {
			const auto& light = comps["rig.render.light"];
			rigkit::ecs::CLight L;
			L.enabled = light.value("enabled", true);
			const std::string type = light.value("type", "directional");
			if (type == "point") {
				L.type = rigkit::ecs::CLight::Type::Point;
			} else if (type == "spot") {
				L.type = rigkit::ecs::CLight::Type::Spot;
			} else {
				L.type = rigkit::ecs::CLight::Type::Directional;
			}
			if (light.contains("rgb")) {
				const glm::vec3 rgb = rgbFromJson(light["rgb"], {L.colorR, L.colorG, L.colorB});
				L.colorR = rgb.r;
				L.colorG = rgb.g;
				L.colorB = rgb.b;
			}
			L.intensity = light.value("intensity", 1.f);
			L.ambient = light.value("ambient", 0.35f);
			// Contract / web path is smooth shade; Kit default banded is for palette look.
			L.banded = light.value("banded", false);
			L.dither = light.value("dither", false);
			L.range = light.value("range", L.range);
			L.innerConeDegrees = light.value("innerConeDegrees", L.innerConeDegrees);
			L.outerConeDegrees = light.value("outerConeDegrees", L.outerConeDegrees);
			ecs.addComponent(entity, L);
		}

		// Paint-only docs: synthesize an LED ellipse so the desktop window isn't blank.
		if (comps.contains("rig.paint.solid") && !hasGeometry(comps)) {
			const auto& solid = comps["rig.paint.solid"];
			rigkit::ecs::CEllipse shape;
			shape.rx = 80.f;
			shape.ry = 80.f;
			ecs.addComponent(entity, shape);
			if (solid.contains("rgba") && solid["rgba"].is_array() && solid["rgba"].size() >= 3) {
				const glm::vec4 rgba = rgbaFromJson(solid["rgba"]);
				style.hasFill = true;
				style.fillR = rgba.r;
				style.fillG = rgba.g;
				style.fillB = rgba.b;
				style.fillA = rgba.a;
				style.hasStroke = false;
			}
			if (!comps.contains("rig.spatial.transform")) {
				transform.position = {320.f + static_cast<float>(result.geometryCount) * 200.f,
									  280.f, 0.f};
				ecs.getComponent<rigkit::ecs::CTransform>(entity) = transform;
			}
			wroteGeometry = true;
			result.notes.push_back(id + ": paint.solid presented as LED ellipse");
		} else if (comps.contains("rig.geometry.rectangle")) {
			const auto& r = comps["rig.geometry.rectangle"];
			rigkit::ecs::CRectangle shape;
			shape.x = r.value("x", 0.f);
			shape.y = r.value("y", 0.f);
			shape.width = r.value("width", 0.f);
			shape.height = r.value("height", 0.f);
			shape.cornerRadius = r.value("cornerRadius", 0.f);
			ecs.addComponent(entity, shape);
			wroteGeometry = true;
		} else if (comps.contains("rig.geometry.ellipse")) {
			const auto& el = comps["rig.geometry.ellipse"];
			rigkit::ecs::CEllipse shape;
			shape.cx = el.value("centerX", 0.f);
			shape.cy = el.value("centerY", 0.f);
			shape.rx = el.value("radiusX", 0.f);
			shape.ry = el.value("radiusY", 0.f);
			ecs.addComponent(entity, shape);
			wroteGeometry = true;
		} else if (comps.contains("rig.geometry.line")) {
			const auto& ln = comps["rig.geometry.line"];
			rigkit::ecs::CLine shape;
			shape.x1 = ln.value("x1", 0.f);
			shape.y1 = ln.value("y1", 0.f);
			shape.x2 = ln.value("x2", 0.f);
			shape.y2 = ln.value("y2", 0.f);
			ecs.addComponent(entity, shape);
			wroteGeometry = true;
		} else if (comps.contains("rig.geometry.regular_polygon")) {
			const auto& ngon = comps["rig.geometry.regular_polygon"];
			rigkit::ecs::CRegularPolygon shape;
			shape.cx = ngon.value("centerX", 0.f);
			shape.cy = ngon.value("centerY", 0.f);
			shape.radius = ngon.value("radius", 1.f);
			shape.sides = ngon.value("sides", 3);
			shape.rotationDegrees = ngon.value("rotationDegrees", 0.f);
			ecs.addComponent(entity, shape);
			wroteGeometry = true;
		} else if (comps.contains("rig.geometry.star")) {
			const auto& star = comps["rig.geometry.star"];
			rigkit::ecs::CStar shape;
			shape.cx = star.value("centerX", 0.f);
			shape.cy = star.value("centerY", 0.f);
			shape.radius = star.value("radius", 1.f);
			shape.innerRadius = star.value("innerRadius", shape.radius * 0.5f);
			shape.points = star.value("points", 5);
			shape.rotationDegrees = star.value("rotationDegrees", 0.f);
			ecs.addComponent(entity, shape);
			wroteGeometry = true;
		} else if (comps.contains("rig.geometry.polygon")) {
			const auto& poly = comps["rig.geometry.polygon"];
			rigkit::ecs::CPolygon shape;
			if (poly.contains("points") && poly["points"].is_array()) {
				for (const auto& p : poly["points"]) {
					if (p.is_array() && p.size() >= 2) {
						shape.points.push_back(vec2FromJson(p));
					}
				}
			}
			shape.closed = poly.value("closed", true);
			ecs.addComponent(entity, std::move(shape));
			wroteGeometry = true;
		} else if (comps.contains("rig.geometry.arc")) {
			const auto& arc = comps["rig.geometry.arc"];
			rigkit::ecs::CArc shape;
			shape.cx = arc.value("centerX", 0.f);
			shape.cy = arc.value("centerY", 0.f);
			if (arc.contains("radiusX") || arc.contains("radiusY")) {
				shape.rx = arc.value("radiusX", arc.value("radius", 1.f));
				shape.ry = arc.value("radiusY", arc.value("radius", 1.f));
			} else {
				shape.setRadius(arc.value("radius", 1.f));
			}
			shape.startAngleDegrees = arc.value("startAngleDegrees", 0.f);
			shape.endAngleDegrees = arc.value("endAngleDegrees", 90.f);
			shape.pie = arc.value("pie", false);
			ecs.addComponent(entity, shape);
			wroteGeometry = true;
		} else if (comps.contains("rig.geometry.spline")) {
			const auto& sp = comps["rig.geometry.spline"];
			rigkit::ecs::CSpline shape;
			shape.degree = sp.value("degree", 3);
			shape.closed = sp.value("closed", false);
			if (sp.contains("controlPoints") && sp["controlPoints"].is_array()) {
				for (const auto& p : sp["controlPoints"]) {
					if (p.is_array() && p.size() >= 2) {
						shape.controlPoints.push_back(vec2FromJson(p));
					}
				}
			}
			if (sp.contains("knots") && sp["knots"].is_array()) {
				for (const auto& k : sp["knots"]) {
					shape.knots.push_back(k.get<float>());
				}
			}
			if (sp.contains("weights") && sp["weights"].is_array()) {
				for (const auto& w : sp["weights"]) {
					shape.weights.push_back(w.get<float>());
				}
			}
			if (sp.contains("fitPoints") && sp["fitPoints"].is_array()) {
				for (const auto& p : sp["fitPoints"]) {
					if (p.is_array() && p.size() >= 2) {
						shape.fitPoints.push_back(vec2FromJson(p));
					}
				}
			}
			ecs.addComponent(entity, std::move(shape));
			wroteGeometry = true;
		} else if (comps.contains("rig.geometry.ring")) {
			const auto& ring = comps["rig.geometry.ring"];
			rigkit::ecs::CRing shape;
			shape.cx = ring.value("centerX", 0.f);
			shape.cy = ring.value("centerY", 0.f);
			shape.outerRadius = ring.value("outerRadius", 1.f);
			shape.innerRadius = ring.value("innerRadius", 0.5f);
			ecs.addComponent(entity, shape);
			wroteGeometry = true;
		} else if (comps.contains("rig.geometry.path") &&
				   !ecs.hasComponent<rigkit::ecs::CPath>(entity)) {
			const auto& path = comps["rig.geometry.path"];
			rigkit::ecs::CPath out;
			if (path.contains("commands") && path["commands"].is_array()) {
				for (const auto& cmd : path["commands"]) {
					const std::string type = cmd.value("type", "");
					rigkit::ecs::CPath::Command row;
					if (type == "line-to") {
						row.type = rigkit::ecs::CPath::Cmd::LineTo;
						row.p = vec2FromJson(cmd.value("point", json::array()), {0.f, 0.f});
					} else if (type == "cubic-to") {
						row.type = rigkit::ecs::CPath::Cmd::CubicTo;
						row.p = vec2FromJson(cmd.value("point", json::array()), {0.f, 0.f});
						row.c1 = vec2FromJson(cmd.value("control1", json::array()), {0.f, 0.f});
						row.c2 = vec2FromJson(cmd.value("control2", json::array()), {0.f, 0.f});
					} else if (type == "quad-to") {
						row.type = rigkit::ecs::CPath::Cmd::QuadTo;
						row.p = vec2FromJson(cmd.value("point", json::array()), {0.f, 0.f});
						row.c1 = vec2FromJson(cmd.value("control1", json::array()), {0.f, 0.f});
					} else if (type == "close") {
						row.type = rigkit::ecs::CPath::Cmd::Close;
					} else if (type == "arc-to") {
						row.type = rigkit::ecs::CPath::Cmd::ArcTo;
						row.p = vec2FromJson(cmd.value("point", json::array()), {0.f, 0.f});
						row.radii.x = cmd.value("radiusX", 0.f);
						row.radii.y = cmd.value("radiusY", 0.f);
						row.xRotDeg = cmd.value("xAxisRotationDegrees", 0.f);
						row.largeArc = cmd.value("largeArc", false);
						row.sweep = cmd.value("sweep", false);
					} else {
						row.type = rigkit::ecs::CPath::Cmd::MoveTo;
						row.p = vec2FromJson(cmd.value("point", json::array()), {0.f, 0.f});
					}
					out.commands.push_back(row);
				}
			}
			out.evenOdd = path.value("fillRule", std::string("nonzero")) == "evenodd";
			ecs.addComponent(entity, std::move(out));
			wroteGeometry = true;
		} else if (comps.contains("rig.geometry.mesh")) {
			ecs.addComponent(entity, meshFromContract(comps["rig.geometry.mesh"]));
			wroteGeometry = true;
		}

		if (importSplineAndNurbs(ecs, entity, comps)) {
			wroteGeometry = true;
		}

		if (wroteGeometry) {
			ecs.addComponent(entity, style);
			++result.geometryCount;
		}
	}

	for (const auto& pending : pendingAlbedo) {
		auto it = idMap.find(pending.second);
		if (it == idMap.end() || !ecs.hasComponent<rigkit::ecs::CRenderMaterial>(pending.first)) {
			continue;
		}
		ecs.getComponent<rigkit::ecs::CRenderMaterial>(pending.first).albedoMap = it->second;
	}

	for (const auto& pending : pendingHdri) {
		if (!ecs.hasComponent<rigkit::ecs::CRenderEnvironment>(pending.first)) {
			continue;
		}
		auto& env = ecs.getComponent<rigkit::ecs::CRenderEnvironment>(pending.first);
		auto it = idMap.find(pending.second);
		env.hdri = (it == idMap.end()) ? entt::null : it->second;
	}

	for (const auto& pending : pendingParents) {
		auto it = idMap.find(pending.parentId);
		if (it == idMap.end()) {
			continue;
		}
		rigkit::ecs::CRelationship rel;
		rel.parent = it->second;
		rel.order = pending.order;
		ecs.addComponent(pending.entity, rel);
	}

	for (const auto& pending : pendingInstances) {
		auto it = idMap.find(pending.second);
		if (it == idMap.end()) {
			continue;
		}
		rigkit::ecs::CInstance instance;
		instance.source = it->second;
		ecs.addComponent(pending.first, instance);
	}

	// Domain codecs fix up their own name references (mod bindings, CAD
	// operands) from document ids to live entity names. This pack only
	// supplies the id-to-name map; it does not know the POD fields.
	if (codecs) {
		std::unordered_map<std::string, std::string> nameByDocumentId;
		for (const auto& [docId, entity] : idMap) {
			const std::string name = ecs.entityName(entity);
			if (!name.empty()) {
				nameByDocumentId[docId] = name;
			}
		}
		codecs->applyContractRemaps(ecs.registry(), nameByDocumentId);
		// Handle-reference codecs (layout masters, story flows, animation tracks)
		// stashed document ids during deserialize; resolve them now every entity
		// exists. Same rule: the codec owns its fields, this pack owns the map.
		codecs->applyContractEntityResolutions(ecs.registry(), idMap);

		// Same numeric id map ProjectSerializer::load builds: codecs that wrote
		// stale eN handles via entityIdFromString (CText.font, layer_ref, …)
		// need remapReferences or recycled version bits survive as invalid
		// handles and strict PDF export drops every glyph.
		EntityIdMap numericMap;
		for (const auto& [docId, entity] : idMap) {
			const entt::entity saved = entityIdFromString(docId);
			if (saved != entt::null) {
				numericMap[static_cast<std::uint32_t>(saved)] = entity;
			}
		}
		if (!numericMap.empty()) {
			remapEntityReferences(ecs.registry(), numericMap);
			for (const auto& ser : codecs->serializers()) {
				if (ser.remapReferences) {
					ser.remapReferences(ecs.registry(), numericMap);
				}
			}
		}
	}

	// Convert any foreign 3D root spatial frame (e.g. Blender +Z/+Y, Unreal LH +Z/+X cm cw)
	// into RigKit's native 3D frame (right-handed, +Y up, -Z forward, ccw, metres).
	// Runs after entity-reference resolution so animation tracks know their target entity.
	{
		std::vector<entt::entity> frameRoots;
		for (auto entity : ecs.view<rigkit::ecs::CSpatialFrame>()) {
			const bool parented = ecs.hasComponent<rigkit::ecs::CRelationship>(entity) &&
								  ecs.getComponent<rigkit::ecs::CRelationship>(entity).parent !=
									  entt::null;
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
					convertRootSubtree(ecs, rootEntity, frame, target, singleFrameRoot, codecs);
				std::ostringstream note;
				note << "converted 3D frame (" << frame.unit << " "
					 << rigkit::ecs::CSpatialFrame::handedToId(frame.handedness) << " up="
					 << rigkit::ecs::CSpatialFrame::axisToId(frame.up) << " fwd="
					 << rigkit::ecs::CSpatialFrame::axisToId(frame.forward) << " "
					 << rigkit::ecs::CSpatialFrame::frontToId(frame.frontFace)
					 << ") to RigKit native 3D (" << moved << " entities)";
				result.notes.push_back(note.str());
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
			result.notes.push_back("camera aimed at scene (identity rotation to lookAt)");
		}
	}

	auto uiRef = [&](const std::string& id) -> uint32_t {
		if (id.empty()) {
			return 0;
		}
		const auto it = idMap.find(id);
		return it == idMap.end() ? 0 : entt::to_integral(it->second);
	};
	auto uiEntity = [&](const std::string& id) -> entt::entity {
		const auto it = idMap.find(id);
		return it == idMap.end() ? entt::null : it->second;
	};
	for (const auto& p : result.panels) {
		const entt::entity e = uiEntity(p.id);
		if (e == entt::null) {
			continue;
		}
		rigkit::ecs::CUiPanel panel;
		panel.role = p.role;
		panel.surface = rigkit::ecs::uiSurfaceFromToken(p.surface);
		panel.order = p.order;
		panel.visible = p.visible;
		panel.preferredWidth = p.preferredWidth;
		panel.preferredHeight = p.preferredHeight;
		ecs.registry().emplace_or_replace<rigkit::ecs::CUiPanel>(e, std::move(panel));
	}
	for (const auto& g : result.groups) {
		const entt::entity e = uiEntity(g.id);
		if (e == entt::null) {
			continue;
		}
		rigkit::ecs::CUiGroup group;
		group.panel = uiRef(g.panel);
		group.parent = uiRef(g.parent);
		group.order = g.order;
		group.orientation = rigkit::ecs::uiOrientFromToken(g.orientation);
		group.collapsed = g.collapsed;
		ecs.registry().emplace_or_replace<rigkit::ecs::CUiGroup>(e, std::move(group));
	}
	for (const auto& c : result.controls) {
		const entt::entity e = uiEntity(c.id);
		if (e == entt::null) {
			continue;
		}
		rigkit::ecs::CUiControl ctrl;
		ctrl.panel = uiRef(c.panel);
		ctrl.group = uiRef(c.group);
		ctrl.order = c.order;
		ctrl.target = uiRef(c.target);
		ctrl.propertyKey = c.propertyKey;
		ctrl.type = c.type;
		ctrl.min = c.min.value_or(ctrl.min);
		ctrl.max = c.max.value_or(ctrl.max);
		ctrl.step = c.step.value_or(ctrl.step);
		ctrl.enabled = c.enabled;
		ctrl.readOnly = c.readOnly;
		ctrl.options = c.options;
		ctrl.widget = rigkit::ecs::uiWidgetFromToken(c.widget);
		ecs.registry().emplace_or_replace<rigkit::ecs::CUiControl>(e, std::move(ctrl));
	}
	for (const auto& a : result.actions) {
		const entt::entity e = uiEntity(a.id);
		if (e == entt::null) {
			continue;
		}
		rigkit::ecs::CUiAction action;
		action.panel = uiRef(a.panel);
		action.group = uiRef(a.group);
		action.order = a.order;
		action.actionId = a.actionId;
		action.enabled = a.enabled;
		ecs.registry().emplace_or_replace<rigkit::ecs::CUiAction>(e, std::move(action));
	}

	// Dedupe skipped keys
	std::sort(result.skipped.begin(), result.skipped.end());
	result.skipped.erase(std::unique(result.skipped.begin(), result.skipped.end()),
						 result.skipped.end());

	result.ok = true;
	spdlog::info("[ContractImport] {} - {} entities, {} geometry (from {})", result.title,
				 result.entityCount, result.geometryCount,
				 sourceLabel.empty() ? "memory" : sourceLabel);
	for (const auto& note : result.notes) {
		spdlog::info("[ContractImport] note: {}", note);
	}
	if (!result.skipped.empty()) {
		spdlog::info("[ContractImport] skipped {} unknown component key(s)", result.skipped.size());
	}
	if (!result.panels.empty()) {
		spdlog::info("[ContractImport] ui: {} panel(s), {} control(s), {} action(s)",
					 result.panels.size(), result.controls.size(), result.actions.size());
	}
	return result;
}

} // namespace

ContractImportResult importContractJson(rigkit::MEcs& ecs, const std::string& jsonText,
										const std::string& sourceLabel) {
	return importContractJsonImpl(ecs, jsonText, sourceLabel, nullptr);
}

ContractImportResult importContractJson(rigkit::MEcs& ecs, const std::string& jsonText,
										const std::string& sourceLabel,
										const ComponentSerializerRegistry& codecs) {
	return importContractJsonImpl(ecs, jsonText, sourceLabel, &codecs);
}

ContractImportResult importContractFile(rigkit::MEcs& ecs, const std::string& path,
										const ComponentSerializerRegistry& codecs) {
	ContractImportResult result;
	std::string error;
	json root = loadFile(path, error);
	if (!error.empty() || root.is_null() || root.empty()) {
		result.error = error.empty() ? "empty or invalid JSON" : error;
		return result;
	}
	return importContractJson(ecs, root.dump(), path, codecs);
}

std::optional<float> contractGetFloat(rigkit::MEcs& ecs, const ContractImportResult& doc,
									  const std::string& entityId, const std::string& propertyKey) {
	const entt::entity e = resolveEntity(doc, entityId);
	if (e == entt::null) {
		return std::nullopt;
	}
	return rigkit::ecs::readEntityProperty(ecs, e, propertyKey);
}

std::optional<std::string> contractGetString(rigkit::MEcs& ecs, const ContractImportResult& doc,
											 const std::string& entityId,
											 const std::string& propertyKey) {
	const entt::entity e = resolveEntity(doc, entityId);
	if (e == entt::null) {
		return std::nullopt;
	}
	for (const auto& typeInfo : ecs.componentTypes()) {
		if (!ecs.hasRegisteredComponent(typeInfo, e)) {
			continue;
		}
		for (auto& prop : ecs.registeredProperties(typeInfo, e)) {
			if (prop.name == propertyKey && prop.type == EPT_STRING) {
				return *static_cast<std::string*>(prop.data);
			}
		}
	}
	return std::nullopt;
}

std::optional<std::array<float, 4>> contractGetRgba(rigkit::MEcs& ecs,
													const ContractImportResult& doc,
													const std::string& entityId,
													const std::string& propertyKey) {
	(void)propertyKey;
	const entt::entity e = resolveEntity(doc, entityId);
	if (e == entt::null || !ecs.hasComponent<rigkit::ecs::CDrawStyle>(e)) {
		return std::nullopt;
	}
	const auto& s = ecs.getComponent<rigkit::ecs::CDrawStyle>(e);
	return std::array<float, 4>{s.fillR, s.fillG, s.fillB, s.fillA};
}

bool contractSetFloat(rigkit::MEcs& ecs, const ContractImportResult& doc,
					  const std::string& entityId, const std::string& propertyKey, float value) {
	const entt::entity e = resolveEntity(doc, entityId);
	if (e == entt::null) {
		return false;
	}
	return rigkit::ecs::writeEntityProperty(ecs, e, propertyKey, value);
}

bool contractSetString(rigkit::MEcs& ecs, const ContractImportResult& doc,
					   const std::string& entityId, const std::string& propertyKey,
					   const std::string& value) {
	const entt::entity e = resolveEntity(doc, entityId);
	if (e == entt::null) {
		return false;
	}
	for (const auto& typeInfo : ecs.componentTypes()) {
		if (!ecs.hasRegisteredComponent(typeInfo, e)) {
			continue;
		}
		for (auto& prop : ecs.registeredProperties(typeInfo, e)) {
			if (prop.name == propertyKey && prop.type == EPT_STRING) {
				*static_cast<std::string*>(prop.data) = value;
				return true;
			}
		}
	}
	return false;
}

bool contractSetRgba(rigkit::MEcs& ecs, const ContractImportResult& doc,
					 const std::string& entityId, const std::string& propertyKey,
					 const std::array<float, 4>& rgba) {
	(void)propertyKey;
	const entt::entity e = resolveEntity(doc, entityId);
	if (e == entt::null) {
		return false;
	}
	if (!ecs.hasComponent<rigkit::ecs::CDrawStyle>(e)) {
		rigkit::ecs::CDrawStyle style;
		style.hasFill = true;
		style.fillR = rgba[0];
		style.fillG = rgba[1];
		style.fillB = rgba[2];
		style.fillA = rgba[3];
		ecs.addComponent(e, style);
		return true;
	}
	auto& s = ecs.getComponent<rigkit::ecs::CDrawStyle>(e);
	s.hasFill = true;
	s.fillR = rgba[0];
	s.fillG = rgba[1];
	s.fillB = rgba[2];
	s.fillA = rgba[3];
	return true;
}

ContractImportResult importContractFile(rigkit::MEcs& ecs, const std::string& path) {
	ContractImportResult result;
	std::string error;
	json root = loadFile(path, error);
	if (!error.empty() || root.is_null() || root.empty()) {
		result.error = error.empty() ? "empty or invalid JSON" : error;
		return result;
	}
	return importContractJson(ecs, root.dump(), path);
}

} // namespace project
} // namespace rigkit
