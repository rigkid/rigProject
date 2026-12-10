#include "DocumentAssets.h"

#include "core/util/AppPaths.h"
#include "CCode.h"
#include "CName.h"
#include "CTransient.h"
#include "CodeAssets.h"

#include <cctype>
#include <filesystem>

#include <spdlog/spdlog.h>

namespace rigkit {
namespace project {
namespace {

std::string lowerExt(const std::string& path) {
	std::string ext = AppPaths::fromPath(AppPaths::toPath(path).extension());
	for (char& c : ext) {
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	return ext;
}

} // namespace

ecs::CDocumentAssets& assets(MEcs& ecs, entt::entity docEntity) {
	if (docEntity == entt::null || !ecs.registry().valid(docEntity)) {
		spdlog::error("[DocumentAssets] assets() called with invalid document entity");
		static ecs::CDocumentAssets sink;
		return sink;
	}
	if (!ecs.hasComponent<ecs::CDocumentAssets>(docEntity)) {
		ecs.addComponent<ecs::CDocumentAssets>(docEntity, ecs::CDocumentAssets{});
	}
	return ecs.getComponent<ecs::CDocumentAssets>(docEntity);
}

const ecs::CDocumentAssets& assets(const MEcs& ecs, entt::entity docEntity) {
	static const ecs::CDocumentAssets kEmpty{};
	const auto& reg = ecs.registry();
	if (docEntity == entt::null || !reg.valid(docEntity) ||
		!reg.all_of<ecs::CDocumentAssets>(docEntity)) {
		return kEmpty;
	}
	return reg.get<ecs::CDocumentAssets>(docEntity);
}

ecs::CAssetRef* assetAt(MEcs& ecs, entt::entity docEntity, int index) {
	auto& lib = assets(ecs, docEntity);
	if (index < 0 || index >= static_cast<int>(lib.items.size())) {
		return nullptr;
	}
	const entt::entity e = lib.items[static_cast<size_t>(index)];
	auto& reg = ecs.registry();
	if (!reg.valid(e) || !reg.all_of<ecs::CAssetRef>(e)) {
		return nullptr;
	}
	return &reg.get<ecs::CAssetRef>(e);
}

const ecs::CAssetRef* assetAt(const MEcs& ecs, entt::entity docEntity, int index) {
	const auto& lib = assets(ecs, docEntity);
	if (index < 0 || index >= static_cast<int>(lib.items.size())) {
		return nullptr;
	}
	const entt::entity e = lib.items[static_cast<size_t>(index)];
	const auto& reg = ecs.registry();
	if (!reg.valid(e) || !reg.all_of<ecs::CAssetRef>(e)) {
		return nullptr;
	}
	return &reg.get<ecs::CAssetRef>(e);
}

std::string assetName(const MEcs& ecs, entt::entity docEntity, int index) {
	const auto& lib = assets(ecs, docEntity);
	if (index < 0 || index >= static_cast<int>(lib.items.size())) {
		return {};
	}
	const entt::entity e = lib.items[static_cast<size_t>(index)];
	const auto& reg = ecs.registry();
	if (reg.valid(e) && reg.all_of<ecs::CName>(e)) {
		const std::string& n = reg.get<ecs::CName>(e).name;
		if (!n.empty()) {
			return n;
		}
	}
	return ecs.entityName(e);
}

entt::entity assetEntity(const MEcs& ecs, entt::entity docEntity, int index) {
	const auto& lib = assets(ecs, docEntity);
	if (index < 0 || index >= static_cast<int>(lib.items.size())) {
		return entt::null;
	}
	return lib.items[static_cast<size_t>(index)];
}

int findAsset(const MEcs& ecs, entt::entity docEntity, const std::string& path) {
	if (path.empty()) {
		return -1;
	}
	const auto& lib = assets(ecs, docEntity);
	for (int i = 0; i < static_cast<int>(lib.items.size()); ++i) {
		const ecs::CAssetRef* row = assetAt(ecs, docEntity, i);
		if (row && row->path == path) {
			return i;
		}
	}
	return -1;
}

int addAsset(MEcs& ecs, entt::entity docEntity, ecs::CAssetRef::Kind kind, const std::string& path,
			 const std::string& name) {
	if (docEntity == entt::null) {
		return -1;
	}
	assets(ecs, docEntity);
	const int existing = findAsset(ecs, docEntity, path);
	if (existing >= 0) {
		return existing;
	}
	ecs::CAssetRef row;
	row.kind = kind;
	row.path = path;
	const std::string display =
		name.empty() ? AppPaths::fromPath(AppPaths::toPath(path).filename()) : name;
	const entt::entity e = ecs.createEntity();
	ecs.addComponent<ecs::CAssetRef>(e, row);
	// Library rows are rebuilt from CDocumentAssets.entries - never write them
	// as standalone entities (CAssetRef already has a document schema).
	// Empty tag: emplace without a value (EnTT empty-type path).
	ecs.registry().emplace<ecs::CTransient>(e);
	if (!display.empty()) {
		ecs.addComponent<ecs::CName>(e, ecs::CName{display, {}});
		ecs.setEntityName(e, display);
	}
	assets(ecs, docEntity).items.push_back(e);
	return static_cast<int>(assets(ecs, docEntity).items.size()) - 1;
}

void removeAsset(MEcs& ecs, entt::entity docEntity, int index) {
	auto& lib = assets(ecs, docEntity);
	if (index < 0 || index >= static_cast<int>(lib.items.size())) {
		return;
	}
	const entt::entity e = lib.items[static_cast<size_t>(index)];
	lib.items.erase(lib.items.begin() + index);
	if (ecs.registry().valid(e)) {
		ecs.destroyEntity(e);
	}
}

void retargetAssetPath(MEcs& ecs, entt::entity docEntity, const std::string& oldPath,
					   const std::string& newPath, const AssetPathRetargetFn& onRetarget) {
	if (oldPath.empty() || oldPath == newPath) {
		return;
	}
	const std::string fileName = AppPaths::fromPath(AppPaths::toPath(newPath).filename());
	auto& reg = ecs.registry();

	for (auto e : reg.view<ecs::CAssetRef>()) {
		auto& asset = reg.get<ecs::CAssetRef>(e);
		if (asset.path != oldPath) {
			continue;
		}
		asset.path = newPath;
		if (reg.all_of<ecs::CCode>(e)) {
			auto& code = reg.get<ecs::CCode>(e);
			if (!code.dirty) {
				code.text = loadTextFile(newPath);
				if (!fileName.empty()) {
					code.name = fileName;
				}
				++code.epoch;
			}
		}
	}

	for (const entt::entity id : assets(ecs, docEntity).items) {
		if (!reg.valid(id) || !reg.all_of<ecs::CAssetRef>(id)) {
			continue;
		}
		auto& row = reg.get<ecs::CAssetRef>(id);
		if (row.path == oldPath) {
			row.path = newPath;
			if (!fileName.empty()) {
				reg.emplace_or_replace<ecs::CName>(id, ecs::CName{fileName, {}});
				ecs.setEntityName(id, fileName);
			}
		}
	}

	if (onRetarget) {
		onRetarget(ecs, oldPath, newPath);
	}
}

bool relinkAsset(MEcs& ecs, entt::entity docEntity, int index, const std::string& newPath,
				 ecs::CAssetRef::Kind kind, const AssetPathRetargetFn& onRetarget) {
	ecs::CAssetRef* row = assetAt(ecs, docEntity, index);
	if (!row || newPath.empty()) {
		return false;
	}
	const std::string oldPath = row->path;
	row->path = newPath;
	row->kind = kind;
	const std::string fileName = AppPaths::fromPath(AppPaths::toPath(newPath).filename());
	if (!fileName.empty()) {
		const entt::entity id = assets(ecs, docEntity).items[static_cast<size_t>(index)];
		ecs.registry().emplace_or_replace<ecs::CName>(id, ecs::CName{fileName, {}});
		ecs.setEntityName(id, fileName);
	}
	if (!oldPath.empty() && oldPath != newPath) {
		retargetAssetPath(ecs, docEntity, oldPath, newPath, onRetarget);
	}
	return true;
}

void destroyAssets(MEcs& ecs, entt::entity docEntity) {
	if (docEntity == entt::null || !ecs.registry().valid(docEntity) ||
		!ecs.hasComponent<ecs::CDocumentAssets>(docEntity)) {
		return;
	}
	auto& lib = ecs.getComponent<ecs::CDocumentAssets>(docEntity);
	const std::vector<entt::entity> ids = lib.items;
	lib.items.clear();
	for (const entt::entity e : ids) {
		if (ecs.registry().valid(e)) {
			ecs.destroyEntity(e);
		}
	}
}

ecs::CAssetRef::Kind assetKindFromPath(const std::string& path) {
	const std::string ext = lowerExt(path);
	if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".gif" ||
		ext == ".webp" || ext == ".tif" || ext == ".tiff") {
		return ecs::CAssetRef::Kind::Image;
	}
	if (ext == ".obj" || ext == ".gltf" || ext == ".glb" || ext == ".fbx" || ext == ".stl") {
		return ecs::CAssetRef::Kind::Model;
	}
	if (ext == ".ttf" || ext == ".otf" || ext == ".woff" || ext == ".woff2") {
		return ecs::CAssetRef::Kind::Font;
	}
	if (ext == ".wav" || ext == ".mp3" || ext == ".ogg" || ext == ".flac") {
		return ecs::CAssetRef::Kind::Audio;
	}
	if (ext == ".mp4" || ext == ".webm" || ext == ".mov") {
		return ecs::CAssetRef::Kind::Video;
	}
	// SVG / DXF / G-code / NC / JSON / text travel as Document.
	if (ext == ".svg" || ext == ".dxf" || ext == ".gcode" || ext == ".nc" || ext == ".ngc" ||
		ext == ".json" || ext == ".txt" || ext == ".md" || ext == ".markdown" || ext == ".py" ||
		ext == ".cpp" || ext == ".h" || ext == ".hpp") {
		return ecs::CAssetRef::Kind::Document;
	}
	return ecs::CAssetRef::Kind::Other;
}

} // namespace project
} // namespace rigkit
