/**
 * @file Clipboard.h
 * @brief The clipboard service and its auto-clear (ARCHITECTURE.md §4.6).
 * @details After a copy, pash starts itself as `pash --internal-clear-clipboard`, detached, so the clearing survives
 * the end of a one-shot pash. The helper never gets the copied text: only a random key and the keyed hash of the text
 * (on its stdin, never in argv). After the delay it reads the clipboard and clears it only if the hash still matches,
 * so whatever the user copied in the meantime stays.
 */

#pragma once

#include "platform/Clipboard.h"

#include <pash/algo/Hash.h>
#include <pash/algo/Key.h>
#include <pash/algo/SecureString.h>
#include <pash/sdk/Services.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace pash::shell
{

/// The hidden option that runs the clearing helper. Shell::Run() checks for it before anything else.
inline constexpr std::string_view kClearClipboardOption = "--internal-clear-clipboard";

/**
 * @brief What the clearing helper needs to know.
 */
struct ClearRequest
{
    std::string backend;             ///< platform::ClipboardBackend::Name()
    std::chrono::seconds delay{ 0 }; ///< How long to wait before looking.
    algo::Key key;                   ///< Random, drawn for this copy.
    algo::Digest digest{};           ///< algo::KeyedHash(key, copied text)
};

/**
 * @brief The request as the helper reads it on stdin: a version line, the backend, the delay, then key and digest in
 * hex, one per line.
 */
algo::SecureString EncodeClearRequest(const ClearRequest& request);

/**
 * @return Nothing if the text is not a well-formed request.
 */
std::optional<ClearRequest> DecodeClearRequest(std::string_view text);

enum class ClearOutcome
{
    Cleared,    ///< The clipboard still held what pash copied, and was cleared.
    Changed,    ///< It holds something else now, which stays.
    Unreadable, ///< It could not be read, or holds no text; nothing was done.
};

/**
 * @brief The helper's decision: clear the clipboard only if it still holds the text the digest was made of.
 */
ClearOutcome ClearIfUnchanged(platform::ClipboardBackend& backend, const algo::Key& key, const algo::Digest& digest);

/**
 * @brief The `pash --internal-clear-clipboard` process: read a ClearRequest on stdin, go to the background, wait, then
 * ClearIfUnchanged().
 * @return 0, or 2 if stdin is a terminal or the request is malformed.
 */
int RunClipboardHelper();

/**
 * @brief The shell's sdk::Clipboard.
 */
class ClipboardImpl final : public sdk::Clipboard
{
public:
    /// Chooses the backend, on first use.
    using Detector = std::function<platform::DetectedClipboard()>;

    /// Arranges for the clipboard to be cleared later.
    using ClearScheduler = std::function<void(const ClearRequest& request)>;

    /// The current `clipboard-clear` setting; 0 disables auto-clear.
    using ClearDelay = std::function<std::chrono::seconds()>;

    ClipboardImpl(Detector detect, ClearScheduler schedule, ClearDelay delay);
    ~ClipboardImpl() override;

    ClipboardImpl(const ClipboardImpl&) = delete;
    ClipboardImpl& operator=(const ClipboardImpl&) = delete;

    /**
     * @throws sdk::Error If there is no clipboard. core::IoError If writing failed.
     */
    sdk::ClipboardResult Copy(std::string_view text) override;

    /**
     * @brief Clear the clipboard now, whatever it holds: a one-shot pash cannot know what an earlier one copied.
     * @throws sdk::Error If there is no clipboard. core::IoError If clearing failed.
     */
    void Clear() override;

    /**
     * @brief Start the helper for a request: the default ClearScheduler.
     * @param request The copy's backend, delay and keyed digest.
     * @param executable The pash executable.
     * @throws core::IoError If it cannot be started.
     */
    static void SpawnClearHelper(const std::filesystem::path& executable, const ClearRequest& request);

private:
    platform::ClipboardBackend& Backend();

    Detector _detect;
    ClearScheduler _schedule;
    ClearDelay _delay;
    bool _detected = false;
    platform::DetectedClipboard _clipboard;
};

} // namespace pash::shell
