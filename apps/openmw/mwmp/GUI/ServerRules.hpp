#ifndef OPENMW_MWMP_GUI_SERVERRULES_HPP
#define OPENMW_MWMP_GUI_SERVERRULES_HPP

#include <string>
#include <utility>
#include <vector>

#include <components/openmw-mp/Master/MasterData.hpp>
#include <components/openmw-mp/Master/ServerDetails.hpp>

namespace MyGUI
{
    class Button;
    class TextBox;
    class Widget;
}

namespace mwmp::gui
{
    class PromptDialog;

    using ServerRuleList = std::vector<std::pair<std::string, std::string>>;

    // A web address given by a server in one of its rules, shown under the rule's name
    struct ServerLink
    {
        std::string name;
        std::string url;
    };

    // The rules of a server sorted out for the player: the description and the web addresses leave the rules list
    struct SortedServerRules
    {
        std::string description; // rule "description", whatever its case; empty: none
        std::vector<ServerLink> links;
        std::string language; // known code of the rule "gameLanguage"; empty: none, or one this client does not know
        ServerRuleList rules; // the other rules with a value, in their order
    };

    // Name of a game language, as a line of its own; empty code: unknown
    std::string languageText(const std::string& code);

    SortedServerRules sortServerRules(const ServerRuleList& rules);
    // The rules relayed by the master server, as text
    ServerRuleList masterRules(const QueryData& data);
    // Description of a server among its rules (key without case); empty: none
    std::string ruleDescription(const QueryData& data);

    // The mods of a server that does not give its required mods (TES3MP 0.8.1): the content files it announces to the
    // master server, each with the version written in the rule named after it (file name without extension, no case,
    // spaces and '_' alike), else in a rule whose name the file name abbreviates (TR_Mainland: "Tamriel Rebuilt"),
    // else its checksum. The rules giving a version leave the list.
    std::vector<ServerDetails::Mod> contentFileMods(const std::vector<Plugin>& plugins, ServerRuleList& rules);

    // A "Links" title then one row per link (its name, a button that asks before opening it), made by code and
    // placed as the other rows of its window
    class LinkRows
    {
    public:
        LinkRows(MyGUI::Widget* parent, PromptDialog& confirm);
        void setLinks(const std::vector<ServerLink>& links);
        bool empty() const { return mLinks.empty(); }
        // Rows from top, the title first; returns the bottom of the last row shown (top when none). Rows below
        // bottomLimit are hidden (0: no limit)
        int place(int left, int top, int width, int bottomLimit = 0);
        void setVisible(bool visible);
        int bottom() const { return mBottom; } // of the last place()
        // Same path as a click on a link's button (test client); false when there is no such row
        bool click(std::size_t index);
        // "name=url;..." and how many rows are shown, for the test client
        std::string describe() const;

    private:
        struct Row
        {
            MyGUI::TextBox* name = nullptr;
            MyGUI::Button* button = nullptr;
        };

        MyGUI::Widget* mParent;
        PromptDialog& mConfirm;
        MyGUI::TextBox* mTitle { nullptr };
        std::vector<ServerLink> mLinks;
        std::vector<Row> mRows;
        bool mVisible { true };
        std::size_t mShown { 0 };
        int mBottom { 0 };

        void onButtonClicked(MyGUI::Widget* sender);
    };
}

#endif // OPENMW_MWMP_GUI_SERVERRULES_HPP
