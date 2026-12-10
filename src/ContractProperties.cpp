#include "ContractImport.h"

#include "ecs/MEcs.h"
#include "ecs/PropertyReflection.h"
#include "CDrawStyle.h"
#include "EntityProperty.h"

namespace rigkit {
namespace project {
namespace {

entt::entity resolveEntity(const ContractImportResult& doc, const std::string& entityId) {
	const auto it = doc.entities.find(entityId);
	if (it == doc.entities.end()) {
		return entt::null;
	}
	return it->second;
}

} // namespace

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

} // namespace project
} // namespace rigkit
