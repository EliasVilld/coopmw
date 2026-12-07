#include "RestSync.hpp"

#include <sstream>

#include <MyGUI_Button.h>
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
    bool sStatusChanged = false;
    int sStartHours = 0; // 0: not yet
    int sGoHours = 0; // 0: not yet
    bool sWoken = false;

    bool sStartingWindow = false; // the window is being started for the group
    MWGui::WaitDialog* sDialog = nullptr; // whose hours are hidden

    void enter(State state)
    {
        sState = state;
        sElapsed = 0.f;
        sSinceCheck = 0.f;
    }

    void setShown(MyGUI::Widget* widget, bool shown)
    {
        widget->setVisible(shown);
        widget->setUserString("Hidden", shown ? "false" : "true"); // no place kept for it by the box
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
    {
        stream >> sReadyCount >> sPlayerCount >> sCommonHours;
        sStatusChanged = true;
    }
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
        leaveReady(dialog);
        enter(State::None);
        return false;
    }

    sHours = hours;
    sReadyCount = sPlayerCount = 0;
    sCommonHours = hours;
    enter(State::Ready);
    sendReady();
    showStatus(dialog);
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
    if (sState != State::Ready)
        return;

    sElapsed += dt;
    sSinceCheck += dt;

    if (!sEnabled)
    {
        leaveReady(dialog);
        enter(State::None);
        dialog.onOpen();
        dialog.setCanRest(dialog.mSleeping);
        return;
    }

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
        leaveReady(dialog);
        sStartingWindow = true;
        dialog.startWaiting(sStartHours);
        sStartingWindow = false;
    }
    else if (sStatusChanged)
        showStatus(dialog);
}

void mwmp::RestSync::showStatus(MWGui::WaitDialog& dialog)
{
    sStatusChanged = false;
    dialog.mUntilHealedButton->setVisible(false);
    dialog.mWaitButton->setCaption(gui::tr(dialog.mSleeping ? "RestAlone" : "WaitAlone"));
    // The hours are chosen: their slider has no use any more, nor their text, that the arrow keys still change
    setShown(dialog.mHourSlider, false);
    setShown(dialog.mHourText, false);
    sDialog = &dialog;
    dialog.mDateTimeText->setCaption(sPlayerCount == 0
            ? gui::tr("RestTogetherAsked")
            : gui::tr("RestTogetherStatus",
                { { "ready", std::to_string(sReadyCount) }, { "players", std::to_string(sPlayerCount) } }));
    dialog.mRestText->setCaption(gui::tr("RestTogetherHours", { { "hours", std::to_string(sCommonHours) } }));
    if (auto* box = dynamic_cast<Gui::Box*>(dialog.mMainWidget))
        box->notifyChildrenSizeChanged();
    dialog.center();
}

void mwmp::RestSync::leaveReady(MWGui::WaitDialog& dialog)
{
    setShown(dialog.mHourSlider, true);
    setShown(dialog.mHourText, true);
    sDialog = nullptr;
}

void mwmp::RestSync::update()
{
    if (sState == State::None || MWBase::Environment::get().getWindowManager()->containsMode(MWGui::GM_Rest))
        return;
    CoopChannel::send(sChannel, sState == State::Running ? "done" : "cancel");
    if (sDialog != nullptr)
        leaveReady(*sDialog);
    enter(State::None);
}

void mwmp::RestSync::reset()
{
    sEnabled = false;
    if (sDialog != nullptr)
        leaveReady(*sDialog);
    enter(State::None);
}
