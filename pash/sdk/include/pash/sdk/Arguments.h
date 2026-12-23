/**
 * @file Arguments.h
 * @brief The parsed arguments a command receives (ARCHITECTURE.md §9.9).
 */

#pragma once

#include "pash/sdk/ArgSpec.h"
#include "pash/sdk/Export.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace pash::sdk
{

/**
 * @brief The values of one command line, looked up by the names declared in the ArgSpec.
 * @details The host parses the command line against the command's spec and checks every value (types, ranges, choices,
 * counts) before Command::Required() and Command::Run() see it, so commands never need to report usage errors for
 * declared constraints. Looking up a name the spec does not declare is a bug in the plugin and throws
 * std::logic_error, as does reading an argument the wrong way (e.g. Flag() on an option). Names declared under a
 * subcommand that was not chosen are simply absent.
 *
 * Plugin unit tests can build one by hand:
 * @code{.cpp}
 * sdk::ArgSpec spec;
 * command.Define(spec);
 * sdk::Arguments args(spec);
 * args.AddValue("entry", "/work/github");
 * args.AddOccurrence("show");
 * command.Run(ctx, args);
 * @endcode
 * @ingroup sdk_api
 */
class PASH_SDK_API Arguments
{
public:
    /**
     * @brief No declared names.
     */
    Arguments();

    /**
     * @brief Declare the names of a spec, with their defaults.
     * @param spec The command's spec.
     * @param subcommands The chosen subcommand path, outermost first, e.g. {"rename"} for `field rename OLD NEW`.
     * @throws std::invalid_argument If the path does not name subcommands of the spec.
     */
    explicit Arguments(const ArgSpec& spec, std::vector<std::string> subcommands = {});

    ~Arguments();
    Arguments(const Arguments&);
    Arguments& operator=(const Arguments&);
    Arguments(Arguments&&) noexcept;
    Arguments& operator=(Arguments&&) noexcept;

    // ---------- written by the host's parser (and by plugin unit tests)

    /**
     * @brief Record one occurrence of a flag.
     */
    void AddOccurrence(std::string_view name);

    /**
     * @brief Record one value of an option, a positional or the rest.
     * @note Direct construction for tests bypasses command-line parsing. Use the shell fixture to test validation.
     */
    void AddValue(std::string_view name, std::string value);

    // ---------- read by commands

    /**
     * @brief Whether the argument was given on the command line. Defaults do not count.
     */
    bool Has(std::string_view name) const;

    /**
     * @brief Whether a flag was given at least once.
     */
    bool Flag(std::string_view name) const;

    /**
     * @brief How often a flag was given, or how many values an option, positional or the rest received.
     */
    std::size_t Count(std::string_view name) const;

    /**
     * @brief The first value, else the default, else nothing. The view borrows this object.
     * Finish adding values before taking views and copy any non-secret text needed after dispatch.
     */
    std::optional<std::string_view> Get(std::string_view name) const;

    /**
     * @brief The first value, else the default, else `fallback`.
     * @return A view into the arguments or the caller's fallback. Keep both alive while using it.
     */
    std::string_view GetOr(std::string_view name, std::string_view fallback) const;

    /**
     * @brief The first value or the default of an argument declared with Integer(), or nothing.
     */
    std::optional<std::int64_t> GetInteger(std::string_view name) const;

    /**
     * @brief The first value or the default of an argument declared with Integer().
     * @throws std::logic_error If it has neither: declare it Required() or give it a Default().
     */
    std::int64_t Integer(std::string_view name) const;

    /**
     * @brief Every value given, in command-line order. Defaults are not included.
     */
    const std::vector<std::string>& All(std::string_view name) const;

    /**
     * @brief The chosen subcommand at a depth (0 is the first level), or empty.
     */
    std::string_view Subcommand(std::size_t depth = 0) const noexcept;

    /**
     * @brief The chosen subcommand path, outermost first.
     */
    const std::vector<std::string>& Subcommands() const noexcept;

private:
    struct Slot
    {
        ArgDef::Form form = ArgDef::Form::Flag;
        ValueType type = ValueType::String;
        std::optional<std::string> defaultValue;
        std::size_t occurrences = 0;
        std::vector<std::string> values;
    };

    void Declare(const ArgSpec& spec);

    void DeclareAbsent(const ArgSpec& spec);

    /**
     * @brief The slot of a name, or null if the name belongs to a subcommand that was not chosen.
     * @throws std::logic_error If the name is not declared at all.
     */
    const Slot* Find(std::string_view name) const;

    Slot& FindForWriting(std::string_view name);

    std::map<std::string, Slot, std::less<>> _slots;
    std::set<std::string, std::less<>> _absent; ///< Declared under subcommands that were not chosen.
    std::vector<std::string> _subcommands;
};

} // namespace pash::sdk
