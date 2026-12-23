/**
 * @file ReleaseNotes.h
 * @brief Console rendering for GitHub release notes.
 */

#pragma once

#include <iosfwd>
#include <string_view>

namespace pash::update
{

/// Escape terminal controls and render the Markdown used in release notes, without a final newline.
void RenderReleaseNotes(std::ostream& out, std::string_view notes);

} // namespace pash::update
