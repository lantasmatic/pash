#!/bin/sh
# Keep the installer in one command so a truncated pipe cannot start an install.
(
set -eu

cyan='' yellow='' green='' red='' reset=''
if [ -t 1 ] && [ -z "${NO_COLOR:-}" ] && [ "${TERM:-}" != dumb ]; then
    cyan=$(printf '\033[1;36m')
    yellow=$(printf '\033[33m')
    green=$(printf '\033[32m')
    red=$(printf '\033[31m')
    reset=$(printf '\033[0m')
fi

say() { printf '  %s%s%s\n' "$1" "$2" "$reset"; }
fail() { say "$red" "Error: $*" >&2; exit 1; }
download() {
    curl -fsSL --proto '=https' --proto-redir '=https' -o "$2" "$1" ||
        fail "Could not download $1"
}

check_destination() {
    reinstall=no
    [ ! -L "$dest" ] || fail "Choose a directory instead of a symbolic link."
    [ -e "$dest" ] || return 0
    [ -d "$dest" ] || fail "$dest is not a directory."
    entries=$(ls -Aq "$dest") || fail "Cannot inspect $dest."
    if [ -n "$entries" ]; then
        [ ! -L "$dest/pash-files.txt" ] && [ -f "$dest/pash-files.txt" ] ||
            fail "$dest is not empty. Choose a new folder if the Pash inventory is missing."
        [ ! -e "$dest/.pash-update" ] && [ ! -L "$dest/.pash-update" ] ||
            fail "Update already running or interrupted. See the recovery instructions in README.md."
        reinstall=yes
    fi
}

# Quote a literal for the user's shell, including paths with single quotes.
quote() {
    printf "'"
    case ${SHELL##*/} in
        fish) printf '%s' "$1" | sed "s/\\\\/\\\\\\\\/g; s/'/\\\\'/g" ;;
        *) printf '%s' "$1" | sed "s/'/'\\\\''/g" ;;
    esac
    printf "'"
}

show_path() {
    found=$(command -v pash || true)
    if [ -n "$found" ] && [ "$found" -ef "$dest/pash" ]; then
        say "$green" "✓ Pash is on PATH. Run pash to get started."
        return
    fi
    say "$cyan" "Run $(quote "$dest/pash") to get started."
    if [ -n "$found" ]; then
        say "$yellow" "! Another pash takes precedence on PATH: $found"
    else
        say "$yellow" "! Pash is not on PATH."
    fi
    case $dest in
        *:*) say "$yellow" "Choose a directory without ':' to add it to PATH."; return ;;
    esac
    line="export PATH=$(quote "$dest"):\$PATH"
    case ${SHELL##*/} in
        zsh) profile='~/.zshrc' ;;
        bash) profile='~/.bashrc (or ~/.bash_profile for login shells)' ;;
        fish) profile='~/.config/fish/config.fish'; line="fish_add_path --move $(quote "$dest")" ;;
        *) profile='~/.profile' ;;
    esac
    say "" "To run this copy from anywhere, add this line to $profile and restart your shell:"
    say "$cyan" "  $line"
}

SHELL=${SHELL:-sh}
repo=https://github.com/lantasmatic/pash
say "$cyan" "◆ Pash  /  Portable installer"
say "$yellow" "! This installs a portable copy in one folder."
say "" "For a system-wide install, build from source: $repo#build-from-source"
case $(uname -s) in
    Darwin) os=macos ;;
    Linux) os=linux ;;
    *) fail "Unsupported operating system. On Windows use install.ps1." ;;
esac
case $(uname -m) in
    x86_64|amd64) arch=x64 ;;
    arm64|aarch64) arch=arm64 ;;
    *) fail "Unsupported architecture: $(uname -m)" ;;
esac
say "" "Platform     $os / $arch"

dest=$PWD/pash
force=no
if [ "${1:-}" = --force ]; then
    force=yes
    shift
fi
case $# in
    0)
        # stdin carries the script when invoked with curl | sh.
        if ! ( : </dev/tty ) 2>/dev/null; then
            fail "No terminal. Specify the destination with sh -s -- /path/to/pash"
        fi
        say "" "Destination  $dest"
        printf '  %s? Use the default installation directory? [Y/n] %s' "$cyan" "$reset"
        IFS= read -r answer </dev/tty || fail "Installation cancelled."
        case $answer in
            [Nn]|[Nn][Oo])
                printf '  %s? Installation directory: %s' "$cyan" "$reset"
                IFS= read -r dest </dev/tty || fail "Installation cancelled." ;;
            ''|[Yy]|[Yy][Ee][Ss]) ;;
            *) fail "Expected yes or no." ;;
        esac ;;
    1) dest=$1 ;;
    *) fail "Usage: install.sh [--force] [installation-directory]" ;;
esac
case $dest in
    '') fail "Specify a nonempty directory path." ;;
    '~/'*) dest=$HOME/${dest#??} ;;
    /*) ;;
    *) dest=$PWD/$dest ;;
esac
while [ "$dest" != / ] && [ "${dest%/}" != "$dest" ]; do dest=${dest%/}; done
check_destination
confirmed=$reinstall
if [ "$reinstall" = yes ] && [ "$force" = no ]; then
    if ! ( : </dev/tty ) 2>/dev/null; then
        fail "Use 'pash update' or specify --force to reinstall in $dest."
    fi
    printf '  %s? Replace Pash package files in %s, including local changes? [y/N] %s' "$cyan" "$dest" "$reset"
    IFS= read -r answer </dev/tty || fail "Installation cancelled."
    case $answer in
        [Yy]|[Yy][Ee][Ss]) ;;
        *) fail "Installation cancelled." ;;
    esac
fi
if [ -d "$dest" ]; then
    dest=$(cd "$dest" && pwd -P)
fi

for tool in curl tar awk mktemp; do
    command -v "$tool" >/dev/null || fail "Install $tool and try again."
done
if command -v sha256sum >/dev/null; then
    digest() { sha256sum < "$1"; }
elif command -v shasum >/dev/null; then
    digest() { shasum -a 256 < "$1"; }
else
    fail "Install sha256sum or shasum and try again."
fi

parent=$(dirname "$dest")
mkdir -p "$parent" || fail "Cannot create $parent."
work=$(mktemp -d "$parent/.pash-install.XXXXXXXX") || fail "Cannot stage files in $parent."
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM

download "$repo/releases/latest/download/SHA256SUMS" "$work/sums"
match=$(awk -v suffix="-$os-$arch" '
    NF == 2 && length($1) == 64 && $1 ~ /^[a-f0-9]+$/ &&
    $2 ~ ("^pash-[0-9]+[.][0-9]+[.][0-9]+" suffix "[.]tar[.]gz$") { print $1, $2; count++ }
    END { if (count != 1) exit 1 }
' "$work/sums") || fail "No unique release for $os / $arch. See $repo/releases/latest"
archive=${match#* }
package=${archive%.tar.gz}
version=${package#pash-}
version=${version%-$os-$arch}
say "$cyan" "↓ Downloading $archive"
download "$repo/releases/download/v$version/$archive" "$work/archive"
hash=$(digest "$work/archive") || fail "Cannot compute SHA-256."
[ "${hash%% *}" = "${match%% *}" ] || fail "SHA-256 checksum mismatch."
say "$green" "✓ Verified checksum"

tar -xzf "$work/archive" -C "$work" || fail "Cannot extract release."
root=$work/$package
[ -f "$root/pash" ] && [ -x "$root/pash" ] && [ -f "$root/pash-files.txt" ] ||
    fail "Incomplete portable release."
check_destination
[ "$confirmed" = "$reinstall" ] || fail "Destination changed during download."
if [ "$reinstall" = yes ]; then
    update=$dest/.pash-update
    [ -f "$root/pash-updater" ] && [ -x "$root/pash-updater" ] && [ ! -L "$root/pash-updater" ] ||
        fail "Incomplete portable release."
    mkdir -m 700 "$update" || fail "Cannot lock $dest."
    if ! cp -p "$root/pash-updater" "$update/" || ! mv "$root" "$update/new"; then
        rm -rf "$update"
        fail "Cannot stage the reinstall."
    fi
    # Once started, the helper owns the lock and any recovery journal.
    "$update/pash-updater" --install "$version" || fail "Cannot reinstall Pash. See README.md for recovery."
elif [ -d "$dest" ]; then
    # Preserve the existing directory, including its permissions.
    for entry in "$root"/* "$root"/.[!.]* "$root"/..?*; do
        [ -e "$entry" ] || continue
        mv -n "$entry" "$dest/" && [ ! -e "$entry" ] || fail "Cannot install into $dest."
    done
else
    mv "$root" "$dest" || fail "Cannot install into $dest."
fi
dest=$(cd "$dest" && pwd -P)
say "$green" "✓ Installed Pash v$version in $dest"
show_path
)
