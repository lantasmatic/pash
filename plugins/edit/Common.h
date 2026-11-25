/**
 * @file Common.h
 * @brief What the one-shot forms of `edit` and its form share.
 */

#pragma once

#include <pash/console/Text.h>
#include <pash/core/Vault.h>
#include <pash/sdk/Error.h>

#include <string>
#include <string_view>

namespace edit
{

inline std::string Quote(std::string_view text)
{
    return "'" + pash::console::EscapeControls(text) + "'";
}

/**
 * @brief Where a new field or note goes: the entry, which must be an entry if it exists, or else can be created in
 * its group. Checked before anything is asked for, so nothing is typed in vain.
 * @return The entry, or null if it is to be created.
 */
inline const pash::core::Entry* CheckTarget(const pash::core::Vault& vault, const pash::core::VaultPath& path)
{
    using pash::sdk::Error;
    using pash::sdk::ExitCode;
    if (const pash::core::Node* node = vault.Find(path))
    {
        if (!node->IsEntry())
        {
            throw Error(ExitCode::Error, Quote(path.ToString()) + " is a group");
        }
        return node->AsEntry();
    }
    const pash::core::Node* parent = vault.Find(path.Parent());
    if (!parent || !parent->IsGroup())
    {
        throw Error(ExitCode::Error, "there is no group " + Quote(path.Parent().ToString()),
                    "create it with 'mkdir -p'");
    }
    return nullptr;
}

} // namespace edit
