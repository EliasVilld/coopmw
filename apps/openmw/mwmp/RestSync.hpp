#ifndef OPENMW_MWMP_RESTSYNC_HPP
#define OPENMW_MWMP_RESTSYNC_HPP

#include <string>

namespace MWGui
{
    class WaitDialog;
}

namespace mwmp
{
    // Time passes for everyone when every player rests or waits, if the server has it on (restTogether). A player who
    // chooses a rest is first held in the rest window, which says how many players are ready; from there they may
    // still rest alone, as without this setting: their rest has its effects but time does not pass.
    // Channel "coop.rest":
    // - to the server: "choose <hours>", those of the slider of an open window; "ready <hours>"; "roll <hour>", once
    //   the rest begins: the hour at which a creature wakes this player, or 0; "cancel [reason]"; "done [reason]", once the rest is
    //   over, with a reason if it was cut short (those of sReasons in RestSync.cpp, but "left");
    // - from the server: "on", "off"; "status <ready> <players> <fewest hours, or 0>"; "start <hours>"; "go <hours> <woken>", the
    //   hours that pass, cut short by the first creature, and whether it comes to this player; "asked <ready> <players>
    //   <name>", another player waits for this one; "notice <reason> <name>", another player no longer rests, and why.
    // Server side: files/tes3mp/core-scripts/scripts/restTogether.lua
    class RestSync
    {
    public:
        // Hooks of the rest window.
        // A rest is chosen: whether it has to wait for the other players. Chosen again, it is the same one, alone
        static bool hold(MWGui::WaitDialog& dialog, int& hours);
        // It begins; interruptAt: the hour at which a creature comes, or -1
        static void onStarted(int interruptAt);
        // The screen is black: whether the hours can go by, which ones being given to the window
        static bool canRun(MWGui::WaitDialog& dialog, float dt);
        // An hour goes by: whether time passes
        static bool onHour();
        // The window is shown, with its slider at one hour, maybe after another one that covered it
        static void onOpen(MWGui::WaitDialog& dialog);
        static void onFrame(MWGui::WaitDialog& dialog, float dt);

        // Each frame: tells the server once the window is closed
        static void update();
        // Forgets the previous server
        static void reset();

    private:
        static void onReceived(const std::string& sender, const std::string& payload);
        static void refresh(MWGui::WaitDialog& dialog);
        static void showMinimum(MWGui::WaitDialog& dialog);
        static void showHours(MWGui::WaitDialog& dialog, int hours);
        static void sendSlider(MWGui::WaitDialog& dialog);

        static const bool sRegistered;
    };
}

#endif // OPENMW_MWMP_RESTSYNC_HPP
