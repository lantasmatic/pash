#include "CommandTest.h"

#include <algorithm>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace pash;
using namespace pash::shell;
using namespace pash::shell::test;

namespace
{

std::vector<std::string> Lines(const std::string& text)
{
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);)
    {
        lines.push_back(line);
    }
    return lines;
}

bool Any(const std::string& text, std::string_view set)
{
    return text.find_first_of(set) != std::string::npos;
}

} // namespace

TEST_CASE("generate makes a password of 20 characters with every kind of character")
{
    CommandFixture f;
    CHECK(f.Run({ "generate" }) == sdk::ExitCode::Ok);
    const std::vector<std::string> lines = Lines(f.Out());
    REQUIRE(lines.size() == 1);
    const std::string& password = lines[0];
    CHECK(password.size() == 20);
    CHECK(Any(password, "ABCDEFGHIJKLMNOPQRSTUVWXYZ"));
    CHECK(Any(password, "abcdefghijklmnopqrstuvwxyz"));
    CHECK(Any(password, "0123456789"));
    CHECK(Any(password, "!#$%&()*+,-./:;<=>?@[]^_{|}~"));
    CHECK_FALSE(Any(password, " '\"\\`")); // nothing a shell would trip on
    CHECK(f.source->requests.empty());
}

TEST_CASE("generate takes a length, a count and the kinds to leave out")
{
    CommandFixture f;
    CHECK(f.Run({ "gen", "-l", "8", "-n", "5" }) == sdk::ExitCode::Ok);
    std::vector<std::string> lines = Lines(f.Out());
    REQUIRE(lines.size() == 5);
    CHECK(std::all_of(lines.begin(), lines.end(), [](const std::string& line) { return line.size() == 8; }));
    CHECK(std::set<std::string>(lines.begin(), lines.end()).size() == 5);

    f.ClearOutput();
    CHECK(f.Run({ "generate", "--no-symbols", "--no-digits", "--no-upper", "-l", "64", "-n", "20" }) ==
          sdk::ExitCode::Ok);
    for (const std::string& line : Lines(f.Out()))
    {
        CHECK(std::all_of(line.begin(), line.end(), [](char c) { return c >= 'a' && c <= 'z'; }));
    }

    f.ClearOutput();
    CHECK(f.Run({ "generate", "--no-ambiguous", "-l", "200", "-n", "20" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(Any(f.Out(), "0Oo1lI|"));

    CHECK(f.Run({ "generate", "--no-upper", "--no-lower", "--no-digits", "--no-symbols" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "generate", "-l", "3" }) == sdk::ExitCode::Usage);
    CHECK(f.Run({ "generate", "-n", "101" }) == sdk::ExitCode::Usage);
}

TEST_CASE("generate --copy puts the password on the clipboard and shows nothing")
{
    CommandFixture f;
    CHECK(f.Run({ "generate", "--copy", "-l", "12" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().empty());
    REQUIRE(f.clipboard.state->text);
    CHECK(f.clipboard.state->text->size() == 12);
    CHECK(f.Err().find("copied a new password of 12 characters; the clipboard is cleared in 30 s") !=
          std::string::npos);
    CHECK(f.clipboard.requests->size() == 1);

    CHECK(f.Run({ "generate", "--copy", "-n", "2" }) == sdk::ExitCode::Usage); // which one?
}

TEST_CASE("generate keeps its passwords as $0 to $9 in the interactive shell")
{
    CommandFixture f({}, { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    SessionImpl& session = f.shell.GetSession();
    session.SetResults({ core::VaultPath::Parse("/a"), core::VaultPath::Parse("/b"), core::VaultPath::Parse("/c"),
                         core::VaultPath::Parse("/d") });

    CHECK(f.Repl({ "gen", "-n", "3", "-l", "10" }) == sdk::ExitCode::Ok);
    const std::vector<std::string> lines = Lines(f.Out());
    REQUIRE(lines.size() == 3);
    for (std::size_t i = 0; i < 3; ++i)
    {
        CHECK(lines[i].starts_with("$" + std::to_string(i) + " "));
        REQUIRE(session.ResultValue(i));
        CHECK(lines[i].substr(3) == session.ResultValue(i)->View());
    }
    CHECK(session.ResultPath(3) == core::VaultPath::Parse("/d")); // beyond the new list: as it was

    // More than ten: the rest are shown, aligned, but not kept.
    f.ClearOutput();
    CHECK(f.Repl({ "gen", "-n", "12", "-l", "6" }) == sdk::ExitCode::Ok);
    const std::vector<std::string> many = Lines(f.Out());
    REQUIRE(many.size() == 12);
    CHECK(many[9].starts_with("$9 "));
    CHECK(many[10].starts_with("   "));
    CHECK(many[10].substr(3).size() == 6);
}

TEST_CASE("clip -r copies a generated password without it ever being on the command line, and flush forgets them")
{
    CommandFixture f({}, { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    SessionImpl& session = f.shell.GetSession();
    CHECK(f.Repl({ "generate", "-n", "2" }) == sdk::ExitCode::Ok);
    REQUIRE(session.ResultValue(1));
    const std::string second(session.ResultValue(1)->View());

    CHECK(f.Repl({ "clip", "-r", "1" }) == sdk::ExitCode::Ok);
    CHECK(f.clipboard.state->text == second);
    CHECK(f.Err().find("copied $1; the clipboard is cleared in 30 s") != std::string::npos);
    CHECK(f.source->requests.empty()); // no password needed for a value

    CHECK(f.Repl({ "clip", "-r", "5" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("no result $5") != std::string::npos);
    session.SetResults({ core::VaultPath::Parse("/somewhere") });
    CHECK(f.Repl({ "clip", "-r", "0" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("$0 is a path, not a value") != std::string::npos);
    CHECK(f.Repl({ "clip", "-r", "10" }) == sdk::ExitCode::Usage);
    CHECK(f.Repl({ "clip", "-r", "1", "/entry" }) == sdk::ExitCode::Usage);

    CHECK(f.Repl({ "flush" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(session.Result(0));
    CHECK_FALSE(session.Result(1));
    CHECK(f.Repl({ "clip", "-r", "1" }) == sdk::ExitCode::Error);
    CHECK(f.Run({ "flush" }) == sdk::ExitCode::Usage); // one-shot: nothing to forget
}

TEST_CASE("generate --copy and a one-shot run keep no results")
{
    CommandFixture f({}, { .terminal = true, .outIsTerminal = true, .columns = 80, .globalOptions = {} });
    CHECK(f.Repl({ "generate", "--copy" }) == sdk::ExitCode::Ok);
    CHECK_FALSE(f.shell.GetSession().Result(0));

    CHECK(f.Run({ "generate", "-n", "2" }) == sdk::ExitCode::Ok);
    for (const std::string& line : Lines(f.Out()))
    {
        CHECK(line.size() == 20); // no "$N " tags: one-shot results die with the process
    }
}

TEST_CASE("generate --set stores the password in a field, marked sensitive, and shows nothing")
{
    CommandFixture f(FillVault);
    CHECK(f.Run({ "generate", "--set", "/work/github", "password", "-l", "16" }) == sdk::ExitCode::Ok);
    CHECK(f.Out().empty());
    CHECK(f.Err().find("stored a new password of 16 characters as 'password' of /work/github") != std::string::npos);
    core::Vault vault = f.OnDisk();
    const core::Field& password = vault.GetField(core::VaultPath::Parse("/work/github"), "password");
    CHECK(password.value.size() == 16);
    CHECK(password.value != "hunter2");

    // A new field, marked sensitive whatever its name; a missing entry is created; a position names a field.
    CHECK(f.Run({ "gen", "--set", "/work/new", "answer" }) == sdk::ExitCode::Ok);
    CHECK(f.Run({ "gen", "--set", "/work/gitlab", "0" }) == sdk::ExitCode::Ok);
    CHECK(f.Err().find("as 'user' of /work/gitlab") != std::string::npos);
    vault = f.OnDisk();
    CHECK(vault.GetField(core::VaultPath::Parse("/work/new"), "answer").sensitive);
    CHECK(vault.GetField(core::VaultPath::Parse("/work/gitlab"), "user").sensitive);
    CHECK(vault.GetField(core::VaultPath::Parse("/work/gitlab"), "user").value.size() == 20);

    CHECK(f.Run({ "gen", "--set", "/nowhere/new", "pw" }) == sdk::ExitCode::Error);
    CHECK(f.Err().find("mkdir -p") != std::string::npos);
    CHECK(f.Run({ "gen", "--set", "password" }) == sdk::ExitCode::Usage); // no entry, no scope
    CHECK(f.Run({ "gen", "--set", "/work/github", "password", "-n", "2" }) == sdk::ExitCode::Usage);
}

TEST_CASE("generate --set with --copy stores the password and copies it; in a nested shell the entry is the scope")
{
    CommandFixture f(FillVault);
    CHECK(f.Nested(core::VaultPath::Parse("/work/gitlab"), { "gen", "--set", "password", "--copy" }) ==
          sdk::ExitCode::Ok);
    const std::string stored(f.OnDisk().GetField(core::VaultPath::Parse("/work/gitlab"), "password").value);
    REQUIRE(f.clipboard.state->text);
    CHECK(*f.clipboard.state->text == stored);
    CHECK(f.Err().find("copied it; the clipboard is cleared in 30 s") != std::string::npos);
    CHECK_FALSE(f.shell.GetSession().ResultValue(0)); // never shown, so never a result
}
