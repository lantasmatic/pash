/**
 * @file Package.h
 * @brief Portable package layout and inventory shared by the shell and the standalone updater.
 */

#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>

namespace pash::update
{

inline constexpr char kInventoryFile[] = "pash-files.txt";
inline constexpr char kWorkDirectory[] = ".pash-update";
inline constexpr char kFinishedFile[] = "finished";
#ifdef PASH_PLATFORM_WINDOWS
inline constexpr char kExecutable[] = "pash.exe";
inline constexpr char kUpdater[] = "pash-updater.exe";
inline constexpr char kArchiveExtension[] = ".zip";
#else
inline constexpr char kExecutable[] = "pash";
inline constexpr char kUpdater[] = "pash-updater";
inline constexpr char kArchiveExtension[] = ".tar.gz";
#endif

/// The shell reports an SDK error. The standalone helper has no SDK dependency.
void Require(bool condition, const std::string& message);

/**
 * @brief Only files at the package root and bundled plugin names can be replaced.
 */
bool IsPackageFile(std::string_view path);

/// Inspect a package path without accepting Windows junctions as ordinary directories.
std::filesystem::file_status PackageStatus(const std::filesystem::path& path);

bool MatchesDigest(const std::filesystem::path& file, const std::string& digest);

void WriteFile(const std::filesystem::path& path, const std::string& bytes);

/// The first line names the package. Each remaining line records the SHA-256 and relative path of one file.
struct Inventory
{
    std::string package;
    std::map<std::string, std::string> files;
};

Inventory ReadInventory(const std::filesystem::path& path);

} // namespace pash::update
