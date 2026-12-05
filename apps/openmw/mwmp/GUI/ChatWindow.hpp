#ifndef OPENMW_MWMP_GUI_CHATWINDOW_HPP
#define OPENMW_MWMP_GUI_CHATWINDOW_HPP

#include <list>
#include <string>
#include <vector>

#include "apps/openmw/mwgui/windowbase.hpp"

namespace mwmp
{
    class GuiController;
}

namespace mwmp::gui
{
    class ChatWindow : public MWGui::WindowBase
    {
        friend class mwmp::GuiController;
    public:
        enum
        {
            CHAT_DISABLED = 0,
            CHAT_ENABLED,
            CHAT_HIDDENMODE
        } CHAT_WIN_STATE;

        MyGUI::EditBox* mCommandLine;
        MyGUI::EditBox* mHistory;

        using StringList = std::list<std::string>;

        // History of previous entered commands
        StringList mCommandHistory;
        StringList::iterator mCurrent;
        std::string mEditString;

        ChatWindow(int x, int y, int w, int h);

        void pressedChatMode(); //switch chat mode
        void pressedSay(); // switch chat focus (if chat mode != CHAT_DISABLED)
        void setWindowVisible(bool visible);
        void setDelay(float newDelay);

        void update(float dt);

        virtual void onOpen();
        virtual void onClose();

        virtual bool exit();

        bool getEditState();

        bool injectKeyPress(MyGUI::KeyCode key, MyGUI::Char character);

        void setFont(const std::string &fntName);

        void onResChange(int width, int height);

        // Print a message to the console, in specified color.
        void print(const std::string &msg, const std::string& color = "#FFFFFF");

        // Clean chat
        void clean();

        // These are pre-colored versions that you should use.

        /// Output from successful console command
        void printOK(const std::string &msg);

        /// Error message
        void printError(const std::string &msg);

        void send(const std::string &str);

    protected:

    private:

        void keyPress(MyGUI::Widget* _sender,
                      MyGUI::KeyCode key,
                      MyGUI::Char _char);

        void acceptCommand(MyGUI::EditBox* _sender);

        void setEditState(bool state);

        int windowState = CHAT_DISABLED;
        bool editState = false;
        float delay = 3.f;
        float curTime = 0.f;
    };
}
#endif //OPENMW_MWMP_GUI_CHATWINDOW_HPP
