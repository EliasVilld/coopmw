#include "ServerRules.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>

#include <MyGUI_Button.h>
#include <MyGUI_Gui.h>
#include <MyGUI_TextBox.h>
#include <MyGUI_TextIterator.h>

#include <components/misc/strings/algorithm.hpp>
#include <components/openmw-mp/GameLanguage.hpp>
#include <components/openmw-mp/RequiredMods.hpp>

#include "../DataFilesCheck.hpp"
#include "Localization.hpp"
#include "PromptDialog.hpp"
#include "RequiredModsDialog.hpp"
#include "Widgets.hpp"

namespace mwmp::gui
{
    namespace
    {
        const char* LINK_INDEX = "Tes3mpLinkIndex";

        std::string trimmed(const std::string& text)
        {
            const std::size_t first = text.find_first_not_of(" \t\r\n");
            if (first == std::string::npos)
                return std::string();
            return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
        }

        // lower case, '_' as a space, spaces gathered: "Tamriel_Rebuilt" and "tamriel  rebuilt" alike
        std::string matchKey(const std::string& text)
        {
            std::string key;
            for (char c : text)
            {
                const char lower = (c == '_') ? ' ' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (lower == ' ' && (key.empty() || key.back() == ' '))
                    continue;
                key += lower;
            }
            while (!key.empty() && key.back() == ' ')
                key.pop_back();
            return key;
        }

        // A file named after an abbreviation of the rule's name (TR_Mainland for "Tamriel Rebuilt", Cyr_Main for
        // "Project Cyrodiil"): the part of the file name before its first '_' is the initials of the rule's words, or
        // the start of one of its words (never a whole word: Tamriel_Data is not Tamriel Rebuilt)
        bool isAbbreviation(const std::string& fileKey, const std::string& ruleKey)
        {
            const std::size_t bar = fileKey.find(' ');
            if (bar == std::string::npos || bar < 2)
                return false;
            const std::string prefix = fileKey.substr(0, bar);
            std::vector<std::string> words;
            std::string word;
            for (char c : ruleKey + " ")
            {
                if (std::isalnum(static_cast<unsigned char>(c)))
                    word += c;
                else if (!word.empty())
                {
                    words.push_back(word);
                    word.clear();
                }
            }
            std::string initials;
            for (const std::string& each : words)
                initials += each[0];
            if (words.size() >= 2 && initials == prefix)
                return true;
            for (const std::string& each : words)
                if (each.size() > prefix.size() && each.compare(0, prefix.size(), prefix) == 0)
                    return true;
            return false;
        }

        bool isDescriptionKey(const std::string& key)
        {
            return matchKey(trimmed(key)) == "description";
        }

        bool isWebAddress(const std::string& value)
        {
            const std::string text = matchKey(trimmed(value));
            return (text.rfind("http://", 0) == 0 || text.rfind("https://", 0) == 0) && text.find(' ') == std::string::npos;
        }
    }

    std::string languageText(const std::string& code)
    {
        if (code.empty())
            return tr("Unknown");
        std::string name = tr(DataFilesCheck::languageKey(code)); // written as inside a sentence
        if (!name.empty() && name[0] >= 'a' && name[0] <= 'z')
            name[0] = static_cast<char>(name[0] - 'a' + 'A');
        return name;
    }

    SortedServerRules sortServerRules(const ServerRuleList& rules)
    {
        SortedServerRules sorted;
        for (const auto& rule : rules)
        {
            if (isDescriptionKey(rule.first))
            {
                if (sorted.description.empty())
                    sorted.description = rule.second;
            }
            else if (Misc::StringUtils::ciEqual(rule.first, GameLanguage::RULE))
                sorted.language = DataFilesCheck::knownLanguage(trimmed(rule.second));
            else if (isWebAddress(rule.second))
                sorted.links.push_back({ rule.first, trimmed(rule.second) });
            else if (!trimmed(rule.second).empty()) // a rule without value says nothing
                sorted.rules.push_back(rule);
        }
        return sorted;
    }

    ServerRuleList masterRules(const QueryData& data)
    {
        ServerRuleList rules;
        for (const auto& rule : data.rules)
        {
            std::ostringstream value;
            if (rule.second.type == 's')
                value << rule.second.str;
            else
                value << rule.second.val;
            rules.emplace_back(rule.first, value.str());
        }
        return rules;
    }

    std::string ruleDescription(const QueryData& data)
    {
        for (const auto& rule : data.rules)
            if (rule.second.type == 's' && isDescriptionKey(rule.first))
                return rule.second.str;
        return std::string();
    }

    std::vector<ServerDetails::Mod> contentFileMods(const std::vector<Plugin>& plugins, ServerRuleList& rules)
    {
        std::vector<ServerDetails::Mod> mods;
        std::vector<bool> used(rules.size(), false);
        for (const Plugin& plugin : plugins)
        {
            ServerDetails::Mod mod;
            mod.name = plugin.name.substr(0, plugin.name.rfind('.'));
            mod.type = contentFileType(plugin.name);
            const std::string key = matchKey(mod.name);
            for (std::size_t i = 0; i < rules.size() && !key.empty(); ++i)
            {
                if (!used[i] && matchKey(trimmed(rules[i].first)) == key)
                {
                    mod.version = trimmed(rules[i].second);
                    used[i] = true;
                    break;
                }
            }
            // else a rule giving a version (a digit in it) named by the words the file name abbreviates
            for (std::size_t i = 0; i < rules.size() && mod.version.empty() && !key.empty(); ++i)
            {
                const std::string value = trimmed(rules[i].second);
                if (value.find_first_of("0123456789") != std::string::npos
                    && isAbbreviation(key, matchKey(trimmed(rules[i].first))))
                {
                    mod.version = value;
                    used[i] = true;
                }
            }
            if (mod.version.empty())
            {
                char checksum[16];
                std::snprintf(checksum, sizeof(checksum), "CRC %08X", plugin.hash);
                mod.version = checksum;
            }
            mods.push_back(std::move(mod));
        }
        ServerRuleList left;
        for (std::size_t i = 0; i < rules.size(); ++i)
            if (!used[i])
                left.push_back(std::move(rules[i]));
        rules = std::move(left);
        return mods;
    }

    LinkRows::LinkRows(MyGUI::Widget* parent, PromptDialog& confirm)
        : mParent(parent)
        , mConfirm(confirm)
    {
        mTitle = mParent->createWidget<MyGUI::TextBox>(
            "SandText", MyGUI::IntCoord(0, 0, 10, 18), MyGUI::Align::Left | MyGUI::Align::Top);
        mTitle->setCaption(MyGUI::TextIterator::toTagsString(tr("ServerLinks")));
        mTitle->setVisible(false);
    }

    void LinkRows::setLinks(const std::vector<ServerLink>& links)
    {
        for (Row& row : mRows)
        {
            MyGUI::Gui::getInstance().destroyWidget(row.name);
            MyGUI::Gui::getInstance().destroyWidget(row.button);
        }
        mRows.clear();
        mLinks = links;
        for (std::size_t i = 0; i < mLinks.size(); ++i)
        {
            Row row;
            row.name = mParent->createWidget<MyGUI::TextBox>(
                "SandBrightText", MyGUI::IntCoord(0, 0, 10, 18), MyGUI::Align::Left | MyGUI::Align::Top);
            row.button = mParent->createWidget<MyGUI::Button>(
                "MW_Button", MyGUI::IntCoord(0, 0, 10, 24), MyGUI::Align::Left | MyGUI::Align::Top);
            row.button->setCaption(MyGUI::TextIterator::toTagsString(tr("ModsLinkButton")));
            row.button->setSize(row.button->getTextSize() + MyGUI::IntSize(24, 8)); // as an auto-sized button
            row.button->setUserString(LINK_INDEX, std::to_string(i));
            row.button->eventMouseButtonClick += MyGUI::newDelegate(this, &LinkRows::onButtonClicked);
            setTextToolTip(row.button, mLinks[i].url);
            mRows.push_back(row);
        }
    }

    int LinkRows::place(int left, int top, int width, int bottomLimit)
    {
        mShown = 0;
        const bool any = mVisible && !mLinks.empty();
        mTitle->setVisible(any);
        if (!any)
        {
            for (Row& row : mRows)
            {
                row.name->setVisible(false);
                row.button->setVisible(false);
            }
            mBottom = top;
            return top;
        }
        const int line = defaultFontHeight() + 2;
        mTitle->setCoord(left, top, width, line);
        int bottom = top + line;
        for (std::size_t i = 0; i < mRows.size(); ++i)
        {
            Row& row = mRows[i];
            const int height = std::max(line, row.button->getHeight());
            const int rowTop = bottom + BUTTON_SPACING;
            const bool fits = bottomLimit <= 0 || rowTop + height <= bottomLimit;
            row.name->setVisible(fits);
            row.button->setVisible(fits);
            if (!fits)
                continue;
            row.button->setPosition(left + width - row.button->getWidth(), rowTop + (height - row.button->getHeight()) / 2);
            const int nameWidth = std::max(0, width - row.button->getWidth() - WIDGET_SPACING);
            row.name->setCoord(left, rowTop + (height - line) / 2, nameWidth, line);
            // a name longer than its room ends with "...", the whole name and the address in the tool tip
            const bool cut = setFittedCaption(row.name, mLinks[i].name, nameWidth);
            row.name->setNeedMouseFocus(cut);
            setTextToolTip(row.name, cut ? mLinks[i].name + "\n\n" + mLinks[i].url : std::string());
            bottom = rowTop + height;
            ++mShown;
        }
        // the title alone does not stay: no row fits
        if (mShown == 0)
        {
            mTitle->setVisible(false);
            bottom = top;
        }
        mBottom = bottom;
        return bottom;
    }

    void LinkRows::setVisible(bool visible)
    {
        mVisible = visible;
        if (!visible)
            place(0, 0, 0);
    }

    void LinkRows::onButtonClicked(MyGUI::Widget* sender)
    {
        click(static_cast<std::size_t>(std::atoi(std::string(sender->getUserString(LINK_INDEX)).c_str())));
    }

    bool LinkRows::click(std::size_t index)
    {
        if (index >= mRows.size() || !mRows[index].button->getVisible())
            return false;
        confirmModLink(mConfirm, mLinks[index].url);
        return true;
    }

    std::string LinkRows::describe() const
    {
        std::ostringstream out;
        out << "\"";
        for (std::size_t i = 0; i < mLinks.size(); ++i)
            out << (i ? ";" : "") << mLinks[i].name << "=" << mLinks[i].url;
        out << "\" linksshown=" << mShown;
        return out.str();
    }
}
