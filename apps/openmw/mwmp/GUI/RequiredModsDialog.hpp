#ifndef OPENMW_MWMP_GUI_REQUIREDMODSDIALOG_HPP
#define OPENMW_MWMP_GUI_REQUIREDMODSDIALOG_HPP

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <MyGUI_Button.h>
#include <MyGUI_EditBox.h>

#include <components/openmw-mp/RequiredMods.hpp>

#include "apps/openmw/mwgui/windowbase.hpp"

namespace mwmp::gui
{
    class PromptDialog;
    class Tes3mpCheckBox;
    class Tes3mpRowList;

    // A mod of a server as the lists show it
    struct ModRow
    {
        std::string name;
        std::string version; // empty: any version
        std::string problem; // what the player lacks (refusal window only)
        std::string link;    // empty: the server gave none
        std::string type;    // "ESP + Lua", empty: unknown
    };

    // Colour of a data file row
    // From Plain to Problem, each asks more of the player: compared when rows are merged
    enum class RowTone
    {
        Plain,
        Moved,    // blue
        Enabled,  // green
        Download, // orange
        Problem,  // red
        Disabled  // grey
    };

    struct DataFileRow
    {
        std::size_t place = 0; // in the server's load order, 0: none (extra file, Lua mod)
        std::string file;
        std::vector<std::string> otherFiles; // of the same mod, shown in this row
        std::string state;    // in the player's language
        bool problem = false; // the player's file differs from the server's
        bool change = false;  // "Adjust" changes it
        RowTone tone = RowTone::Plain;
        std::string action; // what "Adjust" does with it, empty: nothing
        std::string mod;    // the required mod that names it, empty: none
        std::string link;   // empty: the server gave none
    };

    // Mods in a list sorted by its headers (by name at first): Mod, then Version and Problem, or Type and Version, and
    // a "Link" button on each row with a link
    void setModRows(Tes3mpRowList& list, const std::vector<ModRow>& rows, bool problems);
    // "Yes (<count>)" or "No", for the line "Modded" of a server
    std::string moddedText(std::size_t count);
    // Data files in a list sorted by the server's order at first; the "Action" column only when a row has one.
    // Returns the width the mod names need, as that column takes the room left
    int setDataFileRows(Tes3mpRowList& list, const std::vector<DataFileRow>& rows, const std::string& stateHeader,
        bool differencesOnly);
    // A problem in the player's language: "<file> missing" or "different version of <file>"
    std::string describeModProblem(const RequiredModProblem& problem);
    // The required-mods refusal in the player's language, its lines from the problems (empty: none known)
    std::string describeRequiredModsRefusal(const RequiredModList& mods, const std::vector<RequiredModProblem>& problems);
    // The address comes from the server: shown and confirmed before the web browser opens it
    void confirmModLink(PromptDialog& confirm, const std::string& link);
    // "https://www.nexusmods.com/..." gives "nexusmods.com"; empty for anything but http and https
    std::string linkSite(const std::string& link);
    // Sites whose links open without asking, as the player chose
    bool isLinkSiteRemembered(const std::string& site);
    std::size_t rememberedLinkSiteCount();
    bool forgetLinkSites(); // false: the settings could not be saved
    // Replacement of the web browser (test client)
    void setModLinkOpener(std::function<void(const std::string&)> opener);

    // Refusal by a server whose required mods the player lacks: one row per missing file or different version, with
    // the mod's version and a "Link" button (asks first, the address shown, then opens the web browser). Also the
    // refusal for the data files: the server's list in its order, with the state of each file
    class RequiredModsDialog : public MWGui::WindowModal
    {
    public:
        using Row = ModRow;

        RequiredModsDialog();
        ~RequiredModsDialog() override;

        // closed() is called once the window is closed (Close or Escape)
        void open(const std::string& title, const std::string& message, std::vector<Row> rows,
            std::function<void()> closed);
        void openDataFiles(const std::string& title, const std::string& message, std::vector<DataFileRow> rows,
            std::function<void()> closed, const std::string& stateHeader);
        // New rows in the open window, its sort and link question left alone
        void updateRows(const std::string& message, std::vector<Row> rows);
        void updateDataFiles(const std::string& message, std::vector<DataFileRow> rows);
        // A second button left of Close, empty caption: none
        void setAction(const std::string& caption, bool enabled, std::function<void()> clicked);
        void setActionEnabled(bool enabled);
        void setCloseCaption(const std::string& caption); // "Close" at each open
        void setMessage(const std::string& message);
        void close(); // hidden without callback
        // The window of the data files grows to its content up to this size, 0: the screen's
        void setMaxSize(const MyGUI::IntSize& size) { mMaxSize = size; }
        bool isOpen() const { return mOpen; }

        bool exit() override; // Escape
        void onFrame(float duration) override;
        void setFrameOwner(std::function<void(float)> owner) { mFrameOwner = std::move(owner); }

        // Test hooks: rows in the given order, the list as shown (sort, headers), same path as the "Link" button of
        // a row in the given order (false: no such row or no link), the confirmation window, the web browser
        const std::vector<Row>& getRows() const { return mRows; }
        const std::vector<DataFileRow>& getDataFileRows() const { return mFileRows; }
        const std::string& getMessage() const { return mMessageText; }
        Tes3mpRowList& getList() { return *mList; }
        bool clickOpenLink(size_t row);
        // Same path as the check box "Differences only": false when hidden
        bool clickDifferences();
        // Same path as the action button: false when hidden or disabled
        bool clickAction();
        std::string getActionCaption() const;
        bool isActionEnabled() const;
        PromptDialog& getConfirmDialog() { return *mConfirm; }
        static void setLinkOpener(std::function<void(const std::string&)> opener) { setModLinkOpener(std::move(opener)); }

    private:
        void onCloseClicked(MyGUI::Widget* sender);
        void onActionClicked(MyGUI::Widget* sender);
        void onDifferencesChanged(Tes3mpCheckBox* sender, bool checked);
        void placeButtons();
        void onLinkClicked(Tes3mpRowList* sender, const std::string& rowKey, const std::string& columnKey);
        void finish();
        void show(const std::string& title, const std::string& message, std::function<void()> closed);
        void fitToFiles(int modWidth);

        MyGUI::EditBox* mMessage;
        Tes3mpRowList* mList;
        MyGUI::Button* mCloseButton;
        MyGUI::Button* mActionButton;
        Tes3mpCheckBox* mDifferencesCheck;
        std::function<void()> mAction;
        std::unique_ptr<PromptDialog> mConfirm;

        std::vector<Row> mRows;
        std::vector<DataFileRow> mFileRows; // shown instead of mRows when not empty
        std::string mStateHeader;
        std::string mMessageText;
        bool mOpen{ false };
        std::function<void()> mClosed;
        std::function<void(float)> mFrameOwner;
        MyGUI::IntSize mLayoutSize;
        MyGUI::IntSize mMaxSize;
    };
}

#endif // OPENMW_MWMP_GUI_REQUIREDMODSDIALOG_HPP
