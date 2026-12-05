#ifndef OPENMW_MWMP_GUI_REQUIREDMODSDIALOG_HPP
#define OPENMW_MWMP_GUI_REQUIREDMODSDIALOG_HPP

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <MyGUI_Button.h>
#include <MyGUI_EditBox.h>
#include <MyGUI_ListBox.h>

#include "apps/openmw/mwgui/windowbase.hpp"

namespace mwmp::gui
{
    class PromptDialog;

    // Refusal by a server whose required mods the player lacks: one row per missing file or different version,
    // with the mod's link. "Open link" asks first (the address is shown), then opens the web browser.
    class RequiredModsDialog : public MWGui::WindowModal
    {
    public:
        struct Row
        {
            std::string text; // "<mod>: <file> missing" or "<mod>: different version of <file>"
            std::string link; // empty: the server gave none
        };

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

        // Test hooks: rows shown, same path as selecting a row and clicking "Open link" (false: no such row or no
        // link), the confirmation window, and a replacement of the web browser
        const std::vector<Row>& getRows() const { return mRows; }
        bool clickOpenLink(size_t row);
        PromptDialog& getConfirmDialog() { return *mConfirm; }
        static void setLinkOpener(std::function<void(const std::string&)> opener);

    private:
        void updateButtons();
        void onOpenLinkClicked(MyGUI::Widget* sender);
        void onCloseClicked(MyGUI::Widget* sender);
        void onRowSelected(MyGUI::ListBox* sender, size_t index);
        void confirmLink(const std::string& link);
        void finish();

        MyGUI::EditBox* mMessage;
        MyGUI::ListBox* mList;
        MyGUI::Button* mOpenLinkButton;
        MyGUI::Button* mCloseButton;
        std::unique_ptr<PromptDialog> mConfirm;

        std::vector<Row> mRows;
        bool mOpen{ false };
        std::function<void()> mClosed;
        std::function<void(float)> mFrameOwner;
    };
}

#endif // OPENMW_MWMP_GUI_REQUIREDMODSDIALOG_HPP
