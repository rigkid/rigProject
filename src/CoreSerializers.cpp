#include "core/TypeJson.h"
#include "AddSerializer.h"
#include "CAssetRef.h"
#include "CCode.h"
#include "CDocumentAssets.h"
#include "CName.h"
#include "CPage.h"
#include "CTransient.h"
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

const char* assetKindName(ecs::CAssetRef::Kind k) {
	switch (k) {
	case ecs::CAssetRef::Kind::Image:
		return "image";
	case ecs::CAssetRef::Kind::Audio:
		return "audio";
	case ecs::CAssetRef::Kind::Video:
		return "video";
	case ecs::CAssetRef::Kind::Model:
		return "model";
	case ecs::CAssetRef::Kind::Font:
		return "font";
	case ecs::CAssetRef::Kind::Document:
		return "document";
	case ecs::CAssetRef::Kind::Preset:
		return "preset";
	case ecs::CAssetRef::Kind::Other:
		return "other";
	}
	return "other";
}

ecs::CAssetRef::Kind assetKindFromName(const std::string& name) {
	if (name == "image") {
		return ecs::CAssetRef::Kind::Image;
	}
	if (name == "audio") {
		return ecs::CAssetRef::Kind::Audio;
	}
	if (name == "video") {
		return ecs::CAssetRef::Kind::Video;
	}
	if (name == "model") {
		return ecs::CAssetRef::Kind::Model;
	}
	if (name == "font") {
		return ecs::CAssetRef::Kind::Font;
	}
	if (name == "document") {
		return ecs::CAssetRef::Kind::Document;
	}
	if (name == "preset") {
		return ecs::CAssetRef::Kind::Preset;
	}
	return ecs::CAssetRef::Kind::Other;
}

bool serializeDocumentAssets(entt::registry& reg, entt::entity e, ordered_json& j) {
	if (!reg.all_of<ecs::CDocumentAssets>(e)) {
		return false;
	}
	const auto& lib = reg.get<ecs::CDocumentAssets>(e);
	ordered_json arr = ordered_json::array();
	for (const entt::entity id : lib.items) {
		if (!reg.valid(id) || !reg.all_of<ecs::CAssetRef>(id)) {
			continue;
		}
		const auto& entry = reg.get<ecs::CAssetRef>(id);
		ordered_json row;
		row["kind"] = assetKindName(entry.kind);
		row["path"] = entry.path;
		std::string name;
		if (reg.all_of<ecs::CName>(id)) {
			name = reg.get<ecs::CName>(id).name;
		}
		if (!name.empty()) {
			row["name"] = name;
		}
		arr.push_back(std::move(row));
	}
	j["entries"] = std::move(arr);
	return true;
}

bool deserializeDocumentAssets(entt::registry& reg, entt::entity e, const ordered_json& j) {
	ecs::CDocumentAssets lib;
	if (j.contains("entries") && j["entries"].is_array()) {
		for (const auto& row : j["entries"]) {
			if (!row.is_object()) {
				continue;
			}
			const entt::entity id = reg.create();
			ecs::CAssetRef entry;
			entry.kind = assetKindFromName(row.value("kind", std::string{"other"}));
			entry.path = row.value("path", std::string{});
			reg.emplace<ecs::CAssetRef>(id, std::move(entry));
			reg.emplace<ecs::CTransient>(id);
			const std::string name = row.value("name", std::string{});
			if (!name.empty()) {
				reg.emplace<ecs::CName>(id, ecs::CName{name, {}});
			}
			lib.items.push_back(id);
		}
	}
	reg.emplace_or_replace<ecs::CDocumentAssets>(e, std::move(lib));
	return true;
}

void registerInto(ComponentSerializerRegistry& registry) {
	addSerializer<ecs::CPage>(registry, "Page", "rig.layout.page", serializePage, deserializePage);
	addSerializer<ecs::CCode>(registry, "Code", "rig.media.code", serializeCode, deserializeCode);
	addSerializer<ecs::CDocumentAssets>(registry, "DocumentAssets", "x.rigkit.document_assets",
										serializeDocumentAssets, deserializeDocumentAssets);
}

} // namespace

void registerPageSerializers(ComponentSerializerRegistry& registry) {
	registerInto(registry);
}

} // namespace project
} // namespace rigkit
