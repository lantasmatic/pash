/**
 * @file Builtins.h
 * @brief The shell's own commands, packaged as an internal plugin (ARCHITECTURE.md §12.1).
 */

#pragma once

#include <cloader/Loadable.h>

namespace pash::shell::builtins
{

/**
 * @brief Factory of the built-ins plugin, with the same contract as PASH_EXPORT_PLUGIN.
 * @details Loaded through cloader::ClassLoader's function-pointer constructor, so built-ins go through exactly the same
 * handshake, registration and shutdown path as external plugins.
 */
cloader::Loadable* NewInstance(void* args);

} // namespace pash::shell::builtins
