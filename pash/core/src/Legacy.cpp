#include "pash/core/Legacy.h"

#include "pash/core/Error.h"
#include "pash/core/Files.h"
#include "pash/core/Names.h"

#include "Text.h"

#include <tinyxml2.h>

#include <algorithm>
#include <cstddef>
#include <set>
#include <string>
#include <utility>

namespace pash::core::legacy
{

namespace
{

using detail::Quote;

constexpr std::size_t kMaxDumpSize = std::size_t{ 64 } * 1024 * 1024;

struct LegacyField
{
    int weight = 0;
    std::string key;
    std::string value;
    std::size_t line = 0;

    LegacyField() = default;
    LegacyField(LegacyField&&) noexcept = default;
    LegacyField& operator=(LegacyField&&) noexcept = default;
    LegacyField(const LegacyField&) = delete;
    LegacyField& operator=(const LegacyField&) = delete;

    ~LegacyField()
    {
        detail::WipeString(value);
    }
};

std::size_t LineOf(const tinyxml2::XMLElement& element) noexcept
{
    return static_cast<std::size_t>(std::max(element.GetLineNum(), 0));
}

class Mapper
{
public:
    explicit Mapper(LegacyImport& result) noexcept : _result(result)
    {
    }

    // Recursion is bounded: CreateGroup() refuses to nest deeper than kMaxDepth before we descend.
    void ReadGroup(const tinyxml2::XMLElement& group, const VaultPath& path)
    {
        for (const tinyxml2::XMLElement* child = group.FirstChildElement(); child; child = child->NextSiblingElement())
        {
            const std::string_view element = child->Name();
            const std::size_t line = LineOf(*child);
            if (element == "Group" || element == "Item")
            {
                const VaultPath childPath = CreateNode(*child, path, element == "Group");
                if (element == "Group")
                {
                    ReadGroup(*child, childPath);
                }
                else
                {
                    ReadItem(*child, childPath);
                }
            }
            else if (element == "Entry")
            {
                throw FormatError("a field outside an item, in " + Quote(path), line);
            }
            else
            {
                throw FormatError("unexpected element <" + Printable(element) + "> in " + Quote(path), line);
            }
        }
    }

private:
    VaultPath CreateNode(const tinyxml2::XMLElement& element, const VaultPath& parent, bool isGroup)
    {
        const std::size_t line = LineOf(element);
        const char* name = element.Attribute("name");
        if (!name)
        {
            throw FormatError("<" + std::string(element.Name()) + "> without a name, in " + Quote(parent), line);
        }
        try
        {
            VaultPath path = parent.Child(name);
            if (isGroup)
            {
                _result.vault.CreateGroup(path, false);
            }
            else
            {
                _result.vault.CreateEntry(path, false);
            }
            return path;
        }
        catch (const AlreadyExists&)
        {
            throw FormatError("duplicate name " + Quote(name) + " in " + Quote(parent), line);
        }
        catch (const Error& e)
        {
            throw FormatError(std::string(e.what()) + ", in " + Quote(parent), line);
        }
    }

    void ReadItem(const tinyxml2::XMLElement& item, const VaultPath& path)
    {
        std::vector<LegacyField> fields;
        for (const tinyxml2::XMLElement* child = item.FirstChildElement(); child; child = child->NextSiblingElement())
        {
            const std::string_view element = child->Name();
            const std::size_t line = LineOf(*child);
            if (element == "Group" || element == "Item")
            {
                throw FormatError(Quote(path) + " holds a <" + std::string(element) +
                                      ">: PassBashPro allowed this by mistake; move it out in PassBashPro and dump "
                                      "again",
                                  line);
            }
            if (element != "Entry")
            {
                throw FormatError("unexpected element <" + Printable(element) + "> in " + Quote(path), line);
            }

            LegacyField field;
            field.line = line;
            const char* key = child->Attribute("key");
            if (!key)
            {
                throw FormatError("a field without a key, in " + Quote(path), line);
            }
            field.key = key;
            if (const char* value = child->Attribute("value"))
            {
                field.value = value;
            }
            const tinyxml2::XMLError weight = child->QueryIntAttribute("weight", &field.weight);
            if (weight != tinyxml2::XML_SUCCESS && weight != tinyxml2::XML_NO_ATTRIBUTE)
            {
                throw FormatError("field " + Quote(field.key) + " in " + Quote(path) +
                                      " has a weight that is not a "
                                      "number",
                                  line);
            }
            fields.push_back(std::move(field));
        }

        std::stable_sort(fields.begin(), fields.end(), [](const LegacyField& a, const LegacyField& b) {
            return a.weight != b.weight ? a.weight < b.weight : a.key < b.key;
        });

        std::set<std::string> used;
        for (LegacyField& field : fields)
        {
            std::string base = field.key;
            if (IsFieldIndexSelector(base))
            {
                base = "#" + base;
                _result.notes.push_back("renamed field " + Quote(field.key) + " in " + Quote(path) + " to " +
                                        Quote(base) + ": a number addresses a field by position");
            }
            std::string name = base;
            if (used.contains(name))
            {
                for (std::size_t n = 2;; ++n)
                {
                    name = base + " (" + std::to_string(n) + ")";
                    if (!used.contains(name))
                    {
                        break;
                    }
                }
                _result.notes.push_back("renamed a second field " + Quote(field.key) + " in " + Quote(path) + " to " +
                                        Quote(name));
            }
            try
            {
                ValidateFieldName(name);
                _result.vault.SetField(path, name, std::move(field.value), GuessSensitive(field.key));
            }
            catch (const Error& e)
            {
                throw FormatError("field " + Quote(field.key) + " in " + Quote(path) + ": " + e.what(), field.line);
            }
            used.insert(std::move(name));
        }
    }

    static std::string Printable(std::string_view name)
    {
        const std::string quoted = Quote(name);
        return quoted.substr(1, quoted.size() - 2);
    }

    LegacyImport& _result;
};

} // namespace

LegacyImport ParsePlainXml(std::string_view xml)
{
    tinyxml2::XMLDocument document;
    if (document.Parse(xml.data(), xml.size()) != tinyxml2::XML_SUCCESS)
    {
        throw FormatError(std::string("not a PassBashPro dump: the XML is malformed (") + document.ErrorName() + ")",
                          static_cast<std::size_t>(std::max(document.ErrorLineNum(), 0)));
    }
    const tinyxml2::XMLElement* root = document.RootElement();
    if (!root || std::string_view(root->Name()) != "Group")
    {
        throw FormatError("not a PassBashPro dump: the root element must be <Group>");
    }

    LegacyImport result;
    Mapper(result).ReadGroup(*root, VaultPath());
    return result;
}

LegacyImport LoadPlainXml(const std::filesystem::path& file)
{
    const std::vector<std::byte> bytes = ReadFile(file, kMaxDumpSize);
    return ParsePlainXml(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

} // namespace pash::core::legacy
