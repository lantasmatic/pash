/**
 * @file ArgParser.h
 * @brief Parses command lines against a command's sdk::ArgSpec, with CLI11 (ARCHITECTURE.md §9.9).
 * @details CLI11 is private to the shell: plugins only declare an ArgSpec and receive sdk::Arguments. This file depends
 * on nothing else in the shell, so the unit tests compile it directly.
 */

#pragma once

#include <pash/sdk/ArgSpec.h>
#include <pash/sdk/Arguments.h>

#include <string>
#include <string_view>
#include <vector>

namespace pash::shell
{

/**
 * @brief The outcome of parsing one command line.
 */
struct ParseResult
{
    enum class Status
    {
        Ok,    ///< `arguments` holds the checked values.
        Help,  ///< `--help` was given; `text` is the help of the selected (sub)command.
        Error, ///< A usage error; `text` describes it.
    };

    Status status = Status::Error;
    sdk::Arguments arguments;
    std::string text;
};

/**
 * @brief Parse a command line.
 * @param spec A validated spec (sdk::ArgSpec::Validate()).
 * @param program The name shown in help and errors, e.g. "pash ls".
 * @param summary The one-line description shown in help.
 * @param args The arguments, without the command name.
 */
ParseResult Parse(const sdk::ArgSpec& spec, std::string_view program, std::string_view summary,
                  const std::vector<std::string>& args);

/**
 * @brief The help text of a command, as `--help` shows it.
 */
std::string Help(const sdk::ArgSpec& spec, std::string_view program, std::string_view summary);

} // namespace pash::shell
