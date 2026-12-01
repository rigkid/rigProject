#include "core/TypeJson.h"
#include "AddSerializer.h"
#include "CCode.h"
#include "CPage.h"
#include "FaceInsets.h"
#include "ProjectSerializer.h"

namespace rigkit {
namespace project {
namespace {

void writePageInsets(ordered_json& j, const char* key, float top, float right, float bottom,
					 float left, float zFloor, float zCeiling) {
	FaceInsets in;
	in.top = top;
	in.right = right;
	in.bottom = bottom;
	in.left = left;
	in.floor = zFloor;
	in.ceiling = zCeiling;
	writeFaceInsets(j, key, in);
}

void readPageInsets(const ordered_json& j, const char* key, float& top, float& right, float& bottom,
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

bool serializePage(entt::registry& reg, entt::entity e, ordered_json& j) {
	if (!reg.all_of<ecs::CPage>(e)) {
		return false;
	}
	const auto& p = reg.get<ecs::CPage>(e);
	j["width"] = p.width;
	j["height"] = p.height;
	if (p.index != 0) {
		j["index"] = p.index;
	}
	if (!p.unit.empty()) {
		j["unit"] = p.unit;
	}
	writePageInsets(j, "margins", p.marginTop, p.marginRight, p.marginBottom, p.marginLeft,
					p.marginFloor, p.marginCeiling);
	writePageInsets(j, "bleed", p.bleedTop, p.bleedRight, p.bleedBottom, p.bleedLeft, p.bleedFloor,
					p.bleedCeiling);
	writePageInsets(j, "slug", p.slugTop, p.slugRight, p.slugBottom, p.slugLeft, p.slugFloor,
					p.slugCeiling);
	if (p.keepWithNext) {
		j["keepWithNext"] = true;
	}
	return true;
}

bool deserializePage(entt::registry& reg, entt::entity e, const ordered_json& j) {
	ecs::CPage p;
	p.index = j.value("index", p.index);
	p.unit = j.value("unit", p.unit);
	p.width = j.value("width", p.width);
	p.height = j.value("height", p.height);
	readPageInsets(j, "margins", p.marginTop, p.marginRight, p.marginBottom, p.marginLeft,
				   p.marginFloor, p.marginCeiling);
	readPageInsets(j, "bleed", p.bleedTop, p.bleedRight, p.bleedBottom, p.bleedLeft, p.bleedFloor,
				   p.bleedCeiling);
	readPageInsets(j, "slug", p.slugTop, p.slugRight, p.slugBottom, p.slugLeft, p.slugFloor,
				   p.slugCeiling);
	p.keepWithNext = j.value("keepWithNext", false);
	reg.emplace_or_replace<ecs::CPage>(e, p);
	return true;
}

bool serializeCode(entt::registry& reg, entt::entity e, ordered_json& j) {
	if (!reg.all_of<ecs::CCode>(e)) {
		return false;
	}
	const auto& c = reg.get<ecs::CCode>(e);
	j["text"] = c.text;
	if (!c.language.empty()) {
		j["language"] = c.language;
	}
	if (c.readOnly) {
		j["readOnly"] = true;
	}
	return true;
}

bool deserializeCode(entt::registry& reg, entt::entity e, const ordered_json& j) {
	ecs::CCode c;
	if (reg.all_of<ecs::CCode>(e)) {
		const auto& prev = reg.get<ecs::CCode>(e);
		c.name = prev.name;
		c.order = prev.order;
	}
	c.text = j.value("text", std::string());
	c.language = j.value("language", std::string());
	c.readOnly = j.value("readOnly", false);
	reg.emplace_or_replace<ecs::CCode>(e, std::move(c));
	return true;
}

void registerInto(ComponentSerializerRegistry& registry) {
	addSerializer<ecs::CPage>(registry, "Page", "rig.layout.page", serializePage, deserializePage);
	addSerializer<ecs::CCode>(registry, "Code", "rig.media.code", serializeCode, deserializeCode);
}

} // namespace

void registerPageSerializers(ComponentSerializerRegistry& registry) {
	registerInto(registry);
}

} // namespace project
} // namespace rigkit
