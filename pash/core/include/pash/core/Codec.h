/**
 * @file Codec.h
 * @brief pash's plain XML format, version 1: the decrypted payload of pash.db, and the plaintext form of
 * `export --plain` and `import` (ARCHITECTURE.md §6.3).
 * @code{.xml}
 * <?xml version="1.0" encoding="UTF-8"?>
 * <pash version="1">
 *   <group name="work">
 *     <entry name="github">
 *       <field name="username" value="tony"/>
 *       <field name="password" value="s3cret" sensitive="true"/>
 *     </entry>
 *   </group>
 * </pash>
 * @endcode
 */

#pragma once

#include "pash/core/Export.h"
#include "pash/core/Vault.h"

#include <pash/algo/SecureString.h>

#include <string_view>

namespace pash::core
{

/**
 * @brief Write a vault as plain XML, deterministically: the same vault always gives the same bytes.
 * @details Children appear in Children() order and fields in their order. `& < > "` are escaped, and tab, line feed
 * and carriage return in values are written as character references, so every value the model accepts survives a
 * round trip. The text is built in secure memory.
 */
[[nodiscard]] PASH_CORE_API algo::SecureString EncodeXml(const Vault& vault);

/**
 * @brief Read plain XML written by EncodeXml(), or by hand in the same format.
 * @details The reader is strict and does not depend on tinyxml2, so no unwiped copy of the text is made. It accepts an
 * XML declaration (UTF-8 only), comments, a UTF-8 byte-order mark, either quote style, the five predefined entities and
 * numeric character references. It rejects DOCTYPE, CDATA, processing instructions, text between elements, unknown
 * elements and attributes, duplicate attributes, duplicate names, names and values the model does not accept, and
 * nesting deeper than kMaxDepth. As XML requires, a literal tab or line break inside an attribute value reads as a
 * space.
 * @throws FormatError With the line of the problem.
 */
[[nodiscard]] PASH_CORE_API Vault DecodeXml(std::string_view text);

} // namespace pash::core
