/**
 * @file Options.h
 * @brief The global options of the pash command line (ARCHITECTURE.md §4.2).
 */

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace pash::shell
{

struct GlobalOptions
{
    std::optional<std::string> user;             ///< -u, --user
    std::optional<std::filesystem::path> home;   ///< --home
    std::optional<std::filesystem::path> config; ///< --config
    bool passwordStdin = false;                  ///< --password-stdin
    std::optional<int> passwordFd;               ///< --password-fd
    bool yes = false;                            ///< -y, --yes
    bool quiet = false;                          ///< -q, --quiet
    int verbosity = 0;                           ///< -v, counted
    std::string color = "auto";                  ///< --color
    bool colorGiven = false;                     ///< whether --color was on the command line (it beats .pash.conf)
    std::vector<std::string> pluginDirs;         ///< --plugin-dir, repeatable
    bool noPlugins = false;                      ///< --no-plugins
};

} // namespace pash::shell
