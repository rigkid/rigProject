#include "Rigz.h"

#include "core/util/AppPaths.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <miniz.h>
#include <random>
#include <spdlog/spdlog.h>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace rigkit {
namespace project {
namespace {

FILE* openCFile(const fs::path& p, const char* mode) {
#if defined(_WIN32)
	std::wstring wmode;
	for (const char* c = mode; *c; ++c) {
		wmode.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*c)));
	}
	return _wfopen(p.c_str(), wmode.c_str());
#else
	return std::fopen(p.c_str(), mode);
#endif
}

std::string lowerExt(std::string s) {
	for (char& c : s) {
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	return s;
}

bool endsWithCi(const std::string& s, const char* suffix) {
	const std::string needle = suffix;
	if (s.size() < needle.size()) {
		return false;
	}
	return lowerExt(s.substr(s.size() - needle.size())) == lowerExt(needle);
}

bool isIgnoredZipName(const std::string& name) {
	if (name.rfind("__MACOSX/", 0) == 0) {
		return true;
	}
	return name.find("/.DS_Store") != std::string::npos || name == ".DS_Store";
}

bool isRootRigName(const std::string& name) {
	if (name.find('/') != std::string::npos || name.find('\\') != std::string::npos) {
		return false;
	}
	return endsWithCi(name, ".rig") && name.size() > 4;
}

bool safeZipPath(const std::string& name) {
	if (name.empty() || name.front() == '/' || name.find("..") != std::string::npos) {
		return false;
	}
	return true;
}

fs::path makeTempPackageDir() {
	std::error_code ec;
	fs::path tmpRoot = fs::temp_directory_path(ec);
	if (ec || tmpRoot.empty()) {
		tmpRoot = AppPaths::toPath(AppPaths::getUserDataDir()) / "tmp";
	}
	const auto base = tmpRoot / "rigkit-rigz";
	fs::create_directories(base, ec);
	std::mt19937_64 rng{
		static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count())};
	for (int i = 0; i < 64; ++i) {
		const auto dir = base / ("pkg-" + std::to_string(rng()));
		if (fs::create_directory(dir, ec)) {
			return dir;
		}
	}
	const auto fallback = base / ("pkg-" + std::to_string(rng()));
	fs::create_directories(fallback, ec);
	return fallback;
}

PackageOpen openRigzArchive(const std::string& path) {
	PackageOpen out;
	out.displayPath = path;

	std::ifstream in(AppPaths::toPath(path), std::ios::binary);
	if (!in) {
		out.error = "cannot open .rigz";
		return out;
	}
	std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	if (bytes.empty()) {
		out.error = "empty .rigz";
		return out;
	}

	mz_zip_archive zip{};
	if (!mz_zip_reader_init_mem(&zip, bytes.data(), bytes.size(), 0)) {
		out.error = "not a ZIP archive (.rigz)";
		return out;
	}

	const fs::path root = makeTempPackageDir();
	out.packetRoot = AppPaths::fromPath(root);
	out.temporary = true;

	std::string rootRigRel;
	std::error_code ec;
	const mz_uint n = mz_zip_reader_get_num_files(&zip);
	for (mz_uint i = 0; i < n; ++i) {
		mz_zip_archive_file_stat st{};
		if (!mz_zip_reader_file_stat(&zip, i, &st)) {
			continue;
		}
		std::string name = st.m_filename;
		std::replace(name.begin(), name.end(), '\\', '/');
		if (isIgnoredZipName(name) || !safeZipPath(name)) {
			continue;
		}
		if (st.m_is_directory) {
			fs::create_directories(root / AppPaths::toPath(name), ec);
			continue;
		}
		if (isRootRigName(name)) {
			if (!rootRigRel.empty()) {
				mz_zip_reader_end(&zip);
				out.ok = false;
				out.error = "ZIP has multiple root .rig files; there must be exactly one";
				releasePackage(out);
				return out;
			}
			rootRigRel = name;
		}
		const fs::path dest = root / AppPaths::toPath(name);
		fs::create_directories(dest.parent_path(), ec);
		size_t size = 0;
		void* data = mz_zip_reader_extract_to_heap(&zip, i, &size, 0);
		if (!data) {
			mz_zip_reader_end(&zip);
			out.error = "failed to extract " + name;
			releasePackage(out);
			return out;
		}
		{
			std::ofstream file(dest, std::ios::binary);
			file.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
		}
		mz_free(data);
	}
	mz_zip_reader_end(&zip);

	if (rootRigRel.empty()) {
		out.error = "ZIP has no .rig at the archive root";
		releasePackage(out);
		return out;
	}

	out.rigPath = AppPaths::fromPath(root / AppPaths::toPath(rootRigRel));
	out.ok = true;
	spdlog::info("[rigz] extracted {} to {}", path, out.packetRoot);
	return out;
}

} // namespace

bool isRigzPath(const std::string& path) {
	return endsWithCi(path, ".rigz");
}

PackageOpen openPackage(const std::string& path) {
	PackageOpen out;
	out.displayPath = path;
	if (path.empty()) {
		out.error = "empty path";
		return out;
	}
	const fs::path fsPath = AppPaths::toPath(path);
	std::error_code ec;
	if (!fs::exists(fsPath, ec)) {
		out.error = "file not found";
		return out;
	}
	if (isRigzPath(path)) {
		return openRigzArchive(path);
	}
	if (!endsWithCi(path, ".rig")) {
		out.error = "expected .rig or .rigz";
		return out;
	}
	out.rigPath = path;
	out.packetRoot = AppPaths::fromPath(fsPath.parent_path());
	out.ok = true;
	return out;
}

void releasePackage(PackageOpen& opened) {
	if (!opened.temporary || opened.packetRoot.empty()) {
		opened.temporary = false;
		return;
	}
	std::error_code ec;
	fs::remove_all(AppPaths::toPath(opened.packetRoot), ec);
	if (ec) {
		spdlog::warn("[rigz] could not remove temp package {}: {}", opened.packetRoot,
					 ec.message());
	}
	opened.temporary = false;
	opened.packetRoot.clear();
	opened.rigPath.clear();
}

namespace {

std::string zipSlash(std::string s) {
	std::replace(s.begin(), s.end(), '\\', '/');
	return s;
}

bool addFileToZip(mz_zip_archive& zip, const fs::path& src, const std::string& archiveName,
				  std::string* error) {
	const std::string name = zipSlash(archiveName);
	if (name.empty() || !safeZipPath(name)) {
		if (error) {
			*error = "invalid zip path " + name;
		}
		return false;
	}
	std::error_code ec;
	const std::uint64_t size = fs::file_size(src, ec);
	if (ec) {
		if (error) {
			*error = "failed to stat " + name;
		}
		return false;
	}
	FILE* srcFile = openCFile(src, "rb");
	if (!srcFile) {
		if (error) {
			*error = "failed to open " + name;
		}
		return false;
	}
	const mz_bool ok = mz_zip_writer_add_cfile(&zip, name.c_str(), srcFile,
											   static_cast<mz_uint64>(size), nullptr, nullptr, 0,
											   MZ_DEFAULT_COMPRESSION, nullptr, 0, nullptr, 0);
	std::fclose(srcFile);
	if (!ok) {
		if (error) {
			*error = "failed to add " + name;
		}
		return false;
	}
	return true;
}

bool addTreeToZip(mz_zip_archive& zip, const fs::path& root, const std::string& prefix,
				  std::string* error) {
	const fs::path dir = root / AppPaths::toPath(prefix);
	std::error_code ec;
	if (!fs::exists(dir, ec)) {
		return true;
	}
	for (const auto& entry : fs::recursive_directory_iterator(dir, ec)) {
		if (ec) {
			break;
		}
		std::error_code entryEc;
		if (!entry.is_regular_file(entryEc)) {
			continue;
		}
		const fs::path rel = fs::relative(entry.path(), root, ec);
		if (ec || rel.empty()) {
			continue;
		}
		if (!addFileToZip(zip, entry.path(), AppPaths::fromPath(rel), error)) {
			return false;
		}
	}
	return true;
}

} // namespace

bool writeRigz(const std::string& destPath, const std::string& rigPath,
			   const std::string& packetRoot, std::string* error) {
	if (destPath.empty() || rigPath.empty()) {
		if (error) {
			*error = "empty path";
		}
		return false;
	}
	const fs::path destFs = AppPaths::toPath(destPath);
	const fs::path rigFs = AppPaths::toPath(rigPath);
	std::error_code ec;
	if (!fs::exists(rigFs, ec)) {
		if (error) {
			*error = "missing .rig";
		}
		return false;
	}
	if (const auto parent = destFs.parent_path(); !parent.empty()) {
		fs::create_directories(parent, ec);
	}

	// Write beside the target and rename over it only after the archive is
	// finalized, so a failed save leaves the previous .rigz intact.
	const fs::path tmpFs = AppPaths::toPath(destPath + ".tmp");
	fs::remove(tmpFs, ec);
	FILE* outFile = openCFile(tmpFs, "wb");
	if (!outFile) {
		if (error) {
			*error = "cannot create .rigz";
		}
		return false;
	}

	mz_zip_archive zip{};
	if (!mz_zip_writer_init_cfile(&zip, outFile, 0)) {
		std::fclose(outFile);
		fs::remove(tmpFs, ec);
		if (error) {
			*error = "cannot create .rigz";
		}
		return false;
	}

	const std::string rootRig = AppPaths::fromPath(destFs.stem()) + ".rig";
	if (!addFileToZip(zip, rigFs, rootRig, error)) {
		mz_zip_writer_end(&zip);
		std::fclose(outFile);
		fs::remove(tmpFs, ec);
		return false;
	}
	if (!packetRoot.empty()) {
		const fs::path rootFs = AppPaths::toPath(packetRoot);
		if (!addTreeToZip(zip, rootFs, "data", error) ||
			!addTreeToZip(zip, rootFs, "assets", error)) {
			mz_zip_writer_end(&zip);
			std::fclose(outFile);
			fs::remove(tmpFs, ec);
			return false;
		}
	}
	if (!mz_zip_writer_finalize_archive(&zip)) {
		mz_zip_writer_end(&zip);
		std::fclose(outFile);
		fs::remove(tmpFs, ec);
		if (error) {
			*error = "failed to finalize .rigz";
		}
		return false;
	}
	if (!mz_zip_writer_end(&zip)) {
		std::fclose(outFile);
		fs::remove(tmpFs, ec);
		if (error) {
			*error = "failed to close .rigz";
		}
		return false;
	}
	if (std::fclose(outFile) != 0) {
		fs::remove(tmpFs, ec);
		if (error) {
			*error = "failed to flush .rigz";
		}
		return false;
	}
	fs::rename(tmpFs, destFs, ec);
	if (ec) {
		fs::remove(tmpFs, ec);
		if (error) {
			*error = "failed to replace .rigz";
		}
		return false;
	}
	spdlog::info("[rigz] wrote {} (root {})", destPath, rootRig);
	return true;
}

std::string resolvePacketAssetPath(const std::vector<std::string>& roots,
								   const std::string& assetPath) {
	if (assetPath.empty()) {
		return assetPath;
	}
	fs::path p = AppPaths::toPath(assetPath);
	std::error_code ec;
	if (p.is_absolute() || fs::exists(p, ec)) {
		return assetPath;
	}
	for (const auto& root : roots) {
		if (root.empty()) {
			continue;
		}
		const fs::path rootFs = AppPaths::toPath(root);
		const fs::path underData = rootFs / "data" / p;
		if (fs::exists(underData, ec)) {
			return AppPaths::fromPath(underData);
		}
		const fs::path underRoot = rootFs / p;
		if (fs::exists(underRoot, ec)) {
			return AppPaths::fromPath(underRoot);
		}
	}
	return assetPath;
}

std::string resolvePacketAssetPath(const std::string& packetRoot, const std::string& assetPath) {
	return resolvePacketAssetPath(std::vector<std::string>{packetRoot}, assetPath);
}

} // namespace project
} // namespace rigkit
