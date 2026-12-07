#include "RestSync.hpp"

#include <algorithm>
#include <sstream>

#include <MyGUI_Button.h>
#include <MyGUI_InputManager.h>
#include <MyGUI_ScrollBar.h>
#include <MyGUI_TextBox.h>

#include <components/openmw-mp/TimedLog.hpp>
#include <components/widgets/box.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"

#include "../mwgui/mode.hpp"
#include "../mwgui/waitdialog.hpp"

#include "CoopChannel.hpp"
#include "GUI/Localization.hpp"

namespace
{
    constexpr const char* sChannel = "coop.rest";

    constexpr float sDoubleClick = 0.5f; // seconds in which a second click isn't a choice to rest alone
    constexpr float sCheckPeriod = 0.5f;
    constexpr float sMaxBlackScreen = 5.f; // seconds without an answer of the server

    enum class State
    {
        None,
        Ready, // held in the rest window
        Starting, // black screen, until the server gives the hours
        Running, // the hours go by
    };

    bool sEnabled = false;
    State sState = State::None;
    int sHours = 0; // chosen by this player
    float sElapsed = 0.f; // in this state
    float sSinceCheck = 0.f;

    // Given by the server
    int sReadyCount = 0;
    int sPlayerCount = 0;
    int sCommonHours = 0;
    int sStartHours = 0; // 0: not yet
    int sGoHours = 0; // 0: not yet
    bool sWoken = false;

    bool sStartingWindow = false; // the window is being started for the group
    int sSliderHours = 0; // those of the slider when the rest was chosen

    const MyGUI::Colour sAllReadyColour(0.4f, 0.85f, 0.4f);

    void enter(State state)
    {
        sState = state;
        sElapsed = 0.f;
        sSinceCheck = 0.f;
    }

    // Whether it changes
    bool setShown(MyGUI::Widget* widget, bool shown)
    {
        if (widget == nullptr || widget->getVisible() == shown)
            return false;
        widget->setVisible(shown);
        widget->setUserString("Hidden", shown ? "false" : "true"); // no place kept for it by the box
        return true;
    }

    bool setCaption(MyGUI::TextBox* widget, const std::string& caption)
    {
        if (widget->getCaption().asUTF8() == caption)
            return false;
        widget->setCaption(caption);
        return true;
    }

    void sendReady()
    {
        sStartHours = 0;
        sGoHours = 0;
        mwmp::CoopChannel::send(sChannel, "ready " + std::to_string(sHours));
    }
}

const bool mwmp::RestSync::sRegistered = [] {
    CoopChannel::addListener(sChannel, onReceived);
    return true;
}();

void mwmp::RestSync::onReceived(const std::string& sender, const std::string& payload)
{
    if (!sender.empty()) // only the server decides
        return;

    std::istringstream stream(payload);
    std::string kind;
    stream >> kind;

    if (kind == "on")
        sEnabled = true;
    else if (kind == "off")
        sEnabled = false;
    else if (kind == "status")
        stream >> sReadyCount >> sPlayerCount >> sCommonHours;
    else if (kind == "start")
    {
        int hours = 0;
        if (sState == State::Ready && stream >> hours && hours > 0)
            sStartHours = hours;
    }
    else if (kind == "go")
    {
        int hours = 0;
        int woken = 0;
        if (!(stream >> hours >> woken) || hours <= 0)
            return;
        if (sState == State::Starting)
        {
            sGoHours = hours;
            sWoken = woken != 0;
        }
        else if (sState == State::Ready) // too late for this one
            sendReady();
    }
    else if (kind == "asked")
    {
        std::string ready;
        std::string players;
        std::string name;
        if (stream >> ready >> players && std::getline(stream >> std::ws, name))
            MWBase::Environment::get().getWindowManager()->messageBox(
                gui::tr("RestAsked", { { "name", name }, { "ready", ready }, { "players", players } }));
    }
    else if (kind == "woken")
    {
        std::string name;
        if (std::getline(stream >> std::ws, name))
            MWBase::Environment::get().getWindowManager()->messageBox(gui::tr("RestWoken", { { "name", name } }));
    }
}

bool mwmp::RestSync::hold(MWGui::WaitDialog& dialog, int& hours)
{
    if (sStartingWindow || !sEnabled || !CoopChannel::isOpen())
        return false;

    if (sState == State::Ready)
    {
        if (sElapsed < sDoubleClick)
            return true;
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Resting alone");
        CoopChannel::send(sChannel, "cancel");
        hours = sHours;
        enter(State::None);
        return false;
    }

    sHours = hours;
    enter(State::Ready);
    sendReady();

    // A key of the gamepad that set the hours isn't released by the window, and would go on changing them
    MyGUI::InputManager::getInstance().injectKeyRelease(MyGUI::KeyCode::ArrowUp);
    MyGUI::InputManager::getInstance().injectKeyRelease(MyGUI::KeyCode::ArrowDown);
    const int position = std::min(hours, static_cast<int>(dialog.mHourSlider->getScrollRange())) - 1;
    dialog.mHourSlider->setScrollPosition(position);
    dialog.onHourSliderChangedPosition(dialog.mHourSlider, position);
    dialog.mHourText->setCaptionWithReplacing(std::to_string(hours) + " #{sRestMenu2}"); // until healed: maybe more
    sSliderHours = dialog.mManualHours;
    return true;
}

void mwmp::RestSync::onStarted(int interruptAt)
{
    if (!sStartingWindow)
        return;
    enter(State::Starting);
    CoopChannel::send(sChannel, "roll " + std::to_string(interruptAt > 0 ? interruptAt : 0));
}

bool mwmp::RestSync::canRun(MWGui::WaitDialog& dialog, float dt)
{
    if (sState != State::Starting)
        return true;

    if (sGoHours > 0)
    {
        dialog.mHours = sGoHours;
        dialog.mInterruptAt = sWoken ? sGoHours : -1;
        dialog.mProgressBar.setProgress(0, sGoHours);
        enter(State::Running);
        return true;
    }

    sElapsed += dt;
    if (sElapsed < sMaxBlackScreen)
        return false;

    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "No answer of the server about the rest of the group: resting alone");
    CoopChannel::send(sChannel, "cancel");
    enter(State::None);
    return true;
}

bool mwmp::RestSync::isTogether()
{
    return sState == State::Running;
}

void mwmp::RestSync::onFrame(MWGui::WaitDialog& dialog, float dt)
{
    if (sState == State::Ready && !sEnabled)
        enter(State::None);

    if (sState == State::None || sState == State::Ready)
        refresh(dialog);

    if (sState != State::Ready)
        return;

    sElapsed += dt;
    sSinceCheck += dt;

    // What prevents a rest from being chosen also ends the wait for the others
    if (sSinceCheck >= sCheckPeriod || sStartHours > 0)
    {
        sSinceCheck = 0.f;
        MWBase::WindowManager* windowManager = MWBase::Environment::get().getWindowManager();
        const int flags = MWBase::Environment::get().getWorld()->canRest();
        const bool enemies = (flags & MWBase::World::Rest_EnemiesAreNearby) != 0;
        if (enemies || (flags & MWBase::World::Rest_PlayerIsUnderwater) != 0)
        {
            windowManager->messageBox(enemies ? "#{sNotifyMessage2}" : "#{sNotifyMessage1}");
            windowManager->removeGuiMode(MWGui::GM_Rest);
            return;
        }
    }

    if (sStartHours > 0)
    {
        sStartingWindow = true;
        dialog.startWaiting(sStartHours);
        sStartingWindow = false;
    }
    else if (dialog.mManualHours != sSliderHours) // the slider still changes the hours
    {
        sHours = sSliderHours = dialog.mManualHours;
        sendReady();
    }
}

// The window as single player has it, with the players who rest and short names for the buttons
void mwmp::RestSync::refresh(MWGui::WaitDialog& dialog)
{
    // Both are missing from the layout of a mod made for OpenMW
    auto* playersText = dynamic_cast<MyGUI::TextBox*>(dialog.mMainWidget->findWidget(dialog.mPrefix + "CoopPlayersText"));
    MyGUI::Widget* minimumRow = dialog.mMainWidget->findWidget(dialog.mPrefix + "CoopMinimumRow");

    const bool shown = sEnabled && sPlayerCount > 1;
    bool changed = setShown(minimumRow, shown);

    if (setShown(playersText, shown))
    {
        changed = true;
        if (!shown)
            dialog.setCanRest(dialog.mSleeping); // its own names for the buttons
    }

    if (shown)
    {
        if (playersText != nullptr)
        {
            if (setCaption(playersText,
                    gui::tr("RestPlayers",
                        { { "ready", std::to_string(sReadyCount) }, { "players", std::to_string(sPlayerCount) } })))
            {
                changed = true;
                playersText->setTextColour(
                    sReadyCount >= sPlayerCount ? sAllReadyColour : dialog.mRestText->getTextColour());
            }
        }

        const bool ready = sState == State::Ready;
        const char* label = dialog.mSleeping ? (ready ? "RestAlone" : "RestSleep") : (ready ? "WaitAlone" : "RestWait");
        if (setCaption(dialog.mWaitButton, gui::tr(label)))
            changed = true;
        if (ready && dialog.mUntilHealedButton->getVisible())
        {
            dialog.mUntilHealedButton->setVisible(false);
            changed = true;
        }
    }

    if (changed)
    {
        if (auto* box = dynamic_cast<Gui::Box*>(dialog.mMainWidget))
            box->notifyChildrenSizeChanged();
        dialog.center();
    }

    if (shown)
        showMinimum(dialog);
}

// The mark above the slider, at the fewest hours chosen
void mwmp::RestSync::showMinimum(MWGui::WaitDialog& dialog)
{
    MyGUI::Widget* row = dialog.mMainWidget->findWidget(dialog.mPrefix + "CoopMinimumRow");
    MyGUI::Widget* mark = dialog.mMainWidget->findWidget(dialog.mPrefix + "CoopMinimumMark");
    auto* text = dynamic_cast<MyGUI::TextBox*>(dialog.mMainWidget->findWidget(dialog.mPrefix + "CoopMinimumText"));
    if (row == nullptr || mark == nullptr || text == nullptr)
        return;

    const bool chosen = sCommonHours > 0;
    mark->setVisible(chosen);
    text->setVisible(chosen);
    if (!chosen)
        return;

    // The middle of the slider's tracker when it is at these hours
    const MyGUI::ScrollBar* slider = dialog.mHourSlider;
    const int steps = std::max(static_cast<int>(slider->getScrollRange()) - 1, 1);
    const int step = std::clamp(sCommonHours - 1, 0, steps);
    const int line = slider->getLineSize();
    const int tracker = slider->getTrackSize();
    const int x = (slider->getWidth() - line) / 2 + tracker / 2 + (line - tracker) * step / steps;

    mark->setPosition(x - mark->getWidth() / 2, row->getHeight() - mark->getHeight());

    setCaption(text, gui::tr("RestMinimum", { { "hours", std::to_string(sCommonHours) } }));
    const int width = text->getTextSize().width;
    const int gap = 2;
    const bool fitsRight = x + mark->getWidth() / 2 + gap + width <= row->getWidth();
    text->setCoord(fitsRight ? x + mark->getWidth() / 2 + gap : x - mark->getWidth() / 2 - gap - width, 0, width,
        row->getHeight());
}

void mwmp::RestSync::update()
{
    if (sState == State::None || MWBase::Environment::get().getWindowManager()->containsMode(MWGui::GM_Rest))
        return;
    CoopChannel::send(sChannel, sState == State::Running ? "done" : "cancel");
    enter(State::None);
}

void mwmp::RestSync::reset()
{
    sEnabled = false;
    sReadyCount = sPlayerCount = sCommonHours = 0;
    enter(State::None);
}
