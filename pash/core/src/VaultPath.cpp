#include "pash/core/VaultPath.h"

#include "pash/core/Error.h"
#include "pash/core/Names.h"

#include <algorithm>
#include <utility>

namespace pash::core
{

VaultPath VaultPath::Parse(std::string_view text, const VaultPath& base)
{
    if (text.empty())
    {
        throw InvalidName("a path must not be empty");
    }

    VaultPath path = text.front() == '/' ? VaultPath() : base;
    while (!text.empty())
    {
        const std::size_t slash = text.find('/');
        const std::string_view segment = text.substr(0, slash);
        text = slash == std::string_view::npos ? std::string_view() : text.substr(slash + 1);

        if (segment.empty() || segment == ".")
        {
            continue;
        }
        if (segment == "..")
        {
            if (!path._segments.empty())
            {
                path._segments.pop_back();
            }
            continue;
        }
        ValidateNodeName(segment);
        path._segments.emplace_back(segment);
    }
    return path;
}

VaultPath VaultPath::FromSegments(std::vector<std::string> segments)
{
    for (const std::string& segment : segments)
    {
        ValidateNodeName(segment);
    }
    VaultPath path;
    path._segments = std::move(segments);
    return path;
}

VaultPath VaultPath::Parent() const
{
    VaultPath parent = *this;
    if (!parent._segments.empty())
    {
        parent._segments.pop_back();
    }
    return parent;
}

VaultPath VaultPath::Child(std::string_view name) const
{
    ValidateNodeName(name);
    VaultPath child = *this;
    child._segments.emplace_back(name);
    return child;
}

bool VaultPath::IsAncestorOf(const VaultPath& other) const noexcept
{
    return _segments.size() < other._segments.size() &&
           std::equal(_segments.begin(), _segments.end(), other._segments.begin());
}

std::string VaultPath::ToString() const
{
    if (_segments.empty())
    {
        return "/";
    }
    std::string text;
    for (const std::string& segment : _segments)
    {
        text += '/';
        text += segment;
    }
    return text;
}

} // namespace pash::core
