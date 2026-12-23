#include "Paths.h"

#include "platform/Platform.h"

#include <pash/sdk/Error.h>

#include <system_error>

namespace pash::shell
{

namespace
{

std::filesystem::path Normalise(const std::filesystem::path& path)
{
    std::error_code error;
    std::filesystem::path absolute = std::filesystem::absolute(path, error);
    if (error)
    {
        absolute = path;
    }
    absolute = absolute.lexically_normal();
    // "/a/b/" normalises to "/a/b/"; drop the empty last element so the path names the directory itself.
    if (!absolute.has_filename() && absolute.has_relative_path())
    {
        absolute = absolute.parent_path();
    }
    return absolute;
}

} // namespace

std::string_view ToString(HomeSource source) noexcept
{
    switch (source)
    {
    case HomeSource::Option:
        return "--home";
    case HomeSource::Environment:
        return "PASH_HOME";
    case HomeSource::Portable:
        return "portable";
    case HomeSource::Config:
        return "default-home";
    case HomeSource::Default:
        return "default";
    }
    return "unknown";
}

DataHome ResolveHome(const std::optional<std::filesystem::path>& option, const platform::EnvironmentLookup& env,
                     const std::filesystem::path& executableDirectory,
                     const std::optional<std::filesystem::path>& configured)
{
    if (option && !option->empty())
    {
        return { Normalise(*option), HomeSource::Option };
    }
    if (const auto variable = env("PASH_HOME"); variable && !variable->empty())
    {
        return { Normalise(std::filesystem::path(*variable)), HomeSource::Environment };
    }
    std::error_code error;
    if (!executableDirectory.empty() && std::filesystem::is_directory(executableDirectory / "vault", error))
    {
        return { Normalise(executableDirectory), HomeSource::Portable };
    }
    if (configured && !configured->empty())
    {
        return { Normalise(*configured), HomeSource::Config };
    }
    if (const auto fallback = platform::DefaultDataHome(env))
    {
        return { Normalise(*fallback), HomeSource::Default };
    }
    throw sdk::Error(sdk::ExitCode::Error, "cannot find a directory for pash's data",
                     "set PASH_HOME or pass --home DIR");
}

std::filesystem::path ExpandHome(std::string_view value, const std::filesystem::path& userHome)
{
    const std::filesystem::path path(std::u8string(value.begin(), value.end()));
    if (path.is_absolute())
    {
        return path;
    }
    auto result = userHome;
    for (auto it = path.begin(); it != path.end(); ++it)
    {
        if (it != path.begin() || *it != "~")
        {
            result /= *it;
        }
    }
    return result;
}

std::filesystem::path VaultRoot(const std::filesystem::path& home)
{
    return home / "vault";
}

std::filesystem::path UserPluginDir(const std::filesystem::path& home)
{
    return home / "plugins";
}

std::filesystem::path ConfigFile(const std::filesystem::path& home)
{
    return home / ".pash.conf";
}

void CreatePrivateDirectories(const std::filesystem::path& directory)
{
    std::filesystem::path partial;
    for (const std::filesystem::path& part : directory)
    {
        partial /= part;
        if (partial.has_relative_path())
        {
            platform::CreatePrivateDirectory(partial);
        }
    }
}

} // namespace pash::shell
