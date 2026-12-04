#pragma once

#include <string>

#include "core/pack/IPack.h"
#include "ComponentSerializerRegistry.h"
#include "ContractImport.h"
#include "ProjectSerializer.h"

namespace rigkit {

/**
 * @brief .rig document load/save and the host project session.
 * @details Envelope PODs (CProject, CPage, FaceInsets) live in rigProjectComponent.
 * Default file extension is `.rig` (override with setFileExtension, e.g. "rigdoc").
 * Reads and writes the JSON document. A `.rigz` is a ZIP with one `.rig` at the
 * archive root plus `data/`, and `data/` may contain further `.rig` files.
 * `openPackage` / `writeRigz` handle that ZIP.
 */
class rigProject : public IPack {
  public:
	rigProject();
	bool init() override;
	void setup() override;

	/**
	 * @brief Preferred document file extension (with or without leading dot).
	 * @param ext e.g. "rig", ".rig", "rigdoc". Empty resets to `.rig`.
	 */
	void setFileExtension(std::string ext);

	/** @brief Normalized extension including leading dot (default `.rig`). */
	const std::string& fileExtension() const { return m_fileExtension; }

	/**
	 * @brief Build a path using the preferred extension when @p stemOrPath has none.
	 * @param stemOrPath Absolute/relative path or bare stem (`show` to `show.rig`).
	 */
	std::string documentPath(const std::string& stemOrPath) const;

	/**
	 * @brief Queue a save on the next Update.
	 * @param path Target path; empty uses `CProject::path` when set. Bare stems
	 * get fileExtension() appended.
	 */
	void requestSave(const std::string& path = {});

	/**
	 * @brief Queue a load on the next Update.
	 * @param path Source path (required). Bare stems get fileExtension() appended.
	 */
	void requestLoad(const std::string& path);

	/**
	 * @brief Register a component codec owned by another pack (or the app).
	 * @details Prefer `project::addSerializer<T>(...)` then this, or pass the
	 * filled `ComponentSerializer`. Owning packs register their portable PODs
	 * here; this pack only walks the registry on save/load.
	 */
	void registerSerializer(project::ComponentSerializer serializer);

	void setRootExtensionWriter(project::ProjectSerializer::RootExtensionWriter writer);
	void setRootExtensionReader(project::ProjectSerializer::RootExtensionReader reader);

	project::ProjectSerializer& serializer() { return m_serializer; }
	const project::ProjectSerializer& serializer() const { return m_serializer; }

  private:
	std::string normalizePath(const std::string& path) const;

	project::ProjectSerializer m_serializer;
	std::string m_fileExtension = ".rig";
	std::string m_pendingSavePath;
	std::string m_pendingLoadPath;
	bool m_saveRequested = false;
	bool m_loadRequested = false;
};

} // namespace rigkit
