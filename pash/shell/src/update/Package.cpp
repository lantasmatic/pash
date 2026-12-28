#include "update/Package.h"

#ifdef PASH_PLATFORM_WINDOWS
#include "platform/WindowsText.h"
#endif

#include <picosha2.h>

#include <fstream>
#include <iterator>

namespace pash::update
{

bool IsPackageFile(std::string_view path)
{
    const bool plugin = path.starts_with("plugins/");
    if (plugin)
    {
        path.remove_prefix(8);
    }
    if (path.empty() || path.front() == '.' || path.back() == '.' ||
        path.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") != path.npos)
    {
        return false;
    }
    if (plugin)
    {
        return path.ends_with(".so") || path.ends_with(".dylib") || path.ends_with(".dll");
    }
    return path == kInventoryFile || path == kExecutable || path == kUpdater || path == "README.md" ||
           path == "ARCHITECTURE.md" || path == "DEVELOPMENT.md" || path.ends_with(".dll") ||
           (path.starts_with("libpash-") && (path.ends_with(".so") || path.ends_with(".dylib")));
}

std::filesystem::file_status PackageStatus(const std::filesystem::path& path)
{
    const auto status = std::filesystem::symlink_status(path);
#ifdef PASH_PLATFORM_WINDOWS
    if (std::filesystem::exists(status))
    {
        const auto attributes = GetFileAttributesW(path.c_str());
        Require(attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_REPARSE_POINT),
                "unsafe package path");
    }
#endif
    return status;
}

bool MatchesDigest(const std::filesystem::path& file, const std::string& digest)
{
    std::ifstream input(file, std::ios::binary);
    return input && picosha2::hash256_hex_string(std::istreambuf_iterator<char>(input),
                                                 std::istreambuf_iterator<char>()) == digest;
}

void WriteFile(const std::filesystem::path& path, const std::string& bytes)
{
    std::ofstream stream;
    stream.exceptions(std::ios::failbit | std::ios::badbit);
    stream.open(path, std::ios::binary);
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    stream.close();
}

Inventory ReadInventory(const std::filesystem::path& path)
{
    Require(std::filesystem::is_regular_file(PackageStatus(path)) && std::filesystem::file_size(path) < 65536,
            "invalid release inventory");
    std::ifstream in(path);
    Inventory result;
    std::getline(in, result.package);
    result.files.emplace(kInventoryFile, "");
    for (std::string line; std::getline(in, line);)
    {
        Require(line.size() > 65 && line.find_first_not_of("0123456789abcdef") == 64 && line[64] == ' ' &&
                    IsPackageFile(line.substr(65)),
                "invalid release file entry");
        const bool inserted = result.files.emplace(line.substr(65), line.substr(0, 64)).second;
        Require(inserted, "invalid release file entry");
    }
    Require(in.eof() && result.files.contains(kExecutable) && result.files.contains(kUpdater),
            "incomplete release inventory");
    return result;
}

} // namespace pash::update
