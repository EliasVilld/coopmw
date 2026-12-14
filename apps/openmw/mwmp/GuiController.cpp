#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Base/BasePlayer.hpp>

#include <SDL_system.h>

#include <MyGUI_FactoryManager.h>
#include <MyGUI_Gui.h>
#include <MyGUI_ImageBox.h>
#include <MyGUI_InputManager.h>
#include <MyGUI_LanguageManager.h>
#include <MyGUI_RenderManager.h>
#include <MyGUI_RotatingSkin.h>
#include <MyGUI_ScrollView.h>
#include <MyGUI_TextIterator.h>

#include <extern/PicoSHA2/picosha2.h>

#include "../mwbase/environment.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/inputmanager.hpp"
#include "../mwbase/statemanager.hpp"
#include "../mwgui/mode.hpp"

#include "../mwgui/mapwindow.hpp"

#include "../mwworld/worldimp.hpp"
#include "../mwworld/player.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/cell.hpp"
#include <components/esm/refid.hpp>

#include "GuiController.hpp"
#include "ClientSettings.hpp"
#include "Main.hpp"
#include "Networking.hpp"
#include "GUI/PlayerMarkerCollection.hpp"
#include "GUI/ListDialog.hpp"
#include "GUI/ChatWindow.hpp"
#include "GUI/MyCharactersWindow.hpp"
#include "CharacterRegistry.hpp"
#include "LocalPlayer.hpp"
#include "DedicatedPlayer.hpp"
#include "PlayerRegistry.hpp"


mwmp::GuiController::GuiController(): mInputBox(0), mListBox(0), mServerBrowser(nullptr), mMyCharacters(nullptr), mPendingShowBrowser(false)
{
    mChat = nullptr;
    keySay = SDL_SCANCODE_Y;
    keyChatMode = SDL_SCANCODE_F2;
}

mwmp::GuiController::~GuiController()
{

}

void mwmp::GuiController::cleanUp()
{
    mPlayerMarkers.clear();
    if (mChat != nullptr)
        delete mChat;
    mChat = nullptr;
    closeServerBrowser(true); // its open dialogs need the window manager, which is destroyed next
    closeMyCharacters();
}

void mwmp::GuiController::refreshGuiMode(MWGui::GuiMode guiMode)
{
    if (MWBase::Environment::get().getWindowManager()->containsMode(guiMode))
    {
        MWBase::Environment::get().getWindowManager()->removeGuiMode(guiMode);
        MWBase::Environment::get().getWindowManager()->pushGuiMode(guiMode);
    }
}

void mwmp::GuiController::setupChat()
{
    assert(mChat == nullptr);

    float chatDelay = ClientSettings::getFloat("Chat", "delay", 5.f);
    int chatY = ClientSettings::getInt("Chat", "y", 10);
    int chatX = ClientSettings::getInt("Chat", "x", -10);
    int chatW = ClientSettings::getInt("Chat", "w", 390);
    int chatH = ClientSettings::getInt("Chat", "h", 250);

    // 0, 0 is the former default, kept in the file of many players: the chat would cover the ally frames
    if (chatX == 0 && chatY == 0)
    {
        chatX = -10;
        chatY = 10;
    }

    reloadChatKeys();

    // A negative x counts from the right edge of the screen
    const bool fromRight = chatX < 0;
    if (fromRight)
        chatX = MyGUI::RenderManager::getInstance().getViewSize().width - chatW + chatX;

    mChat = new gui::ChatWindow(chatX, chatY, chatW, chatH);
    if (fromRight)
        mChat->mMainWidget->setAlign(MyGUI::Align::Right | MyGUI::Align::Top);
    mChat->setDelay(chatDelay);
}

void mwmp::GuiController::reloadChatKeys()
{
    // Unknown key name: the default key
    const SDL_Scancode say = SDL_GetScancodeFromName(ClientSettings::getString("Chat", "keySay", "Y").c_str());
    const SDL_Scancode mode = SDL_GetScancodeFromName(ClientSettings::getString("Chat", "keyChatMode", "F2").c_str());
    keySay = say != SDL_SCANCODE_UNKNOWN ? say : SDL_SCANCODE_Y;
    keyChatMode = mode != SDL_SCANCODE_UNKNOWN ? mode : SDL_SCANCODE_F2;
}

void mwmp::GuiController::printChatMessage(std::string &msg)
{
    if (mChat != nullptr)
        mChat->print(msg);
}


void mwmp::GuiController::setChatVisible(bool chatVisible)
{
    if (mChat != nullptr)
        mChat->setWindowVisible(chatVisible);
}

void mwmp::GuiController::requestShowBrowser()
{
    Main::requestReturnToBrowser();
}

bool mwmp::GuiController::connectFromBrowser(const std::string& addr)
{
    if (mServerBrowser == nullptr || !mServerBrowser->isVisible())
        return false;
    mServerBrowser->doConnect(addr);
    return true;
}

void mwmp::GuiController::openCharacterWindow(const std::string& addr, const std::string& name,
    const std::string& message, bool newCharacter)
{
    showServerBrowser();
    if (newCharacter)
        mServerBrowser->newCharacterAt(addr);
    else
        mServerBrowser->askCharacterAt(addr, name, message);
}

void mwmp::GuiController::rejoin(const std::string& addr, const ContentAdjust::SignIn& signIn)
{
    showServerBrowser();
    mServerBrowser->rejoin(addr, signIn);
}

void mwmp::GuiController::playCharacter(const std::string& addr, const std::string& account)
{
    showServerBrowser();
    mServerBrowser->playCharacter(addr, account);
}

void mwmp::GuiController::showMyCharacters()
{
    if (mMyCharacters == nullptr)
        mMyCharacters = new gui::MyCharactersWindow();
    mMyCharacters->open();
}

void mwmp::GuiController::closeMyCharacters()
{
    if (mMyCharacters == nullptr)
        return;
    mMyCharacters->close();
    MWBase::Environment::get().getWindowManager()->removeDialog(std::unique_ptr<MWGui::Layout>(mMyCharacters));
    mMyCharacters = nullptr;
}

void mwmp::GuiController::destroyServerBrowser()
{
    // Null out mChat - cleanup() will destroy its MyGUI widgets via windowManager->clear().
    // We'll recreate it via setupChat() after cleanup.
    if (mChat != nullptr)
    {
        delete mChat;
        mChat = nullptr;
    }
    closeServerBrowser();
    closeMyCharacters();
}

void mwmp::GuiController::closeServerBrowser(bool destroyNow)
{
    // a ping thread still running only keeps its shared state, never the browser
    if (mServerBrowser == nullptr)
        return;
    if (destroyNow)
    {
        // Destroyed at once (removeDialog waits for a frame in game): exit of the game, automated tests
        mServerBrowser->setVisible(false);
        delete mServerBrowser;
    }
    else
        MWBase::Environment::get().getWindowManager()->removeDialog(std::unique_ptr<MWGui::Layout>(mServerBrowser));
    mServerBrowser = nullptr;
}

void mwmp::GuiController::showServerBrowser()
{
    if (mServerBrowser == nullptr)
        mServerBrowser = new gui::ServerBrowserWindow();
    else
        mServerBrowser->refresh();

    // shown again while visible, it was pushed twice on the modal stack; once destroyed, the copy left there
    // crashed WindowManager::update
    if (!mServerBrowser->isVisible())
        mServerBrowser->setVisible(true);
}

void mwmp::GuiController::showDialogList(const mwmp::BasePlayer::GUIMessageBox &guiMessageBox)
{
    MWBase::WindowManager *windowManager = MWBase::Environment::get().getWindowManager();
    
    if (mListBox != nullptr)
    {
        windowManager->removeCurrentModal(mListBox);
        windowManager->removeDialog(std::unique_ptr<MWGui::Layout>(mListBox));
        mListBox = nullptr;
    }

    std::vector<std::string> list;

    std::string buf;

    for (const auto &data : guiMessageBox.data)
    {
        if (data == '\n')
        {
            list.push_back(buf);
            buf.erase();
            continue;
        }
        buf += data;
    }

    list.push_back(buf);

    mListBox = new gui::ListDialog(guiMessageBox.label, list);
    windowManager->pushGuiMode((MWGui::GuiMode)GM_TES3MP_ListBox);
}

void mwmp::GuiController::showMessageBox(const BasePlayer::GUIMessageBox &guiMessageBox)
{
    MWBase::WindowManager *windowManager = MWBase::Environment::get().getWindowManager();
    windowManager->messageBox(guiMessageBox.label);
}

std::vector<std::string> splitString(const std::string &str, char delim = ';')
{
    std::istringstream ss(str);
    std::vector<std::string> result;
    std::string token;
    while (std::getline(ss, token, delim))
        result.push_back(token);
    return result;
}

void mwmp::GuiController::showCustomMessageBox(const BasePlayer::GUIMessageBox &guiMessageBox)
{
    MWBase::WindowManager* windowManager = MWBase::Environment::get().getWindowManager();
    // Message box marked as coming from the server, so that the answer is sent back to it.
    // The former call (text, buttons, false, true) reached OpenMW's overload, where "true" is the default button:
    // the player's answer was never sent
    std::vector<ESM::RefId> buttons;
    for (const std::string& button : splitString(guiMessageBox.buttons))
        buttons.push_back(ESM::RefId::stringRefId(button));
    windowManager->interactiveMessageBox(ESM::RefId::stringRefId(guiMessageBox.label), buttons, false, true);
}

void mwmp::GuiController::showInputBox(const BasePlayer::GUIMessageBox &guiMessageBox)
{
    MWBase::WindowManager *windowManager = MWBase::Environment::get().getWindowManager();

    if (mInputBox)
        windowManager->removeDialog(std::unique_ptr<MWGui::Layout>(mInputBox));
    windowManager->pushGuiMode((MWGui::GuiMode)GM_TES3MP_InputBox);
    mInputBox = nullptr;
    // Own layout (no title, sized by its content), centred once at creation. OK needs some text and Escape does
    // nothing: the server waits for the answer, read with its tags as the password hash expects it
    mInputBox = new gui::PromptDialog("tes3mp_text_input.layout");
    mInputBox->center();
    gui::PromptDialog::Options options;
    options.message = guiMessageBox.label;
    options.messageTags = true;
    options.input = true;
    options.masked = guiMessageBox.type == BasePlayer::GUIMessageBox::PasswordDialog;
    options.escape = false;
    options.allowEmpty = false;
    options.rawInput = true;
    options.note = guiMessageBox.note;
    mInputBox->open(options, [this](const std::string& text) { onInputBoxDone(text); }, nullptr);
}

void mwmp::GuiController::onInputBoxDone(std::string textInput)
{
    LocalPlayer *localPlayer = Main::get().getLocalPlayer();

    // Send input for password dialogs after it's been hashed and rehashed, for some slight
    // extra security that doesn't require the client to keep storing a salt
    if (localPlayer->guiMessageBox.type == BasePlayer::GUIMessageBox::PasswordDialog)
    {
        textInput = picosha2::hash256_hex_string(textInput);
        textInput = picosha2::hash256_hex_string(textInput + picosha2::hash256_hex_string(picosha2::hash256_hex_string((textInput))));
    }

    localPlayer->guiMessageBox.data = textInput;

    PlayerPacket *playerPacket = Main::get().getNetworking()->getPlayerPacket(ID_GUI_MESSAGEBOX);
    playerPacket->setPlayer(Main::get().getLocalPlayer());
    playerPacket->Send();

    MWBase::WindowManager *windowManager = MWBase::Environment::get().getWindowManager();
    if (mInputBox)
        windowManager->removeDialog(std::unique_ptr<MWGui::Layout>(mInputBox));
    mInputBox = nullptr;
    windowManager->popGuiMode();
}

bool mwmp::GuiController::pressedKey(int key)
{
    MWBase::WindowManager *windowManager = MWBase::Environment::get().getWindowManager();
    if (mChat == nullptr || windowManager->isConsoleMode()
        || MWBase::Environment::get().getStateManager()->getState() != MWBase::StateManager::State_Running)
        return false;
    if (key == keyChatMode)
    {
        mChat->pressedChatMode();
        return true;
    }
    else if (key == keySay && !mChat->getEditState()
        && !windowManager->isInteractiveMessageBoxActive()
        && !MyGUI::InputManager::getInstance().isModalAny())
    {
        mChat->pressedSay();
        return true;
    }
    return false;
}

void mwmp::GuiController::changeChatMode()
{
    mChat->pressedChatMode();
}

bool mwmp::GuiController::getChatEditState()
{
    return mChat != nullptr && mChat->editState;
}

bool mwmp::GuiController::injectChatKeyPress(MyGUI::KeyCode key, MyGUI::Char character)
{
    return mChat != nullptr && mChat->injectKeyPress(key, character);
}

void mwmp::GuiController::update(float dt)
{
    if (mChat != nullptr)
        mChat->update(dt);
}

void mwmp::GuiController::processCustomMessageBoxInput(int pressedButton)
{
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Pressed: %d", pressedButton);

    LocalPlayer* localPlayer = Main::get().getLocalPlayer();
    localPlayer->guiMessageBox.data = MyGUI::utility::toString(pressedButton);

    PlayerPacket* playerPacket = Main::get().getNetworking()->getPlayerPacket(ID_GUI_MESSAGEBOX);
    playerPacket->setPlayer(Main::get().getLocalPlayer());
    playerPacket->Send();
}

void mwmp::GuiController::WM_UpdateVisible(MWGui::GuiMode mode)
{
    // Called at each change of mode: one already shown would be added again to the modal windows, and left there
    // once deleted
    switch((int)mode)
    {
        case GM_TES3MP_InputBox:
        {
            if (mInputBox != 0 && !mInputBox->isVisible())
                mInputBox->setVisible(true);
            break;
        }
        case GM_TES3MP_ListBox:
        {
            if (mListBox != 0 && !mListBox->isVisible())
                mListBox->setVisible(true);
            break;
        }
        default:
            break;
    }
}

class MarkerWidget: public MyGUI::Widget
{
MYGUI_RTTI_DERIVED(MarkerWidget)

public:
    void setNormalColour(const MyGUI::Colour& colour)
    {
        mNormalColour = colour;
        setColour(colour);
    }

    void setHoverColour(const MyGUI::Colour& colour)
    {
        mHoverColour = colour;
    }

private:
    MyGUI::Colour mNormalColour;
    MyGUI::Colour mHoverColour;

    void onMouseLostFocus(MyGUI::Widget* _new)
    {
        setColour(mNormalColour);
    }

    void onMouseSetFocus(MyGUI::Widget* _old)
    {
        setColour(mHoverColour);
    }
};

ESM::CustomMarker mwmp::GuiController::createMarker(const RakNet::RakNetGUID &guid)
{
    DedicatedPlayer *player = PlayerRegistry::getPlayer(guid);
    ESM::CustomMarker mEditingMarker;
    if (!player)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Unknown player guid: %s", guid.ToString());
        return mEditingMarker;
    }

    mEditingMarker.mNote = player->npc.mName;

    const ESM::Cell *playerCell = &player->cell;

    mEditingMarker.mWorldX = player->position.pos[0];
    mEditingMarker.mWorldY = player->position.pos[1];

    if (!playerCell->isExterior())
        mEditingMarker.mCell = ESM::RefId::stringRefId(playerCell->mName);
    else
        mEditingMarker.mCell = ESM::RefId::esm3ExteriorCell(playerCell->getGridX(), playerCell->getGridY());

    return mEditingMarker;
}


void mwmp::GuiController::updatePlayersMarkers(MWGui::LocalMapBase *localMapBase)
{
    std::vector<MyGUI::Widget*>::iterator markerWidgetIterator = localMapBase->mPlayerMarkerWidgets.begin();
    for (; markerWidgetIterator != localMapBase->mPlayerMarkerWidgets.end(); ++markerWidgetIterator)
        MyGUI::Gui::getInstance().destroyWidget(*markerWidgetIterator);
    localMapBase->mPlayerMarkerWidgets.clear();

    if (!localMapBase->mActiveCell)
        return;

    ESM::RefId cellId;
    if (localMapBase->mActiveCell->isExterior())
    {
        for (const auto& mapEntry : localMapBase->mMaps)
        {
            cellId = ESM::RefId::esm3ExteriorCell(mapEntry.mCellX, mapEntry.mCellY);
            gui::PlayerMarkerCollection::RangeType markers = mPlayerMarkers.getMarkers(cellId);
            for (auto markerIterator = markers.first; markerIterator != markers.second; ++markerIterator)
            {
                const ESM::CustomMarker &marker = markerIterator->second;

                MWGui::LocalMapBase::MarkerUserData markerPos(localMapBase->mLocalMapRender);
                MyGUI::IntPoint widgetPos = localMapBase->getMarkerPosition(marker.mWorldX, marker.mWorldY, markerPos);

                MyGUI::IntCoord widgetCoord(widgetPos.left - 8, widgetPos.top - 8, 16, 16);
                MarkerWidget* markerWidget = localMapBase->mLocalMap->createWidget<MarkerWidget>("CustomMarkerButton",
                    widgetCoord, MyGUI::Align::Default);

                markerWidget->setDepth(0);
                markerWidget->setUserString("ToolTipType", "Layout");
                markerWidget->setUserString("ToolTipLayout", "TextToolTipOneLine");
                markerWidget->setUserString("Caption_TextOneLine", MyGUI::TextIterator::toTagsString(marker.mNote));
                markerWidget->setNormalColour(MyGUI::Colour(0.6f, 0.6f, 0.6f));
                markerWidget->setHoverColour(MyGUI::Colour(1.0f, 1.0f, 1.0f));
                markerWidget->setUserData(marker);
                markerWidget->setNeedMouseFocus(true);
                localMapBase->mPlayerMarkerWidgets.push_back(markerWidget);
            }
        }
    }
    else
    {
        cellId = ESM::RefId::stringRefId(localMapBase->mActiveCell->getNameId());
        gui::PlayerMarkerCollection::RangeType markers = mPlayerMarkers.getMarkers(cellId);
        for (auto markerIterator = markers.first; markerIterator != markers.second; ++markerIterator)
        {
            const ESM::CustomMarker &marker = markerIterator->second;

            MWGui::LocalMapBase::MarkerUserData markerPos(localMapBase->mLocalMapRender);
            MyGUI::IntPoint widgetPos = localMapBase->getMarkerPosition(marker.mWorldX, marker.mWorldY, markerPos);

            MyGUI::IntCoord widgetCoord(widgetPos.left - 8, widgetPos.top - 8, 16, 16);
            MarkerWidget* markerWidget = localMapBase->mLocalMap->createWidget<MarkerWidget>("CustomMarkerButton",
                widgetCoord, MyGUI::Align::Default);

            markerWidget->setDepth(0);
            markerWidget->setUserString("ToolTipType", "Layout");
            markerWidget->setUserString("ToolTipLayout", "TextToolTipOneLine");
            markerWidget->setUserString("Caption_TextOneLine", MyGUI::TextIterator::toTagsString(marker.mNote));
            markerWidget->setNormalColour(MyGUI::Colour(0.6f, 0.6f, 0.6f));
            markerWidget->setHoverColour(MyGUI::Colour(1.0f, 1.0f, 1.0f));
            markerWidget->setUserData(marker);
            markerWidget->setNeedMouseFocus(true);
            localMapBase->mPlayerMarkerWidgets.push_back(markerWidget);
        }
    }
    localMapBase->redraw();
}

size_t mwmp::GuiController::drawnPlayerMarkers(MWGui::LocalMapBase *localMapBase) const
{
    return localMapBase->mPlayerMarkerWidgets.size();
}

void mwmp::GuiController::setGlobalMapMarkerTooltip(MWGui::MapWindow *mapWindow, MyGUI::Widget *markerWidget, int x, int y)
{
    ESM::RefId cellId = ESM::RefId::esm3ExteriorCell(x, y);
    gui::PlayerMarkerCollection::RangeType markers = mPlayerMarkers.getMarkers(cellId);
    std::vector<std::string> destNotes;
    for (gui::PlayerMarkerCollection::ContainerType::const_iterator it = markers.first; it != markers.second; ++it)
        destNotes.push_back(it->second.mNote);

    if (!destNotes.empty())
    {
        MWGui::LocalMapBase::MarkerUserData data (nullptr);
        data.notes = destNotes;
        data.caption = markerWidget->getUserString("Caption_TextOneLine");

        markerWidget->setUserData(data);
        markerWidget->setUserString("ToolTipType", "MapMarker");
    }
    else
        markerWidget->setUserString("ToolTipType", "Layout");
}

void mwmp::GuiController::updateGlobalMapMarkerTooltips(MWGui::MapWindow *mapWindow)
{
    for (const auto &entry : mapWindow->mGlobalMapMarkers)
    {
        for (const auto &markerType : entry.second)
        {
            // Use the position from the MapMarkerType
            const osg::Vec2f& pos = entry.first.position;
            const int x = static_cast<int>(pos.x());
            const int y = static_cast<int>(pos.y());
            setGlobalMapMarkerTooltip(mapWindow, markerType.widget, x, y);
        }
    }
}
