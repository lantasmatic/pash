/**
 * @file HelpFormatter.h
 * @brief The layout of every help text pash prints: the global options and each command's (ARCHITECTURE.md §4.3).
 */

#pragma once

#include <CLI/CLI.hpp>

#include <string>

namespace pash::shell
{

/**
 * @brief CLI11's help layout without its "Excludes: ..." notes.
 * @details They crowd the column of option names, and say little: combining arguments that exclude each other is
 * still refused, with a message that names both.
 */
class HelpFormatter final : public CLI::Formatter
{
public:
    std::string make_option_opts(const CLI::Option* option) const override
    {
        std::string text = CLI::Formatter::make_option_opts(option);
        // CLI11 puts the exclusions last.
        if (const std::size_t at = text.find(" " + get_label("Excludes") + ":"); at != std::string::npos)
        {
            text.erase(at);
        }
        return text;
    }
};

} // namespace pash::shell
