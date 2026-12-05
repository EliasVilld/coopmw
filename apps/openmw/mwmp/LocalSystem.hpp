#ifndef OPENMW_LOCALSYSTEM_HPP
#define OPENMW_LOCALSYSTEM_HPP

#include <components/openmw-mp/Base/BaseSystem.hpp>
#include <RakNetTypes.h>

#include <string>

namespace mwmp
{
    class Networking;
    class LocalSystem : public BaseSystem
    {
    public:

        LocalSystem();
        virtual ~LocalSystem();

        // Hash of a password as typed, the one 0.8.1 sends in its Login/Register boxes; the server stores it salted
        static std::string hashPassword(const std::string &password);

        // Character sign-in of the next connection (BaseSystem::SignIn). Legacy clears it
        void setSignIn(const std::string &name, uint8_t intent, const std::string &password);
        // Same, with the hash of the password kept by this client (CharacterRegistry)
        void setSignInHash(const std::string &name, uint8_t intent, const std::string &hash);
        void setSignInPassword(const std::string &password); // another try on the same connection
        const std::string &getPasswordHash() const { return passwordHash; }
        void clearSignIn();
        bool hasSignInPassword() const { return !passwordHash.empty(); }
        // The answer to a challenge: the salted hash (create), or its mix with the nonce (resume)
        std::string signInProof(const std::string &salt, const std::string &nonce) const;

    private:
        Networking *getNetworking();

        std::string passwordHash; // never the password as typed

    };
}

#endif //OPENMW_LOCALSYSTEM_HPP
