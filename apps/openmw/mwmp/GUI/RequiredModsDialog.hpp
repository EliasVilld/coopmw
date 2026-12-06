#ifndef OPENMW_MWMP_GUI_REQUIREDMODSDIALOG_HPP
#define OPENMW_MWMP_GUI_REQUIREDMODSDIALOG_HPP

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
    class Tes3mpRowList;

    // A mod of a server as the lists show it
    struct ModRow
    {
        std::string name;
        std::string version; // empty: any version
        std::string problem; // what the player lacks (refusal window only)
        std::string link;    // empty: the server gave none
    };

    // Mods in a list sorted by its headers (by name at first): Mod, Version, [Problem], and a "Link" button on each
    // row with a link
    void setModRows(Tes3mpRowList& list, const std::vector<ModRow>& rows, bool problems);
    // "Yes (<count>)" or "No", for the line "Modded" of a server
    std::string moddedText(std::size_t count);
    // A problem in the player's language: "<file> missing" or "different version of <file>"
    std::string describeModProblem(const RequiredModProblem& problem);
    // The required-mods refusal in the player's language, its lines from the problems (empty: none known)
    std::string describeRequiredModsRefusal(const RequiredModList& mods, const std::vector<RequiredModProblem>& problems);
    // The address comes from the server: shown and confirmed before the web browser opens it
    void confirmModLink(PromptDialog& confirm, const std::string& link);
    // Replacement of the web browser (test client)
    void setModLinkOpener(std::function<void(const std::string&)> opener);

    // Refusal by a server whose required mods the player lacks: one row per missing file or different version, with
    // the mod's version and a "Link" button (asks first, the address shown, then opens the web browser)
    class RequiredModsDialog : public MWGui::WindowModal
    {
    public:
        using Row = ModRow;

        RequiredModsDialog();
        ~RequiredModsDialog() override;

        // closed() is called once the window is closed (Close or Escape)
        void open(const std::string& title, const std::string& message, std::vector<Row> rows,
            std::function<void()> closed);
        void close(); // hidden without callback
        bool isOpen() const { return mOpen; }

        bool exit() override; // Escape
        void onFrame(float duration) override;
        void setFrameOwner(std::function<void(float)> owner) { mFrameOwner = std::move(owner); }

        // Test hooks: rows in the given order, the list as shown (sort, headers), same path as the "Link" button of
        // a row in the given order (false: no such row or no link), the confirmation window, the web browser
        const std::vector<Row>& getRows() const { return mRows; }
        Tes3mpRowList& getList() { return *mList; }
        bool clickOpenLink(size_t row);
        PromptDialog& getConfirmDialog() { return *mConfirm; }
        static void setLinkOpener(std::function<void(const std::string&)> opener) { setModLinkOpener(std::move(opener)); }

    private:
        void onCloseClicked(MyGUI::Widget* sender);
        void onLinkClicked(Tes3mpRowList* sender, const std::string& rowKey, const std::string& columnKey);
        void finish();

        MyGUI::EditBox* mMessage;
        Tes3mpRowList* mList;
        MyGUI::Button* mCloseButton;
        std::unique_ptr<PromptDialog> mConfirm;

        std::vector<Row> mRows;
        bool mOpen{ false };
        std::function<void()> mClosed;
        std::function<void(float)> mFrameOwner;
    };
}

#endif // OPENMW_MWMP_GUI_REQUIREDMODSDIALOG_HPP
