#include "RestSync.hpp"

#include <algorithm>
#include <map>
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

#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"

#include "../mwworld/class.hpp"

#include "CoopChannel.hpp"
#include "GUI/Localization.hpp"

namespace
{
    constexpr const char* sChannel = "coop.rest";

    constexpr float sDoubleClick = 0.5f; // seconds in which a second click isn't a choice to rest alone
    constexpr float sCheckPeriod = 0.5f;
    constexpr float sMaxBlackScreen = 5.f; // seconds without an answer of the server

    // Why a player no longer rests, and what the others are told
    const std::map<std::string, const char*> sReasons = {
        { "attacked", "RestAttacked" }, // by a creature that woke them, or an enemy that came near
        { "awake", "RestAwake" }, // they were to sleep, or a script woke them
        { "stopped", "RestStopped" }, // the same, waiting
        { "sleepsalone", "RestSleepsAlone" },
        { "waitsalone", "RestWaitsAlone" },
        { "died", "RestDied" },
        { "left", "RestLeft" }, // the game
    };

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
    int sHoursPassed = 0;

    bool sSleeping = false; // rather than waiting
    bool sAttacked = false; // the window is closed by an enemy

    bool sStartingWindow = false; // the window is being started for the group
    bool sChoosing = false; // the server knows the hours of this player's window
    int sSliderHours = 0; // those of the slider when they were last sent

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

    bool isPlayerDead()
    {
        const MWWorld::Ptr player = MWMechanics::getPlayer();
        return player.getClass().getCreatureStats(player).isDead();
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
    else if (kind == "notice")
    {
        std::string reason;
        std::string name;
        if (!(stream >> reason) || !std::getline(stream >> std::ws, name))
            return;
        const auto found = sReasons.find(reason);
        if (found != sReasons.end())
            MWBase::Environment::get().getWindowManager()->messageBox(gui::tr(found->second, { { "name", name } }));
    }
}

bool mwmp::RestSync::hold(MWGui::WaitDialog& dialog, int& hours)
{
    if (sStartingWindow || !sEnabled || !CoopChannel::isOpen())
        return false;

    if (sState == State::Ready)
    {
        if (sElapsed < sDoubleClick || sReadyCount >= sPlayerCount) // all ready: it is about to begin
            return true;
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Resting alone");
        CoopChannel::send(sChannel, sSleeping ? "cancel sleepsalone" : "cancel waitsalone");
        sChoosing = false;
        hours = sHours;
        enter(State::None);
        return false;
    }

    sHours = hours;
    sSleeping = dialog.mSleeping;
    sAttacked = false;
    enter(State::Ready);
    sendReady();

    // A key of the gamepad that set the hours isn't released by the window, and would go on changing them
    MyGUI::InputManager::getInstance().injectKeyRelease(MyGUI::KeyCode::ArrowUp);
    MyGUI::InputManager::getInstance().injectKeyRelease(MyGUI::KeyCode::ArrowDown);
    showHours(dialog, hours);
    sChoosing = true;
    return true;
}

void mwmp::RestSync::onStarted(int interruptAt)
{
    if (!sStartingWindow)
        return;
    sChoosing = false;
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
        sHoursPassed = 0;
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

bool mwmp::RestSync::onHour()
{
    if (sState != State::Running)
        return false;
    ++sHoursPassed;
    return true;
}

void mwmp::RestSync::onFrame(MWGui::WaitDialog& dialog, float dt)
{
    if (!sEnabled)
    {
        sChoosing = false;
        if (sState == State::Ready)
            enter(State::None);
    }

    // Not once a rest has begun, alone or not, nor closed the window in this very frame
    const bool isOpen = dialog.mFadeTimeRemaining <= 0 && !dialog.mTimeAdvancer.isRunning()
        && MWBase::Environment::get().getWindowManager()->containsMode(MWGui::GM_Rest);

    if (isOpen && (sState == State::None || sState == State::Ready))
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
        if (isPlayerDead())
        {
            windowManager->removeGuiMode(MWGui::GM_Rest);
            return;
        }
        const int flags = MWBase::Environment::get().getWorld()->canRest();
        const bool enemies = (flags & MWBase::World::Rest_EnemiesAreNearby) != 0;
        if (enemies || (flags & MWBase::World::Rest_PlayerIsUnderwater) != 0)
        {
            sAttacked = enemies;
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
}

void mwmp::RestSync::onOpen(MWGui::WaitDialog& dialog)
{
    if (sChoosing)
        showHours(dialog, sHours);
}

// The slider and its text at these hours
void mwmp::RestSync::showHours(MWGui::WaitDialog& dialog, int hours)
{
    const int position = std::min(hours, static_cast<int>(dialog.mHourSlider->getScrollRange())) - 1;
    dialog.mHourSlider->setScrollPosition(position);
    dialog.onHourSliderChangedPosition(dialog.mHourSlider, position);
    dialog.mHourText->setCaptionWithReplacing(std::to_string(hours) + " #{sRestMenu2}"); // until healed: maybe more
    sSliderHours = dialog.mManualHours;
}

// The hours of the slider count for everyone as soon as the window is open
void mwmp::RestSync::sendSlider(MWGui::WaitDialog& dialog)
{
    if (!sChoosing)
    {
        // Opened at the hours of the others, and not at one hour, which would become theirs
        if (sCommonHours > 0)
            showHours(dialog, sCommonHours);
        sChoosing = true;
    }
    else if (dialog.mManualHours == sSliderHours)
        return;

    sHours = sSliderHours = dialog.mManualHours;
    if (sState == State::Ready)
        sendReady();
    else
        CoopChannel::send(sChannel, "choose " + std::to_string(sHours));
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
        const bool alone = ready && sReadyCount < sPlayerCount;
        const char* label = dialog.mSleeping ? (alone ? "RestAlone" : "RestSleep") : (alone ? "WaitAlone" : "RestWait");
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
        sendSlider(dialog);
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

    const bool chosen = row->getVisible() && sCommonHours > 0;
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
    const int lowered = 3; // level with the mark
    const bool fitsRight = x + mark->getWidth() / 2 + gap + width <= row->getWidth();
    const int left = fitsRight ? x + mark->getWidth() / 2 + gap : x - mark->getWidth() / 2 - gap - width;
    text->setCoord(row->getLeft() + left, row->getTop() + lowered, width, row->getHeight());
}

void mwmp::RestSync::update()
{
    if ((sState == State::None && !sChoosing) || MWBase::Environment::get().getWindowManager()->containsMode(MWGui::GM_Rest))
        return;

    std::string message = sState == State::Running ? "done" : "cancel";
    if (sState != State::None && (sState != State::Running || sHoursPassed < sGoHours))
    {
        if (isPlayerDead())
            message += " died";
        else if (sAttacked)
            message += " attacked";
        else
            message += sSleeping ? " awake" : " stopped";
    }
    CoopChannel::send(sChannel, message);
    sChoosing = false;
    enter(State::None);
}

void mwmp::RestSync::reset()
{
    sEnabled = false;
    sChoosing = false;
    sReadyCount = sPlayerCount = sCommonHours = 0;
    enter(State::None);
}
