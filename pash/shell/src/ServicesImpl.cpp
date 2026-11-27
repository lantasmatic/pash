#include "ServicesImpl.h"

#include "ProfileStore.h"

#include <pash/algo/SecureString.h>
#include <pash/console/Secret.h>
#include <pash/console/Text.h>
#include <pash/core/Error.h>
#include <pash/sdk/Error.h>

#include <stdexcept>
#include <string>
#include <utility>

namespace pash::shell
{

namespace
{

/**
 * @brief Whether a program is given as a path relative to the current directory, which RunProcess() refuses: what
 * it names would depend on where pash was started.
 */
bool IsRelativePath(std::string_view program)
{
#ifdef PASH_PLATFORM_WINDOWS
    const bool hasDirectory =
        program.find_first_of("/\\") != std::string_view::npos || (program.size() >= 2 && program[1] == ':');
#else
    const bool hasDirectory = program.find('/') != std::string_view::npos;
#endif
    const std::u8string text(program.begin(), program.end());
    return hasDirectory && !std::filesystem::path(text).is_absolute();
}

/**
 * @brief Collects a program's output in a plain string: what git prints is not secret, and may be large.
 */
class StringSink final : public console::SecretSink
{
public:
    explicit StringSink(std::string& text) noexcept : _text(text)
    {
    }

    void Append(std::string_view text) override
    {
        _text.append(text);
    }

    void Truncate(std::size_t size) noexcept override
    {
        if (size < _text.size())
        {
            _text.resize(size);
        }
    }

    void Clear() noexcept override
    {
        _text.clear();
    }

    std::string_view View() const noexcept override
    {
        return _text;
    }

private:
    std::string& _text;
};

/**
 * @brief A staging directory of the ProfileStore, removed unless it is published.
 */
class Draft final : public sdk::ProfileDraft
{
public:
    Draft(const ProfileStore& store, std::string name)
        : _store(store), _name(std::move(name)), _directory(store.CreateStaging(_name))
    {
    }

    Draft(const Draft&) = delete;
    Draft& operator=(const Draft&) = delete;

    ~Draft() override
    {
        if (!_published)
        {
            try
            {
                platform::RemoveTree(_directory);
            }
            catch (const std::exception&)
            {
                // Left behind, hidden: List() never shows it.
            }
        }
    }

    const std::string& Name() const override
    {
        return _name;
    }

    const std::filesystem::path& Directory() const override
    {
        return _directory;
    }

    sdk::ProfileInfo Publish() override
    {
        const ProfileEntry entry = _store.Publish(_directory, _name);
        _published = true;
        const core::VaultStore store(entry.directory);
        return { entry.name, store.Directory(), store.DatabaseFile() };
    }

private:
    const ProfileStore& _store;
    std::string _name;
    std::filesystem::path _directory;
    bool _published = false;
};

platform::ChildStream ToChildStream(sdk::ProcessStream stream) noexcept
{
    return stream == sdk::ProcessStream::Inherit ? platform::ChildStream::Inherit : platform::ChildStream::Null;
}

} // namespace

ServicesImpl::~ServicesImpl() = default;

void ServicesImpl::SetClipboard(sdk::Clipboard* clipboard) noexcept
{
    _clipboard = clipboard;
}

void ServicesImpl::SetNestedRunner(NestedRunner runner)
{
    _nested = std::move(runner);
}

sdk::Clipboard& ServicesImpl::GetClipboard()
{
    if (!_clipboard)
    {
        throw sdk::Error(sdk::ExitCode::Error, "no clipboard is available");
    }
    return *_clipboard;
}

sdk::ExitCode ServicesImpl::RunNested(const sdk::NestedShellSpec& spec)
{
    if (!_nested)
    {
        throw sdk::Error(sdk::ExitCode::Error, "nested shells are not available");
    }
    return _nested(spec);
}

void ServicesImpl::SetInputReader(InputReader reader)
{
    _input = std::move(reader);
}

void ServicesImpl::SetSpawner(platform::Spawner spawner)
{
    _spawn = std::move(spawner);
}

void ServicesImpl::SetProfiles(const ProfileStore* profiles) noexcept
{
    _profiles = profiles;
}

std::unique_ptr<sdk::ProfileDraft> ServicesImpl::DraftProfile(std::string_view name)
{
    if (!_profiles)
    {
        throw sdk::Error(sdk::ExitCode::Error, "profiles cannot be created here");
    }
    return std::make_unique<Draft>(*_profiles, std::string(name));
}

std::string ServicesImpl::DeviceName()
{
    std::string host = platform::HostName();
    return host.substr(0, host.find('.'));
}

std::optional<std::filesystem::path> ServicesImpl::FindProgram(std::string_view name)
{
    if (IsRelativePath(name))
    {
        return std::nullopt;
    }
    return platform::FindProgram(name);
}

sdk::ProcessResult ServicesImpl::RunProcess(const sdk::ProcessSpec& spec)
{
    if (spec.argv.empty())
    {
        throw std::invalid_argument("RunProcess: no program given");
    }
    if (spec.stderrMode == sdk::ProcessStream::Capture)
    {
        throw std::invalid_argument("RunProcess: only standard output can be captured");
    }
    const std::string shown = console::EscapeControls(spec.argv.front());
    if (IsRelativePath(spec.argv.front()))
    {
        throw sdk::Error(sdk::ExitCode::Error, "cannot run '" + shown + "': it is a relative path",
                         "give an absolute path, or a name to look up in PATH");
    }

    sdk::ProcessResult result;
    StringSink output(result.output);
    platform::SpawnSpec child;
    child.argv = spec.argv;
    child.environment = spec.environment;
    child.unsetEnvironment = spec.unsetEnvironment;
    if (spec.stdoutMode == sdk::ProcessStream::Capture)
    {
        child.output = &output;
    }
    child.stdoutMode = ToChildStream(spec.stdoutMode);
    child.stderrMode = ToChildStream(spec.stderrMode);
    child.maxOutput = spec.maxOutput;
    child.foreground = true;

    platform::SpawnResult ended;
    try
    {
        ended = _spawn ? _spawn(child) : platform::Spawn(child);
    }
    catch (const core::IoError& e)
    {
        throw sdk::Error(sdk::ExitCode::Error, console::EscapeControls(e.what()));
    }
    result.exitCode = ended.exitCode;
    result.interrupted = ended.interrupted;
    result.outputTruncated = ended.outputTruncated;
    return result;
}

bool ServicesImpl::ReadInputLine(console::SecretSink& out)
{
    out.Clear();
    return _input && _input(out);
}

void ServicesImpl::ReadInput(console::SecretSink& out, std::size_t limit)
{
    out.Clear();
    if (!_input)
    {
        return;
    }
    algo::SecureString line;
    console::SecretSinkFor sink(line);
    for (bool first = true; _input(sink); first = false)
    {
        if (out.Size() + line.Size() + (first ? 0 : 1) > limit)
        {
            out.Clear();
            throw sdk::Error(sdk::ExitCode::Error, "the input is longer than " + std::to_string(limit) + " bytes");
        }
        if (!first)
        {
            out.Append("\n");
        }
        out.Append(line.View());
    }
}

} // namespace pash::shell
