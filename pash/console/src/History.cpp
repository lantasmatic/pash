#include "pash/console/History.h"

#include "Wipe.h"

#include <stdexcept>

namespace pash::console
{

History::History(HistoryOptions options) : _options(options)
{
}

History::~History()
{
    Clear();
}

bool History::Add(std::string_view line)
{
    if (line.empty() || _options.capacity == 0)
    {
        return false;
    }
    if (_options.ignoreSpace && line.front() == ' ')
    {
        return false;
    }
    if (_options.ignoreDuplicates && !_lines.empty() && _lines.back() == line)
    {
        return false;
    }
    if (_lines.size() >= _options.capacity)
    {
        detail::WipeString(_lines.front());
        _lines.erase(_lines.begin());
    }
    _lines.emplace_back(line);
    return true;
}

void History::Clear() noexcept
{
    for (std::string& line : _lines)
    {
        detail::WipeString(line);
    }
    _lines.clear();
}

std::size_t History::Size() const noexcept
{
    return _lines.size();
}

bool History::Empty() const noexcept
{
    return _lines.empty();
}

const std::string& History::At(std::size_t index) const
{
    if (index >= _lines.size())
    {
        throw std::out_of_range("no such history line");
    }
    return _lines[index];
}

const HistoryOptions& History::Options() const noexcept
{
    return _options;
}

} // namespace pash::console
