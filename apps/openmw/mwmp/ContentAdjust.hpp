#ifndef OPENMW_MWMP_CONTENTADJUST_HPP
#define OPENMW_MWMP_CONTENTADJUST_HPP

#include <cstddef>
#include <string>
#include <vector>

#include <components/files/collections.hpp>
#include <components/openmw-mp/DataFilesComparison.hpp>
#include <components/openmw-mp/RequiredMods.hpp>

// "Adjust": starts the game again with the content files a server asks for, found among the installed ones.
// The player's openmw.cfg is never changed
namespace mwmp::ContentAdjust
{
    struct Blocker
    {
        enum class Kind
        {
            NotInstalled,
            OtherVersion // installed, with a checksum the server does not accept
        };
        Kind kind;
        std::string file;
        std::string link; // of the required mod naming it, empty: none
    };

    struct Plan
    {
        std::vector<std::string> content; // in load order
        std::vector<Blocker> blockers;
        DataFileHashes toVerify; // installed but not loaded: checksums still to compare with verifyNext()
        std::size_t verified = 0;
        bool possible() const { return blockers.empty(); }
        bool verifying() const { return verified < toVerify.size(); }
        const Blocker* blocker(const std::string& file) const; // nullptr: none
    };

    // A file of the adjusted list compared with the player's own list
    struct Change
    {
        enum class Kind
        {
            Kept,
            Moved,
            Added,
            Removed
        };
        Kind kind;
        std::string file;
        std::size_t place = 0;    // in the adjusted list, from 1 (0: removed)
        std::size_t ownPlace = 0; // in the player's list, from 1 (0: added)
    };

    // serverFiles is empty when only required mods are missing: the player's data files are kept.
    // Without verifyNow, the files to read wait in Plan::toVerify
    Plan plan(const DataFileHashes& serverFiles, const RequiredModList& requiredMods,
        const std::vector<std::string>& own, const DataFileHashes& ownChecksums, const Files::Collections& collections,
        bool verifyNow);

    // Reads one file of toVerify whole; false: nothing left to verify
    bool verifyNext(Plan& plan, const RequiredModList& requiredMods, const Files::Collections& collections);

    // The adjusted list in its order, then the player's files left out
    std::vector<Change> changes(const Plan& plan, const std::vector<std::string>& own);

    // What the player typed for the join that the new game goes on with
    struct SignIn
    {
        std::string serverPassword; // empty: none
        bool serverPasswordTyped = false; // else a kept one, or the one of the settings
        bool keepServerPassword = false;
        std::string character; // empty: not chosen
        bool newCharacter = false;
        std::string passwordHash; // only when it is to be kept, else the player types it again
    };

    // The sign-in and the server's name go through the environment: a command line can be read by other programs
    bool relaunch(const std::vector<std::string>& content, const std::string& address, const SignIn& signIn,
        const std::string& server, int changes);

    // At start: the sign-in given by relaunch(). The environment is cleared
    SignIn takeRelaunchSignIn();
    // Each frame: after a relaunch, tells the player once in the chat
    void update();
}

#endif
