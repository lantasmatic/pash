#include "Repo.h"

#include <pash/console/Style.h>
#include <pash/console/Text.h>
#include <pash/core/Error.h>
#include <pash/core/Files.h>
#include <pash/core/VaultHeader.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <fstream>
#include <iterator>
#include <span>
#include <system_error>
#include <utility>

namespace pash::plugins::git
{

namespace
{

/// Only the vault and its attachments are shared; nothing else that lands in the directory is.
constexpr std::string_view kIgnoreFile = "# Written by pash: git keeps only the vault and its attachments.\n"
                                         "/*\n"
                                         "!/pash.db\n"
                                         "!/archive/\n"
                                         "!/.gitignore\n"
                                         "!/.gitattributes\n";

constexpr std::string_view kAttributesFile = "# Written by pash: the vault is binary, and no file is converted.\n"
                                             "* -text\n"
                                             "pash.db binary\n";

/// In `.git/info/attributes`: never pushed or pulled, and it outranks any `.gitattributes` a remote brings, so no
/// filter, encoding or line-ending conversion ever touches the vault.
constexpr std::string_view kInfoAttributesFile =
    "# Written by pash, and never shared: it outranks any .gitattributes.\n"
    "* -text -filter -ident -working-tree-encoding\n"
    "pash.db binary\n";

std::string Trimmed(std::string text)
{
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
    {
        text.pop_back();
    }
    return text;
}

std::size_t ParseCount(std::string_view text, std::string_view what)
{
    std::size_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size())
    {
        throw sdk::Error(sdk::ExitCode::Error, "git gave an unexpected " + std::string(what) + ": " + Quote(text));
    }
    return value;
}

bool Exists(const std::filesystem::path& path)
{
    std::error_code error;
    return std::filesystem::exists(std::filesystem::symlink_status(path, error));
}

std::string ReadText(const std::filesystem::path& file)
{
    std::ifstream in(file, std::ios::binary);
    return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}

void WriteText(const std::filesystem::path& file, std::string_view text)
{
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
    out.close();
    if (!out)
    {
        throw core::IoError("cannot write '" + PathText(file) + "'");
    }
}

/// Like git: a URL has "://"; "host:path" is ssh; anything else, and a drive letter on Windows, is a local path.
bool IsLocalPath(std::string_view url)
{
    if (url.find("://") != std::string_view::npos)
    {
        return false;
    }
    const std::size_t colon = url.find(':');
    if (colon == std::string_view::npos)
    {
        return true;
    }
#ifdef PASH_PLATFORM_WINDOWS
    if (colon == 1 && std::isalpha(static_cast<unsigned char>(url[0])))
    {
        return true;
    }
    const std::size_t slash = url.find_first_of("/\\");
#else
    const std::size_t slash = url.find('/');
#endif
    return slash != std::string_view::npos && slash < colon;
}

} // namespace

// ---------- free helpers

std::string CheckUrl(std::string_view url)
{
    if (url.empty())
    {
        throw sdk::Error(sdk::ExitCode::Usage, "the URL is empty");
    }
    if (url.front() == '-')
    {
        throw sdk::Error(sdk::ExitCode::Usage, "a URL cannot start with '-'");
    }
    if (std::any_of(url.begin(), url.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; }))
    {
        throw sdk::Error(sdk::ExitCode::Usage, "the URL has control characters");
    }
    std::string lower(url);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower.starts_with("ext::") || lower.starts_with("fd::"))
    {
        throw sdk::Error(sdk::ExitCode::Usage, "the ext:: and fd:: transports run commands, so pash refuses them");
    }
    if (IsLocalPath(url))
    {
        const std::u8string text(url.begin(), url.end());
        return PathText(std::filesystem::absolute(std::filesystem::path(text)).lexically_normal());
    }
    return std::string(url);
}

std::string MaskUrl(std::string_view url)
{
    const std::size_t scheme = url.find("://");
    if (scheme == std::string_view::npos)
    {
        return std::string(url);
    }
    const std::size_t start = scheme + 3;
    const std::size_t end = std::min(url.find_first_of("/?#", start), url.size());
    const std::size_t at = url.substr(start, end - start).rfind('@');
    if (at == std::string_view::npos)
    {
        return std::string(url);
    }
    return std::string(url.substr(0, start)) + "***" + std::string(url.substr(start + at));
}

std::string Count(std::size_t n, std::string_view noun)
{
    return std::to_string(n) + " " + std::string(noun) + (n == 1 ? "" : "s");
}

std::string Quote(std::string_view text)
{
    return "'" + console::EscapeControls(text) + "'";
}

void Notice(sdk::Context& ctx, std::string_view message)
{
    ctx.GetConsole().Err() << console::Styled{ "pash:", console::styles::Hint } << ' ' << message << '\n';
}

void RemoveTree(const std::filesystem::path& path) noexcept
{
    std::error_code error;
    for (auto it = std::filesystem::recursive_directory_iterator(path, error);
         !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error))
    {
        std::error_code ignored;
        if (!it->is_symlink(ignored))
        {
            std::filesystem::permissions(it->path(), std::filesystem::perms::owner_write,
                                         std::filesystem::perm_options::add, ignored);
        }
    }
    std::filesystem::remove_all(path, error);
}

// ---------- Repo

Repo::Repo(sdk::Context& ctx) : Repo(ctx, ctx.GetProfile())
{
}

Repo::Repo(sdk::Context& ctx, sdk::ProfileInfo profile)
    : _ctx(ctx), _profile(std::move(profile)),
      _git(ctx, _profile.directory, Scope::Repository, CommitIdentity(ctx, _profile.name))
{
}

bool Repo::Exists() const
{
    return git::Exists(Directory() / ".git");
}

void Repo::Require() const
{
    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::symlink_status(Directory() / ".git", error);
    if (!std::filesystem::exists(status))
    {
        throw sdk::Error(sdk::ExitCode::Error, "profile " + Quote(_profile.name) + " is not a git repository",
                         "make it one with: git init [URL]");
    }
    if (!std::filesystem::is_directory(status))
    {
        throw sdk::Error(sdk::ExitCode::Error,
                         "'.git' in profile " + Quote(_profile.name) +
                             " is not a directory: pash uses only a repository of its own",
                         "move it away from " + Quote(PathText(Directory())) + ", then run: git init [URL]");
    }
}

void Repo::RequireVault() const
{
    if (!git::Exists(_profile.vaultFile))
    {
        throw sdk::Error(sdk::ExitCode::Error, "profile " + Quote(_profile.name) + " has no vault to commit");
    }
}

std::string Repo::RequireCommittable()
{
    Require();
    RequireVault();
    if (const std::optional<std::string> operation = UnfinishedOperation())
    {
        throw sdk::Error(sdk::ExitCode::Error,
                         *operation + " started with git itself is not finished in profile " + Quote(_profile.name),
                         "finish it or abort it with git, in " + Quote(PathText(Directory())));
    }
    return Branch(); // a commit on no branch would be lost at the next checkout
}

std::optional<std::string> Repo::CurrentBranch()
{
    sdk::ProcessResult result = _git.Try(
        { .args = { "symbolic-ref", "-q", "--short", "HEAD" }, .err = sdk::ProcessStream::Null, .readOnly = true });
    if (result.exitCode != 0)
    {
        return std::nullopt;
    }
    return Trimmed(std::move(result.output));
}

std::string Repo::Branch()
{
    std::optional<std::string> branch = CurrentBranch();
    if (!branch)
    {
        throw sdk::Error(sdk::ExitCode::Error, "the repository of profile " + Quote(_profile.name) + " is on no branch",
                         "put it back on a branch with git itself, in " + Quote(PathText(Directory())));
    }
    return std::move(*branch);
}

bool Repo::HasCommits()
{
    return _git.Holds({ "rev-parse", "--verify", "-q", "HEAD^{commit}" });
}

std::optional<std::string> Repo::UnfinishedOperation() const
{
    const std::filesystem::path dir = Directory() / ".git";
    if (git::Exists(dir / "MERGE_HEAD"))
    {
        return "a merge";
    }
    if (git::Exists(dir / "rebase-merge") || git::Exists(dir / "rebase-apply"))
    {
        return "a rebase";
    }
    if (git::Exists(dir / "CHERRY_PICK_HEAD"))
    {
        return "a cherry-pick";
    }
    if (git::Exists(dir / "REVERT_HEAD"))
    {
        return "a revert";
    }
    return std::nullopt;
}

std::optional<std::string> Repo::RemoteUrl()
{
    sdk::ProcessResult result = _git.Try({ .args = { "config", "--get", "remote." + std::string(kRemote) + ".url" },
                                           .err = sdk::ProcessStream::Null,
                                           .readOnly = true });
    if (result.exitCode != 0)
    {
        return std::nullopt;
    }
    return Trimmed(std::move(result.output));
}

std::string Repo::RemoteRef(std::string_view branch)
{
    return "refs/remotes/" + std::string(kRemote) + "/" + std::string(branch);
}

std::string Repo::RemoteName(std::string_view branch)
{
    return std::string(kRemote) + "/" + std::string(branch);
}

bool Repo::HasCommit(const std::string& ref)
{
    return _git.Holds({ "rev-parse", "--verify", "-q", ref + "^{commit}" });
}

Counts Repo::Compare(const std::string& ref)
{
    const std::string counts = _git.Query({ "rev-list", "--left-right", "--count", "HEAD..." + ref });
    const std::size_t tab = counts.find('\t');
    if (tab == std::string::npos)
    {
        throw sdk::Error(sdk::ExitCode::Error, "git gave unexpected counts: " + Quote(counts));
    }
    return { ParseCount(std::string_view(counts).substr(0, tab), "count"),
             ParseCount(std::string_view(counts).substr(tab + 1), "count") };
}

bool Repo::SharesHistory(const std::string& ref)
{
    return _git.Holds({ "merge-base", "HEAD", ref });
}

std::optional<std::string> Repo::BlobId(const std::string& commit, std::string_view path)
{
    sdk::ProcessResult result = _git.Try({ .args = { "rev-parse", "--verify", "-q", commit + ":" + std::string(path) },
                                           .err = sdk::ProcessStream::Null,
                                           .readOnly = true });
    if (result.exitCode != 0)
    {
        return std::nullopt;
    }
    return Trimmed(std::move(result.output));
}

void Repo::CheckVaultIn(const std::string& commit, std::string_view label)
{
    (void)VaultIn(commit, label);
}

std::string Repo::VaultIn(const std::string& commit, std::string_view label)
{
    std::optional<std::string> bytes = VaultIfAnyIn(commit, label);
    if (!bytes)
    {
        throw sdk::Error(sdk::ExitCode::Error, std::string(label) + " has no vault",
                         "keep this device's vault there with: git sync --keep-local");
    }
    return std::move(*bytes);
}

std::optional<std::string> Repo::VaultIfAnyIn(const std::string& commit, std::string_view label)
{
    const std::optional<std::string> blob = BlobId(commit, kVaultName);
    if (!blob)
    {
        return std::nullopt;
    }
    const std::size_t size = ParseCount(_git.Query({ "cat-file", "-s", *blob }), "size");
    if (size > core::kMaxVaultFileSize)
    {
        throw sdk::Error(sdk::ExitCode::Error, "the vault on " + std::string(label) + " is larger than any pash vault",
                         "nothing was changed");
    }
    // `cat-file blob` applies no filter or conversion: these are the bytes as committed.
    const std::string bytes = _git.Run({ .args = { "cat-file", "blob", *blob }, .readOnly = true, .maxOutput = size });
    try
    {
        (void)core::ReadVaultHeader(std::as_bytes(std::span(bytes.data(), bytes.size())));
    }
    catch (const core::FormatError& e)
    {
        throw sdk::Error(sdk::ExitCode::Error, "the vault on " + std::string(label) + " cannot be used: " + e.what(),
                         "nothing was changed");
    }
    return bytes;
}

void Repo::BackUpVault() const
{
    const std::vector<std::byte> bytes = core::ReadFile(_profile.vaultFile, core::kMaxVaultFileSize);
    core::WriteFileAtomically(Directory() / "pash.db.bak", bytes);
}

std::vector<std::filesystem::path> Repo::WriteSetupFiles() const
{
    std::vector<std::filesystem::path> created;
    for (const auto& [name, text] :
         { std::pair{ ".gitignore", kIgnoreFile }, std::pair{ ".gitattributes", kAttributesFile } })
    {
        const std::filesystem::path file = Directory() / name;
        if (!git::Exists(file))
        {
            WriteText(file, text);
            created.push_back(file);
        }
    }
    WriteInfoAttributes();
    return created;
}

void Repo::WriteInfoAttributes() const
{
    const std::filesystem::path info = Directory() / ".git" / "info";
    std::filesystem::create_directories(info);
    if (ReadText(info / "attributes") != kInfoAttributesFile)
    {
        WriteText(info / "attributes", kInfoAttributesFile);
    }
}

std::vector<std::string> Repo::TrackedPaths()
{
    static const std::vector<std::string> kManaged = { ".gitattributes", ".gitignore", "archive",
                                                       std::string(kVaultName) };
    std::vector<std::string> args = { "ls-files", "-z", "--" };
    args.insert(args.end(), kManaged.begin(), kManaged.end());
    const std::string tracked = _git.Run({ .args = args, .readOnly = true });

    std::vector<std::string> paths;
    for (const std::string& path : kManaged)
    {
        bool known = git::Exists(Directory() / path);
        for (std::size_t at = 0; !known && at < tracked.size();)
        {
            const std::size_t end = std::min(tracked.find('\0', at), tracked.size());
            const std::string_view file = std::string_view(tracked).substr(at, end - at);
            known = file == path || file.starts_with(path + "/");
            at = end + 1;
        }
        if (known)
        {
            paths.push_back(path);
        }
    }
    return paths;
}

bool Repo::HasChanges()
{
    const std::vector<std::string> paths = TrackedPaths();
    if (paths.empty())
    {
        return false;
    }
    std::vector<std::string> args = { "status", "--porcelain", "-z", "--untracked-files=all", "--" };
    args.insert(args.end(), paths.begin(), paths.end());
    return !_git.Run({ .args = args, .readOnly = true }).empty();
}

bool Repo::Commit(std::optional<std::string_view> message)
{
    (void)WriteSetupFiles();
    const std::string_view fallback = HasCommits() ? kUpdateMessage : kFirstMessage;
    return CommitChanges(message.value_or(fallback));
}

bool Repo::Stage()
{
    const std::vector<std::string> paths = TrackedPaths();
    if (paths.empty())
    {
        return false;
    }
    std::vector<std::string> add = { "add", "-A", "-f", "--" };
    add.insert(add.end(), paths.begin(), paths.end());
    _git.Run({ .args = add, .out = sdk::ProcessStream::Null });
    return true;
}

std::string Repo::MakeCommit(const std::string& tree, const std::vector<std::string>& parents,
                             const std::string& message)
{
    std::vector<std::string> args = { "commit-tree", tree };
    for (const std::string& parent : parents)
    {
        args.insert(args.end(), { "-p", parent });
    }
    args.insert(args.end(), { "-m", message });
    return Trimmed(_git.Run({ .args = args }));
}

void Repo::MoveBranch(const std::string& commit, const std::string& from, const std::string& why)
{
    // Compare and swap: only if the branch is still where this command found it.
    _git.Run({ .args = { "update-ref", "-m", "pash: " + why, "HEAD", commit, from }, .out = sdk::ProcessStream::Null });
}

bool Repo::CommitChanges(std::string_view message)
{
    if (!Stage())
    {
        return false;
    }
    if (HasCommits() && _git.Holds({ "diff", "--cached", "--quiet" }))
    {
        return false;
    }
    _git.Run(
        { .args = { "commit", "--no-verify", "-q", "-m", std::string(message) }, .out = sdk::ProcessStream::Null });
    return true;
}

} // namespace pash::plugins::git
