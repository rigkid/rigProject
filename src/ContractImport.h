#pragma once

/**
 * @file
 * @brief Read a Contract document into the ECS and report what arrived.
 * @details Component blobs come from `MEcs::serializers()` (`CUiPanel` /
 * `CUiGroup` / `CUiControl` / `CUiAction` attach when **rigGui** codecs are
 * registered). The report rows list what arrived; values stay on the target POD.
 */

#include <array>
#include <entt/entt.hpp>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/U_core.h"

namespace rigkit {
namespace project {

/**
 * @brief Contract JSON (rig\.* keys) to host POD import report.
 * @details Clears the ECS and writes floor **rigComponent** PODs through
 * registered codecs (`CUi*` via **rigGui**, 3D via **rig3D**, domain codecs
 * when their pack filed them). Property values live on entities (`GetProperties`).
 * Report rows name what arrived - they are not a second property store.
 * Modulators advance via `SModulators` (Update), not a free-function tick.
 */
struct ContractImportResult {
	bool ok = false;
	std::string title;
	std::string language; ///< document.language (BCP 47); empty when the file says nothing
	std::string error;
	int entityCount = 0;
	int geometryCount = 0;
	std::vector<std::string> skipped;
	std::vector<std::string> notes;

	struct Panel {
		std::string id;
		std::string name;
		std::string role;
		std::string surface = "tool";
		int order = 0;
		bool visible = true;
		float preferredWidth = 320.f;
		float preferredHeight = 240.f;
	};
	struct Group {
		std::string id;
		std::string name;
		std::string panel;
		std::string parent;
		int order = 0;
		std::string orientation = "vertical";
		bool collapsed = false;
	};
	struct Control {
		std::string id;
		std::string name;
		std::string panel;
		std::string group;
		int order = 0;
		std::string target;
		std::string propertyKey;
		std::string type = "float";
		std::optional<float> min;
		std::optional<float> max;
		std::optional<float> step;
		bool enabled = true;
		bool readOnly = false;
		std::vector<std::string> options;
		std::string widget = "auto";
	};
	struct Action {
		std::string id;
		std::string name;
		std::string panel;
		std::string group;
		int order = 0;
		std::string actionId;
		bool enabled = true;
	};

	std::vector<Panel> panels;
	std::vector<Group> groups;
	std::vector<Control> controls;
	std::vector<Action> actions;
	/// Contract entity id to live entt handle (for UI target lookup).
	std::unordered_map<std::string, entt::entity> entities;
};

/** @brief Read a float from the live entity via GetProperties (not a sidecar). */
std::optional<float> contractGetFloat(MEcs& ecs, const ContractImportResult& doc,
									  const std::string& entityId, const std::string& propertyKey);
std::optional<std::string> contractGetString(MEcs& ecs, const ContractImportResult& doc,
											 const std::string& entityId,
											 const std::string& propertyKey);
std::optional<std::array<float, 4>> contractGetRgba(MEcs& ecs, const ContractImportResult& doc,
													const std::string& entityId,
													const std::string& propertyKey);

bool contractSetFloat(MEcs& ecs, const ContractImportResult& doc, const std::string& entityId,
					  const std::string& propertyKey, float value);
bool contractSetString(MEcs& ecs, const ContractImportResult& doc, const std::string& entityId,
					   const std::string& propertyKey, const std::string& value);
bool contractSetRgba(MEcs& ecs, const ContractImportResult& doc, const std::string& entityId,
					 const std::string& propertyKey, const std::array<float, 4>& rgba);

ContractImportResult importContractFile(MEcs& ecs, const std::string& path);

/**
 * @brief Import using registered document codecs on `ecs.serializers()`.
 * @details Relationship still remaps by Contract document id (not `eN` handles).
 * `CUi*` refs resolve through **rigGui** when registered. paint.solid present
 * fallback and material to fill stay special.
 */
ContractImportResult importContractJson(MEcs& ecs, const std::string& jsonText,
										const std::string& sourceLabel = {});

} // namespace project
} // namespace rigkit
