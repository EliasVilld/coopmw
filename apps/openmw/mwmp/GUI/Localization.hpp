#ifndef OPENMW_MWMP_GUI_LOCALIZATION_HPP
#define OPENMW_MWMP_GUI_LOCALIZATION_HPP

#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

namespace mwmp::gui
{
    // Text of our interfaces in the player's language: l10n context "TES3MP" (files/data/l10n/TES3MP), English when
    // a key is missing in the preferred locales. Named arguments, all given as text: tr("Key", { { "ping", "42" } })
    std::string tr(std::string_view key);
    std::string tr(std::string_view key, std::initializer_list<std::pair<std::string_view, std::string>> args);
}

#endif
