#ifndef OPENMW_MWMP_CHARACTERREGISTRY_HPP
#define OPENMW_MWMP_CHARACTERREGISTRY_HPP

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace mwmp
{
    // A character signed in on a server, as this client remembers it
    struct KnownCharacter
    {
        std::string address; // host:port
        std::string server;  // the server's name, as listed or as the server answers (asked at each sign-in)
        std::string account; // name signed in with
        std::string name;    // name in the world (role-play), once known
        int level = 0;
        std::string className;
        std::string cell;
        int64_t time = 0;          // last sign-in or departure, seconds since 1970
        std::string keptPassword;  // the password's hash, protected for this Windows account (SecretStore); empty: none
        std::string resolved; // host:port connected to, when address is a host name

        bool isOn(const std::string& server) const { return address == server || (!resolved.empty() && resolved == server); }
    };

    // Characters signed in on each server, newest first, kept in characters.cfg of the multiplayer folder
    // (ClientSettings::folder): the main menu's Continue and the My characters window. A password is kept only when
    // the player asks for it, and only as the hash the sign-in uses, protected for the Windows account.
    class CharacterRegistry
    {
    public:
        static std::vector<KnownCharacter> list();
        static bool last(KnownCharacter& character);
        static bool find(const std::string& address, const std::string& account, KnownCharacter& character);

        // The Character window's choice for the next sign-in on this server: the server's name, and whether the
        // password is kept (true) or dropped (false). Without it (command line), a kept password stays as it is
        static void setPending(const std::string& address, const std::string& server, bool keepPassword);
        // Chosen for this server with its password to be kept, not signed in yet
        static bool isPendingKept(const std::string& address);
        // A sign-in accepted: the character becomes the newest; passwordHash kept or dropped as asked. joined: the
        // server's address as the player gave it, kept rather than the one connected to (a host name's IP may change)
        static void signedIn(const std::string& address, const std::string& account, const std::string& passwordHash,
            const std::string& joined = "");
        // A password refused: the kept one, if any, is dropped
        static void dropPassword(const std::string& address, const std::string& account);
        // Leaving the server: name, level, class and cell of the player in the world
        static void updateFromWorld(const std::string& address, const std::string& account);
        static void forget(const std::string& address, const std::string& account);
        // What this client keeps, on disk or in memory; the connection in progress and the characters on the servers
        // stay as they are. False when something could not be erased
        static bool forgetPasswords(); // of the servers and of the characters, which stay listed
        static bool forgetAll();       // the characters too

        // The kept password's hash, read back; empty when none or unreadable
        static std::string keptPasswordHash(const KnownCharacter& character);
        static bool canKeepPasswords();

        static std::filesystem::path path();
        // Test hook: the characters as kept (whether a password is kept, never the password)
        static std::string describe();
    };
}

#endif
