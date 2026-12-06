#include "ChatWindow.hpp"

#include "Localization.hpp"

#include <MyGUI_EditBox.h>
#include <MyGUI_LayerManager.h>
#include <SDL_keyboard.h>
#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwgui/windowmanagerimp.hpp"
#include "apps/openmw/mwinput/inputmanagerimp.hpp"
#include <MyGUI_InputManager.h>
#include <components/openmw-mp/TimedLog.hpp>

#include "../Networking.hpp"
#include "../Main.hpp"
#include "../LocalPlayer.hpp"

#include "../GuiController.hpp"


namespace mwmp::gui
{
    ChatWindow::ChatWindow(int x, int y, int w, int h)
            : WindowBase("tes3mp_chat.layout")
    {
        setCoord(x, y, w, h);

        getWidget(mCommandLine, "edit_Command");
        getWidget(mHistory, "list_History");

        // Set up the command line box
        mCommandLine->eventEditSelectAccept +=
                newDelegate(this, &ChatWindow::acceptCommand);
        mCommandLine->eventKeyButtonPressed +=
                newDelegate(this, &ChatWindow::keyPress);

        setTitle(tr("ChatTitle"));

        mHistory->setOverflowToTheLeft(true);
        mHistory->setEditWordWrap(true);
        mHistory->setTextShadow(true);
        mHistory->setTextShadowColour(MyGUI::Colour::Black);

        mHistory->setNeedKeyFocus(false);
        mCommandLine->setNeedKeyFocus(true);

        mCurrent = mCommandHistory.end();
        mCommandLine->setVisible(false);
    }

    void ChatWindow::onOpen()
    {
        // Give keyboard focus to the combo box whenever the console is
        // turned on
        setEditState(false);

        if (windowState == CHAT_DISABLED)
            windowState = CHAT_ENABLED;
    }

    void ChatWindow::onClose()
    {
        setEditState(false);
    }

    bool ChatWindow::exit()
    {
        //WindowBase::exit();
        return true;
    }

    bool ChatWindow::getEditState()
    {
        return editState;
    }

    bool ChatWindow::injectKeyPress(MyGUI::KeyCode key, MyGUI::Char character)
    {
        if (!editState)
            return false;

        // Game-mode visibility updates are allowed to clear MyGUI's focus. Restore it
        // immediately before dispatch so chat input never depends on a mouse click.
        MWBase::Environment::get().getWindowManager()->setKeyFocusWidget(mCommandLine);
        return MyGUI::InputManager::getInstance().injectKeyPress(key, character);
    }

    void ChatWindow::acceptCommand(MyGUI::EditBox *_sender)
    {
        const std::string &cm = mCommandLine->getOnlyText();

        // If they enter nothing, then it should be canceled.
        // Otherwise, there's no way of closing without having text.
        if (cm.empty())
        {
            mCommandLine->setCaption("");
            setEditState(false);
            return;
        }

        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Player: %s", cm.c_str());

        // Add the command to the history, and set the current pointer to
        // the end of the list
        if (mCommandHistory.empty() || mCommandHistory.back() != cm)
            mCommandHistory.push_back(cm);
        mCurrent = mCommandHistory.end();
        mEditString.clear();

        // Reset the command line before the command execution.
        // It prevents the re-triggering of the acceptCommand() event for the same command
        // during the actual command execution
        mCommandLine->setCaption("");
        setEditState(false);
        send(cm);
    }

    void ChatWindow::onResChange(int width, int height)
    {
        setCoord(10,10, width-10, height/2);
    }

    void ChatWindow::setFont(const std::string &fntName)
    {
        mHistory->setFontName(fntName);
        mCommandLine->setFontName(fntName);
    }

    void ChatWindow::print(const std::string &msg, const std::string &color)
    {
        if (windowState == CHAT_HIDDENMODE && !isVisible())
        {
            setVisible(true);
        }

        if(msg.size() == 0)
        {
            clean();
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Chat cleaned");
        }
        else
        {
            mHistory->addText(color + msg);
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "%s", msg.c_str());
        }
    }

    void ChatWindow::printOK(const std::string &msg)
    {
        print(msg + "\n", "#FF00FF");
    }

    void ChatWindow::printError(const std::string &msg)
    {
        print(msg + "\n", "#FF2222");
    }

    void ChatWindow::send(const std::string &str)
    {
        LocalPlayer *localPlayer = Main::get().getLocalPlayer();

        Networking *networking = Main::get().getNetworking();

        localPlayer->chatMessage = str;

        networking->getPlayerPacket(ID_CHAT_MESSAGE)->setPlayer(localPlayer);
        networking->getPlayerPacket(ID_CHAT_MESSAGE)->Send();
    }

    void ChatWindow::clean()
    {
        mHistory->setCaption("");
    }

    void ChatWindow::pressedChatMode()
    {
        windowState++;
        if (windowState == 3) windowState = 0;

        std::string chatMode = windowState == CHAT_DISABLED ? tr("ChatHidden") :
                               windowState == CHAT_ENABLED ? tr("ChatVisible") :
                               tr("ChatWhenNeeded");

        LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Switch chat mode to %s", chatMode.c_str());
        MWBase::Environment::get().getWindowManager()->messageBox(chatMode);

        switch (windowState)
        {
            case CHAT_DISABLED:
                setVisible(false);
                setEditState(false);
                break;
            case CHAT_ENABLED:
                setVisible(true);
                break;
            default: //CHAT_HIDDENMODE
                setVisible(true);
                curTime = 0;
        }
    }

    void ChatWindow::setWindowVisible(bool visible)
    {
        if (visible)
        {
            if (windowState == CHAT_DISABLED)
                windowState = CHAT_ENABLED;
            setVisible(true);
        }
        else
        {
            windowState = CHAT_DISABLED;
            setEditState(false);
            setVisible(false);
        }
    }

    void ChatWindow::setEditState(bool state)
    {
        editState = state;
        mCommandLine->setVisible(state);

        MWBase::WindowManager* windowManager = MWBase::Environment::get().getWindowManager();
        if (state)
        {
            MyGUI::LayerManager::getInstance().upLayerItem(mMainWidget);
            windowManager->setKeyFocusWidget(mCommandLine);
            mCommandLine->setTextCursor(mCommandLine->getTextLength());
        }
        else if (MyGUI::InputManager::getInstance().getKeyFocusWidget() == mCommandLine)
            windowManager->setKeyFocusWidget(nullptr);
    }

    void ChatWindow::pressedSay()
    {
        if (windowState == CHAT_DISABLED)
        {
            windowState = CHAT_ENABLED;
            setVisible(true);
        }

        if (!mCommandLine->getVisible())
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Opening chat.");

        if (windowState == CHAT_HIDDENMODE)
        {
            setVisible(true);
            curTime = 0;
        }

        setEditState(true);
    }

    void ChatWindow::keyPress(MyGUI::Widget *_sender, MyGUI::KeyCode key, MyGUI::Char _char)
    {
        if (key == MyGUI::KeyCode::Escape)
        {
            mCommandLine->setCaption("");
            setEditState(false);
            return;
        }

        if (mCommandHistory.empty()) return;

        // Traverse history with up and down arrows
        if (key == MyGUI::KeyCode::ArrowUp)
        {
            // If the user was editing a string, store it for later
            if (mCurrent == mCommandHistory.end())
                mEditString = mCommandLine->getOnlyText();

            if (mCurrent != mCommandHistory.begin())
            {
                --mCurrent;
                mCommandLine->setCaption(*mCurrent);
            }
        }
        else if (key == MyGUI::KeyCode::ArrowDown)
        {
            if (mCurrent != mCommandHistory.end())
            {
                ++mCurrent;

                if (mCurrent != mCommandHistory.end())
                    mCommandLine->setCaption(*mCurrent);
                else
                    // Restore the edit string
                    mCommandLine->setCaption(mEditString);
            }
        }

    }

    void ChatWindow::update(float dt)
    {
        if (editState)
        {
            MWBase::WindowManager* windowManager = MWBase::Environment::get().getWindowManager();
            MyGUI::InputManager& inputManager = MyGUI::InputManager::getInstance();

            if (windowManager->isInteractiveMessageBoxActive() || inputManager.isModalAny())
                setEditState(false);
            else if (inputManager.getKeyFocusWidget() != mCommandLine || SDL_IsTextInputActive() != SDL_TRUE)
            {
                // OpenMW can clear an overlay's focus when normal game-mode visibility is refreshed.
                // Keep chat authoritative for keyboard input until the message is sent or cancelled.
                windowManager->setKeyFocusWidget(mCommandLine);
                mCommandLine->setTextCursor(mCommandLine->getTextLength());
            }
        }

        if (windowState == CHAT_HIDDENMODE && !editState && isVisible())
        {
            curTime += dt;
            if (curTime >= delay)
            {
                setEditState(false);
                setVisible(false);
            }
        }
    }

    void ChatWindow::setDelay(float newDelay)
    {
        this->delay = newDelay;
    }
}
