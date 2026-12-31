"""Exercise native shell completion without touching the developer's profiles."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

pash = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as directory:
    home = Path(directory)
    install = pash.parent
    if os.name != "nt":
        install = home / "install directory"
        install.mkdir()
        (install / "pash").symlink_to(pash)
    env = dict(
        os.environ,
        HOME=directory,
        USERPROFILE=directory,
        PASH_HOME=str(home / "data"),
        PASH_CONFIG=str(home / "config"),
        PATH=str(install) + os.pathsep + os.environ["PATH"],
    )

    def run(*args, success=True):
        result = subprocess.run(args, env=env, capture_output=True, timeout=30)
        assert (result.returncode == 0) == success, (args, result.stderr)
        return result.stdout

    for shell in ("bash", "zsh", "pwsh"):
        profile = home / (
            "shell profile.ps1" if shell == "pwsh" else "shell profile." + shell
        )
        original = b"# keep this" if shell != "pwsh" else b"# keep this\r\n"
        profile.write_bytes(original)
        options = (shell, "--profile", profile)
        run(pash, "completion", "setup", *options, success=False)
        assert profile.read_bytes() == original
        run(pash, "--yes", "completion", "setup", *options)
        installed = profile.read_bytes()
        filename = "pash.completion." + ("ps1" if shell == "pwsh" else shell)
        script = install / filename
        newline = b"\r\n" if shell == "pwsh" else b"\n"
        assert installed.startswith(b"# keep this" + newline * 2 + b"# >>>>>")
        assert installed.endswith(b" end" + newline)
        assert b"pash/completion/setup" not in installed
        assert b"pash/completion/setup" in script.read_bytes()
        assert filename.encode() in installed and str(install).encode() not in installed
        assert f"# >>>>> pash completion {shell} begin".encode() in installed.splitlines()
        assert f"# <<<<< pash completion {shell} end".encode() in installed.splitlines()
        run(pash, "--yes", "completion", "setup", *options)
        assert profile.read_bytes() == installed
        if shell == "bash" and shutil.which(shell) and os.name != "nt":
            run(
                "bash",
                "--noprofile",
                "--norc",
                "-c",
                """
                source "$1" || exit 1
                check() {
                    local expected=$1
                    shift
                    COMP_WORDS=(pash "$@")
                    COMP_CWORD=$#
                    _pash_complete
                    [[ "${COMPREPLY[*]}" == "$expected" ]] || exit 1
                }
                check setup --user test completion set
                check --profile completion setup --pr
                check create profile cre
                check '' --user se
                check '' profile -- cre
                check '' pash
            """,
                "test",
                profile,
            )
        if shell == "pwsh" and shutil.which(shell):
            env["TEST_PROFILE"] = str(profile)
            run(
                "pwsh",
                "-NoProfile",
                "-NonInteractive",
                "-Command",
                """
                . $env:TEST_PROFILE
                $line = 'pash completion set'
                $matchesFound = (TabExpansion2 $line $line.Length).CompletionMatches
                if ($matchesFound.CompletionText -notcontains 'setup') { exit 1 }
            """,
            )
        run(pash, "completion", "unset", *options, success=False)
        assert profile.read_bytes() == installed
        for _ in range(2):
            run(pash, "--yes", "completion", "unset", *options)
            assert profile.read_bytes() == b"# keep this" + newline
        profile.write_bytes(installed + b"# after")
        run(pash, "--yes", "completion", "setup", *options)
        assert profile.read_bytes() == installed + b"# after" + newline
        assert script.exists()
        profile.write_text(f"# pash completion {shell} begin\nold\n# pash completion {shell} end\n")
        run(pash, "--yes", "completion", "setup", *options)
        assert b"old" not in profile.read_bytes() and filename.encode() in profile.read_bytes()
        broken = installed.rsplit(b"\n# <<<<< pash completion ", 1)[0]
        profile.write_bytes(broken)
        run(pash, "--yes", "completion", "unset", *options, success=False)
        assert profile.read_bytes() == broken

    if os.name != "nt":
        rc = home / ".bashrc"
        login = home / ".bash_profile"
        saved_path = env["PATH"]
        env["PATH"] = str(home / "missing")
        run(pash, "--yes", "completion", "setup", "bash", success=False)
        assert not rc.exists()
        env["PATH"] = saved_path
        rc.touch()
        login.write_text("# unrelated\n")
        run(pash, "--yes", "completion", "setup", "bash", success=False)
        login.write_text('source "$HOME/.bashrc"\n')
        run(pash, "--yes", "completion", "setup", "bash")
        assert rc.read_bytes().startswith(b"\n# >>>>>")
        assert b"pash.completion.bash" in rc.read_bytes()
        login.write_text("# unrelated\n")
        run(pash, "--yes", "completion", "unset", "bash")
        assert rc.read_bytes() == b""

        if shutil.which("zsh"):
            env["ZDOTDIR"] = str(home / "zsh-config")
            run("zsh", "-fc", """
                pash --yes completion setup || exit 1
                source "$ZDOTDIR/.zshrc" || exit 1
                [[ ${_comps[pash]} == _pash_zsh_complete ]] || exit 1
                compadd() { [[ "$*" == "-- setup" ]]; }
                words=(pash completion se)
                CURRENT=3
                _pash_zsh_complete || exit 1
                pash --yes completion unset || exit 1
                [[ ! -s "$ZDOTDIR/.zshrc" ]]
            """)
