#include "CodeAssets.h"

#include "core/util/AppPaths.h"
#include "CAssetRef.h"
#include "CCode.h"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>

#include <spdlog/spdlog.h>

namespace rigkit {
namespace project {

std::string languageFromPath(const std::string& path) {
	std::string ext = AppPaths::fromPath(AppPaths::toPath(path).extension());
	for (char& c : ext) {
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	if (ext == ".gcode" || ext == ".nc" || ext == ".ngc" || ext == ".txt") {
		return "gcode";
	}
	if (ext == ".svg") {
		return "svg";
	}
	if (ext == ".py") {
		return "python";
	}
	if (ext == ".json") {
		return "json";
	}
	if (ext == ".md" || ext == ".markdown") {
		return "markdown";
	}
	if (ext == ".cpp" || ext == ".cc" || ext == ".cxx" || ext == ".h" || ext == ".hpp") {
		return "cpp";
	}
	return {};
}

std::string loadTextFile(const std::string& path) {
	std::ifstream in(AppPaths::toPath(path), std::ios::binary);
	if (!in) {
		return {};
	}
	return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

entt::entity ensureCodeAsset(MEcs& ecs, const std::string& path, const std::string& displayName,
							 const std::string& language) {
	if (path.empty()) {
		return entt::null;
	}
	const std::string lang = language.empty() ? languageFromPath(path) : language;
	auto& reg = ecs.registry();
	for (auto e : reg.view<ecs::CCode, ecs::CAssetRef>()) {
		if (reg.get<ecs::CAssetRef>(e).path == path) {
			auto& code = reg.get<ecs::CCode>(e);
			if (code.language.empty() && !lang.empty()) {
				code.language = lang;
			}
			return e;
		}
	}

	const std::string name =
		displayName.empty() ? AppPaths::fromPath(AppPaths::toPath(path).filename()) : displayName;
	auto e = ecs.createEntity("code:" + name);
	ecs::CCode code;
	code.name = name;
	code.language = lang;
	code.text = loadTextFile(path);
	reg.emplace<ecs::CCode>(e, std::move(code));
	ecs::CAssetRef asset;
	asset.kind = ecs::CAssetRef::Kind::Document;
	asset.path = path;
	reg.emplace<ecs::CAssetRef>(e, std::move(asset));
	return e;
}

void flushDirtyCodeAssets(MEcs& ecs) {
	auto& reg = ecs.registry();
	for (auto e : reg.view<ecs::CCode, ecs::CAssetRef>()) {
		auto& code = reg.get<ecs::CCode>(e);
		const auto& asset = reg.get<ecs::CAssetRef>(e);
		if (!code.dirty || asset.path.empty()) {
			continue;
		}
		std::ofstream out(AppPaths::toPath(asset.path), std::ios::binary | std::ios::trunc);
		if (!out) {
			spdlog::warn("[CodeAssets] failed to write '{}'", asset.path);
			continue;
		}
		out << code.text;
		if (!code.text.empty() && code.text.back() != '\n') {
			out << '\n';
		}
		code.dirty = false;
	}
}

bool saveCodeAsset(MEcs& ecs, entt::entity e, const std::string& overridePath) {
	auto& reg = ecs.registry();
	if (e == entt::null || !reg.valid(e) || !reg.all_of<ecs::CCode>(e)) {
		return false;
	}
	auto& code = reg.get<ecs::CCode>(e);

	std::string path = overridePath;
	if (path.empty() && reg.all_of<ecs::CAssetRef>(e)) {
		path = reg.get<ecs::CAssetRef>(e).path;
	}
	if (path.empty()) {
		return false;
	}

	std::ofstream out(AppPaths::toPath(path), std::ios::binary | std::ios::trunc);
	if (!out) {
		spdlog::warn("[CodeAssets] cannot write '{}'", path);
		return false;
	}
	out << code.text;
	if (!code.text.empty() && code.text.back() != '\n') {
		out << '\n';
	}
	out.close();
	code.dirty = false;

	if (!overridePath.empty()) {
		ecs::CAssetRef asset;
		if (reg.all_of<ecs::CAssetRef>(e)) {
			asset = reg.get<ecs::CAssetRef>(e);
		} else {
			asset.kind = ecs::CAssetRef::Kind::Document;
		}
		asset.path = path;
		reg.emplace_or_replace<ecs::CAssetRef>(e, std::move(asset));
		code.name = AppPaths::fromPath(AppPaths::toPath(path).filename());
		++code.epoch;
	}
	spdlog::info("[CodeAssets] saved '{}'", path);
	return true;
}

} // namespace project
} // namespace rigkit
