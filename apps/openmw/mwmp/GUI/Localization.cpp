#include "Localization.hpp"

#include <vector>

#include <unicode/fmtable.h>
#include <unicode/unistr.h>

#include <components/l10n/manager.hpp>

#include "apps/openmw/mwbase/environment.hpp"

namespace mwmp::gui
{
    std::string tr(std::string_view key)
    {
        return tr(key, {});
    }

    std::string tr(std::string_view key, std::initializer_list<std::pair<std::string_view, std::string>> args)
    {
        std::vector<icu::UnicodeString> names;
        std::vector<icu::Formattable> values;
        for (const auto& [name, value] : args)
        {
            names.push_back(icu::UnicodeString::fromUTF8(icu::StringPiece(name.data(), static_cast<int32_t>(name.size()))));
            values.emplace_back(icu::UnicodeString::fromUTF8(icu::StringPiece(value.data(), static_cast<int32_t>(value.size()))));
        }
        return MWBase::Environment::get().getL10nManager()->getContext("TES3MP")->formatMessage(key, names, values);
    }
}
