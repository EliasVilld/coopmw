#ifndef OPENMW_MWMP_SERVERPASSWORDS_HPP
#define OPENMW_MWMP_SERVERPASSWORDS_HPP

#include <filesystem>
#include <string>

namespace mwmp
{
    // Passwords of the protected servers joined by this client, kept in server-passwords.cfg of the multiplayer
    // folder (ClientSettings::folder), protected for the user's account (SecretStore). Without SecretStore, nothing
    // is written. A server is known by the address joined and by the one it resolved to (the one of its characters).
    class ServerPasswords
    {
    public:
        // The password typed for the next connection (empty: none typed); keep: written once the server accepts it,
        // else only used until the client closes
        static void setPending(const std::string& address, const std::string& password, bool keep);
        // Typed for this address, not accepted yet; with toKeep, only if it is to be kept
        static bool isPending(const std::string& address, bool toKeep = false);
        // A sign-in accepted at this resolved address: the pending password, if any, is kept; not to be kept, one
        // written earlier for this server is forgotten
        static void accepted(const std::string& resolvedAddress);
        static bool canKeep();
        // Written on this computer (one only used until the client closes is not)
        static bool isKept(const std::string& address);
        // The password of this run or the kept one, read back; empty when none or unreadable
        static std::string find(const std::string& address);
        // Forgotten; true if one was kept
        static bool forget(const std::string& address);
        // All of them, also the one of a connection in progress; false if the file could not be erased
        static bool forgetAll();

        static std::filesystem::path path();
        // Test hook: the servers whose password is kept, never the password
        static std::string describe();
    };
}

#endif
