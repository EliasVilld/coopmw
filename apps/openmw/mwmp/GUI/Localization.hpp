#ifndef OPENMW_MWMP_GUI_LOCALIZATION_HPP
#define OPENMW_MWMP_GUI_LOCALIZATION_HPP

#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace mwmp::gui
{
    // Text of our interfaces in the player's language: l10n context "TES3MP" (files/data/l10n/TES3MP), English when
    // a key is missing in the preferred locales. Named arguments, given as text: tr("Key", { { "ping", "42" } }), or as a
    // number for the plural forms of a count: tr("Key", { { "count", 3 } })
    using Argument = std::variant<std::string, int>;
    std::string tr(std::string_view key);
    std::string tr(std::string_view key, std::initializer_list<std::pair<std::string_view, Argument>> args);
}

#endif
