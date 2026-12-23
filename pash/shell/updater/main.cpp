// Standalone so even a partially replaced installation can be recovered.

#include "BuildConfig.h"
#include "update/Package.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#ifdef PASH_PLATFORM_WINDOWS
#include "platform/WindowsText.h"
#else
#include <cerrno>
#include <cstdlib>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace pash::update
{

void Require(bool condition, const std::string& message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

namespace
{

bool Probe(const std::filesystem::path& root, const std::string& version)
{
    const std::filesystem::path home = root / kWorkDirectory / "probe";
    std::filesystem::create_directory(home);
    const std::filesystem::path program = root / kExecutable;
#ifdef PASH_PLATFORM_WINDOWS
    SetEnvironmentVariableW(L"PASH_HOME", home.c_str());
    SetEnvironmentVariableW(L"PASH_PLUGIN_PATH", nullptr);
    std::wstring command =
        L"\"" + program.wstring() + L"\" --internal-update-probe " + std::wstring(version.begin(), version.end());
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
                        &child))
    {
        return false;
    }
    CloseHandle(child.hThread);
    WaitForSingleObject(child.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(child.hProcess, &code);
    CloseHandle(child.hProcess);
    return code == 0;
#else
    const pid_t child = fork();
    if (child == 0)
    {
        if (setenv("PASH_HOME", home.c_str(), 1) != 0 || unsetenv("PASH_PLUGIN_PATH") != 0)
        {
            _exit(1);
        }
        execl(program.c_str(), "pash", "--internal-update-probe", version.c_str(), static_cast<char*>(nullptr));
        _exit(1);
    }
    int status = 0;
    if (child < 0)
    {
        return false;
    }
    while (waitpid(child, &status, 0) < 0)
    {
        if (errno != EINTR)
        {
            return false;
        }
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

void Validate(const std::filesystem::path& dir, const Inventory& contents)
{
    Require(std::filesystem::is_directory(std::filesystem::symlink_status(dir / "plugins")),
            "invalid plugin directory");
    for (const auto& [name, digest] : contents.files)
    {
        const std::filesystem::path file = dir / name;
        Require(std::filesystem::is_regular_file(std::filesystem::symlink_status(file)),
                "missing or unsafe file: " + name);
        if (name == kInventoryFile)
        {
            continue;
        }
        Require(MatchesDigest(file, digest), "modified package file: " + name);
    }
}

// Both inventories are saved before the first rename. A backup's existence tells
// recovery which originals moved, even if interrupted during recovery itself.
void Recover(const std::filesystem::path& root)
{
    const std::filesystem::path work = root / kWorkDirectory;
    const Inventory previous = ReadInventory(work / "previous");
    const Inventory next = ReadInventory(work / "incoming");
    Require(std::filesystem::is_directory(std::filesystem::symlink_status(root / "plugins")),
            "invalid plugin directory");
    for (const auto& [name, _] : next.files)
    {
        if (!previous.files.contains(name) && !std::filesystem::exists(work / "new" / name))
        {
            std::filesystem::remove(root / name);
        }
    }
    for (const auto& [name, _] : previous.files)
    {
        const std::filesystem::path backup = work / "old" / name;
        if (std::filesystem::exists(backup))
        {
            std::filesystem::remove(root / name);
            std::filesystem::rename(backup, root / name);
        }
    }
    std::filesystem::remove(work / "journal");
}

void Install(const std::filesystem::path& root, const std::string& version)
{
    const std::filesystem::path work = root / kWorkDirectory;
    const std::filesystem::path stage = work / "new";
    const Inventory previous = ReadInventory(root / kInventoryFile);
    const Inventory next = ReadInventory(stage / kInventoryFile);
    Require(next.package == "pash-" + version + "-" PASH_UPDATE_TARGET, "incorrect staged version");
    Validate(root, previous);
    Validate(stage, next);
    for (const auto& [name, _] : next.files)
    {
        Require(previous.files.contains(name) || !std::filesystem::exists(std::filesystem::symlink_status(root / name)),
                "existing file would be overwritten: " + name);
    }

    std::filesystem::create_directories(work / "old" / "plugins");
    std::filesystem::copy_file(root / kInventoryFile, work / "previous");
    std::filesystem::copy_file(stage / kInventoryFile, work / "incoming");
    WriteFile(work / "journal", version);
    for (const auto& [name, _] : previous.files)
    {
        std::filesystem::rename(root / name, work / "old" / name);
    }
    for (const auto& [name, _] : next.files)
    {
        std::filesystem::rename(stage / name, root / name);
    }
    Require(Probe(root, version), "installed version or plugin check failed");
    std::filesystem::remove(work / "journal");
}

void Finish(const std::filesystem::path& work, const std::string& message)
{
#ifdef PASH_PLATFORM_WINDOWS
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(work))
    {
        if (entry.path().filename() != kUpdater)
        {
            std::filesystem::remove_all(entry.path());
        }
    }
    // The next normal launch reports the result and removes this running copy of the helper.
    WriteFile(work / kFinishedFile, message + "\n");
    std::cerr << message << '\n';
    std::cerr << "pash will finish the update on the next launch.\n";
#else
    std::filesystem::remove_all(work);
    std::cerr << message << '\n';
#endif
}

int Run(int argc, char* argv[])
{
#ifdef PASH_PLATFORM_WINDOWS
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    const std::filesystem::path work = std::filesystem::canonical(path).parent_path();
#else
    const std::filesystem::path work = std::filesystem::canonical(argv[0]).parent_path();
#endif
    Require(work.filename() == kWorkDirectory, "run pash update to install a release");
    const std::filesystem::path root = work.parent_path();
    if (argc == 2 && std::string_view(argv[1]) == "--recover")
    {
        Require(std::filesystem::is_regular_file(work / "journal"), "no interrupted installation");
        Recover(root);
        Finish(work, "Restored previous pash installation.");
        return 0;
    }
    Require(argc >= 3 && std::string_view(argv[1]) == "--install" && !std::filesystem::exists(work / "journal"),
            "invalid update request");
#ifdef PASH_PLATFORM_WINDOWS
    Require(argc == 4, "missing parent process");
    if (const HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, std::stoul(argv[3])))
    {
        const DWORD status = WaitForSingleObject(parent, 30000);
        CloseHandle(parent);
        Require(status == WAIT_OBJECT_0, "pash is still running");
    }
    else
    {
        Require(GetLastError() == ERROR_INVALID_PARAMETER, "cannot wait for pash");
    }
#endif
    try
    {
        Install(root, argv[2]);
    }
    catch (const std::exception& e)
    {
        if (std::filesystem::exists(work / "journal"))
        {
            Recover(root);
        }
        Finish(work, std::string("Update failed: ") + e.what() + ". Previous installation retained.");
        return 1;
    }
    Finish(work, std::string("Successfully updated pash to ") + argv[2] + ".");
    return 0;
}

} // namespace

} // namespace pash::update

int main(int argc, char* argv[])
{
    try
    {
        return pash::update::Run(argc, argv);
    }
    catch (const std::exception& e)
    {
        std::cerr << "pash-updater: " << e.what() << '\n';
        return 1;
    }
}
