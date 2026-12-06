#ifndef OPENMW_MWMP_SERVERPASSWORDS_HPP
#define OPENMW_MWMP_SERVERPASSWORDS_HPP

#include <filesystem>
#include <string>

namespace mwmp
{
    // Passwords of the protected servers joined by this client, kept in server-passwords.cfg of the multiplayer
    // folder (ClientSettings::folder), protected for the user's account (SecretStore). Without SecretStore, nothing
    // is kept. A server is known by the address joined and by the one it resolved to (the one of its characters).
    class ServerPasswords
    {
    public:
        // The password typed for the next connection (empty: none typed), kept only once the server accepts it
        static void setPending(const std::string& address, const std::string& password);
        // A sign-in accepted at this resolved address: the pending password, if any, is kept
        static void accepted(const std::string& resolvedAddress);
        // The kept password, read back; empty when none or unreadable
        static std::string find(const std::string& address);
        // Forgotten; true if one was kept
        static bool forget(const std::string& address);
        static void forgetAll();

        static std::filesystem::path path();
        // Test hook: the servers whose password is kept, never the password
        static std::string describe();
    };
}

#endif
