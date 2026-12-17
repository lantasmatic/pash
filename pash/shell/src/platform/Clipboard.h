/**
 * @file Clipboard.h
 * @brief The system clipboards pash can use (ARCHITECTURE.md §4.6, §10).
 */

#pragma once

#include "platform/Platform.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace pash::console
{
class SecretSink;
class Terminal;
} // namespace pash::console

namespace pash::shell::platform
{

/**
 * @brief One way to reach the system clipboard.
 */
class ClipboardBackend
{
public:
    virtual ~ClipboardBackend();

    /**
     * @brief Its name, as PASH_CLIPBOARD and the clearing helper know it: "windows", "pbcopy", "wl-copy", "xclip",
     * "xsel" or "osc52".
     */
    virtual std::string_view Name() const noexcept = 0;

    /**
     * @brief Put text on the clipboard.
     * @throws core::IoError If it failed.
     */
    virtual void Write(std::string_view text) = 0;

    /**
     * @brief Whether Read() can work. OSC 52 cannot read the clipboard back, so pash cannot tell whether what it
     * copied is still there, and never clears it.
     */
    virtual bool CanRead() const noexcept = 0;

    /**
     * @brief Read the clipboard's text.
     * @return False if there is no text, or it cannot be read.
     */
    virtual bool Read(console::SecretSink& out) = 0;

    /**
     * @brief Empty the clipboard.
     * @throws core::IoError If it failed.
     */
    virtual void Clear() = 0;
};

/**
 * @brief Finds a program in PATH; FindProgram() outside tests.
 */
using ProgramFinder = std::function<std::optional<std::filesystem::path>(std::string_view name)>;

/**
 * @brief The clipboard to use, or why there is none.
 */
struct DetectedClipboard
{
    std::unique_ptr<ClipboardBackend> backend;
    std::string problem; ///< Why there is no backend, phrased as a hint for the user; empty if there is one.
};

/**
 * @brief The backend of this name.
 * @param name The backend name, such as "xclip" or "osc52".
 * @param find Finds a program in PATH.
 * @param terminal For OSC 52: the terminal to write the escape sequence to, or null.
 * @return Nothing if the name is unknown here or its programs are missing; `problem` says which.
 */
DetectedClipboard MakeClipboard(std::string_view name, const ProgramFinder& find, console::Terminal* terminal);

/**
 * @brief Choose the clipboard.
 * @param env Reads PASH_CLIPBOARD and the session type.
 * @param find Finds a program in PATH.
 * @details `PASH_CLIPBOARD` decides first: `none`, a backend name, or `auto` (the default). Automatically: the
 * native clipboard on Windows; elsewhere `pbcopy` if it exists (macOS), then `wl-copy` with WAYLAND_DISPLAY, then
 * `xclip` or `xsel` with DISPLAY, and last OSC 52 when a user is at a terminal that understands escape sequences.
 * @param terminal The terminal for OSC 52, or null when there is none or no user at it.
 */
DetectedClipboard DetectClipboard(const EnvironmentLookup& env, const ProgramFinder& find, console::Terminal* terminal);

/**
 * @brief The native Windows clipboard, kept out of the clipboard history and cloud sync. Null on other systems.
 */
std::unique_ptr<ClipboardBackend> MakeWindowsClipboard();

} // namespace pash::shell::platform
