/**
 * @file Release.h
 * @brief GitHub release discovery and verification for the update command.
 */

#pragma once

#include "platform/Platform.h"

#include <array>
#include <filesystem>
#include <iosfwd>
#include <set>
#include <string>
#include <string_view>

namespace pash::update
{

extern const char kDownloadHint[];

using Version = std::array<unsigned, 3>;

/// Parse a stable major.minor.patch version without its tag prefix.
Version ParseVersion(std::string_view text);

struct Release
{
    std::string version;
    std::string notes;
    std::set<std::string> assets;
    std::filesystem::path localDir{};
};

Release ParseRelease(std::string_view json);

/// Fetch the latest stable release without downloading any assets.
Release Latest(const shell::platform::Spawner& spawn);

/// Read a local test manifest without contacting GitHub.
Release Local(const std::filesystem::path& directory);

/// Verify the archive and stage it under work/new. Remote manifests always require a signature.
void Stage(const Release& release, const std::filesystem::path& work, const shell::platform::Spawner& spawn,
           std::string_view publicKey);

/// Copy the installed helper, falling back to the verified staged release for repairs.
std::filesystem::path CopyUpdater(const std::filesystem::path& root);

/// Report a finished Windows update once and remove the files the running helper had to leave behind.
void CleanupUpdate(const std::filesystem::path& root, std::ostream& err);

} // namespace pash::update
