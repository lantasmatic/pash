#include "pash/core/Codec.h"

#include <cstddef>
#include <string_view>

namespace pash::core
{

namespace
{

void Indent(algo::SecureString& out, std::size_t depth)
{
    for (std::size_t i = 0; i < depth; ++i)
    {
        out.Append("  ");
    }
}

/**
 * @brief Append text as an attribute value: runs of ordinary characters at once, the rest escaped.
 */
void AppendEscaped(algo::SecureString& out, std::string_view text)
{
    std::size_t start = 0;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        std::string_view replacement;
        switch (text[i])
        {
        case '&':
            replacement = "&amp;";
            break;
        case '<':
            replacement = "&lt;";
            break;
        case '>':
            replacement = "&gt;";
            break;
        case '"':
            replacement = "&quot;";
            break;
        case '\t':
            replacement = "&#9;";
            break;
        case '\n':
            replacement = "&#10;";
            break;
        case '\r':
            replacement = "&#13;";
            break;
        default:
            continue;
        }
        out.Append(text.substr(start, i - start));
        out.Append(replacement);
        start = i + 1;
    }
    out.Append(text.substr(start));
}

void AppendAttribute(algo::SecureString& out, std::string_view name, std::string_view value)
{
    out.Append(' ');
    out.Append(name);
    out.Append("=\"");
    AppendEscaped(out, value);
    out.Append('"');
}

void WriteEntry(algo::SecureString& out, const Entry& entry, std::size_t depth)
{
    Indent(out, depth);
    out.Append("<entry");
    AppendAttribute(out, "name", entry.Name());
    if (entry.FieldCount() == 0 && entry.Note().empty())
    {
        out.Append("/>\n");
        return;
    }
    out.Append(">\n");
    for (const Field& field : entry.Fields())
    {
        Indent(out, depth + 1);
        out.Append("<field");
        AppendAttribute(out, "name", field.name);
        AppendAttribute(out, "value", field.value);
        if (field.sensitive)
        {
            out.Append(" sensitive=\"true\"");
        }
        out.Append("/>\n");
    }
    if (!entry.Note().empty()) // written only when there is one, so older readers still open vaults without notes
    {
        Indent(out, depth + 1);
        out.Append("<note");
        AppendAttribute(out, "value", entry.Note());
        out.Append("/>\n");
    }
    Indent(out, depth);
    out.Append("</entry>\n");
}

// Recursion is bounded by kMaxDepth, which the model enforces.
void WriteChildren(algo::SecureString& out, const Group& group, std::size_t depth)
{
    for (const Node& child : group.Children())
    {
        if (const Entry* entry = child.AsEntry())
        {
            WriteEntry(out, *entry, depth);
            continue;
        }
        const Group& subgroup = *child.AsGroup();
        Indent(out, depth);
        out.Append("<group");
        AppendAttribute(out, "name", subgroup.Name());
        if (subgroup.Empty())
        {
            out.Append("/>\n");
            continue;
        }
        out.Append(">\n");
        WriteChildren(out, subgroup, depth + 1);
        Indent(out, depth);
        out.Append("</group>\n");
    }
}

} // namespace

algo::SecureString EncodeXml(const Vault& vault)
{
    algo::SecureString out;
    out.Append("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    if (vault.Root().Empty())
    {
        out.Append("<pash version=\"1\"/>\n");
        return out;
    }
    out.Append("<pash version=\"1\">\n");
    WriteChildren(out, vault.Root(), 1);
    out.Append("</pash>\n");
    return out;
}

} // namespace pash::core
