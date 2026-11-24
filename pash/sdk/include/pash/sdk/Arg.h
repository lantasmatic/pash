/**
 * @file Arg.h
 * @brief Helpers for reading arguments that several commands share.
 */

#pragma once

#include "pash/sdk/Arguments.h"
#include "pash/sdk/Export.h"

#include <pash/core/VaultPath.h>

#include <string_view>

namespace pash::sdk
{

class Context;

namespace arg
{

/**
 * @brief The entry an EntryScoped command works on (ARCHITECTURE.md §5.7).
 * @details The optional positional `name`, resolved against the current group, or else the entry of the nested
 * `edit` scope. So inside `edit /work/github`, `set password` means `set /work/github password`.
 * @param name The name of an optional positional, declared with `.Kind(sdk::ValueKind::Entry)`.
 * @throws sdk::Error With ExitCode::Usage if neither is given.
 * @throws core::InvalidName If the given path is not valid.
 */
PASH_SDK_API core::VaultPath EntryOrScope(Context& ctx, const Arguments& args, std::string_view name);

} // namespace arg

} // namespace pash::sdk
