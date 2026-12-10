#include "ContractImport.h"

#include "core/TypeJson.h"
#include "core/util/AppPaths.h"
#include "ecs/ComponentSerializerRegistry.h"
#include "ecs/MEcs.h"
#include "CCode.h"
#include "CDrawStyle.h"
#include "CEllipse.h"
#include "CInstance.h"
#include "CPage.h"
#include "CRelationship.h"
#include "CSpatialFrame.h"
#include "CTransform.h"
#include "CUiPanel.h"
#include "EntityIdRemap.h"
#include "ProjectJson.h"

#include <glm/glm.hpp>
#include <algorithm>
#include <fstream>
#include <spdlog/spdlog.h>
#include <unordered_map>
#include <unordered_set>

namespace rigkit {
namespace project {

void applyContractScenePostPass(MEcs& ecs, std::vector<std::string>& notes);

namespace {

using json = ordered_json;

json loadFile(const std::string& path, std::string& error) {
	std::ifstream in(AppPaths::toPath(path));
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
		f.handedness =
			rigkit::ecs::CSpatialFrame::handedFromId(fj["handedness"].get<std::string>());
	}
	if (fj.contains("frontFace") && fj["frontFace"].is_string()) {
		f.frontFace = rigkit::ecs::CSpatialFrame::frontFromId(fj["frontFace"].get<std::string>());
	}
	return f;
}

const std::unordered_set<std::string> kStructural = {
	"rig.meta.named",		"rig.spatial.relationship",
	"rig.spatial.instance",
	"rig.spatial.vertex", // frame-root marker; no portable POD codec
	"rig.ui.panel",			"rig.ui.group",
	"rig.ui.control",		"rig.ui.action",
	"rig.paint.solid",
};

bool schemaKnown(const ComponentSerializerRegistry& codecs, const std::string& key) {
	return codecs.hasSchema(key) || kStructural.count(key) != 0;
}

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

ContractImportResult importContractJsonImpl(rigkit::MEcs& ecs, const std::string& jsonText,
											const std::string& sourceLabel) {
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
	auto& codecs = ecs.serializers();
	// Registry ctx survives clear(); wipe staged layout/story refs from any
	// prior incomplete load on this ECS before deserialize appends again.
	codecs.clearContractEntityStaging(ecs.registry());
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
	std::vector<std::pair<entt::entity, std::string>> pendingInstances;

	// A host with a rig.paint.solid codec keeps paint-only entities as data
	// (table inks, swatches). The LED-ellipse presentation below is only for
	// hosts that would otherwise show nothing.
	const bool hostSpeaksPaint = codecs.hasSchema("rig.paint.solid");

	for (const auto& ent : root["entities"]) {
		const std::string id = ent.value("id", "");
		const json comps = ent.value("components", json::object());

		for (auto it = comps.begin(); it != comps.end(); ++it) {
			if (!schemaKnown(codecs, it.key())) {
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

		codecs.applyDeserializers(ecs.registry(), entity, comps,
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
		if (comps.contains("rig.paint.solid") && !hasGeometry(comps) && !hostSpeaksPaint) {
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
	{
		std::unordered_map<std::string, std::string> nameByDocumentId;
		for (const auto& [docId, entity] : idMap) {
			const std::string name = ecs.entityName(entity);
			if (!name.empty()) {
				nameByDocumentId[docId] = name;
			}
		}
		codecs.applyContractRemaps(ecs.registry(), nameByDocumentId);
		// Handle-reference codecs (layout masters, story flows, animation tracks)
		// stashed document ids during deserialize; resolve them now every entity
		// exists. Same rule: the codec owns its fields, this pack owns the map.
		codecs.applyContractEntityResolutions(ecs.registry(), idMap);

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
			for (const auto& ser : codecs.serializers()) {
				if (ser.remapReferences) {
					ser.remapReferences(ecs.registry(), numericMap);
				}
			}
		}
	}

	applyContractScenePostPass(ecs, result.notes);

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
	return importContractJsonImpl(ecs, jsonText, sourceLabel);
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
