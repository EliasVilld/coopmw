#ifndef OPENMW_BASESYSTEM_HPP
#define OPENMW_BASESYSTEM_HPP

#include <cstdint>
#include <string>

#include <RakNetTypes.h>

namespace mwmp
{
    class BaseSystem
    {
    public:

        BaseSystem(RakNet::RakNetGUID guid) : guid(guid)
        {

        }

        BaseSystem()
        {

        }

        // What the player asks for in the handshake. Legacy: the name is typed in character generation and the
        // server scripts ask for the password once the world is loaded (Login/Register boxes)
        enum ConnectIntent : uint8_t
        {
            IntentLegacy = 0,
            IntentCreate = 1, // new character with this name
            IntentResume = 2 // existing character with this name
        };

        // Character sign-in before the world loads (intent other than legacy). The password never travels: the
        // client hashes it, then salts it with the account salt the server gives, then mixes the result with a
        // nonce of this connection (resume) or sends the salted hash to store (create)
        struct SignIn
        {
            enum Status : uint8_t
            {
                Challenge = 0, // server -> client: salt and nonce; a message when the previous proof was wrong
                Proof = 1, // client -> server
                Accepted = 2 // server -> client: the handshake is complete
            };

            uint8_t status = Challenge;
            std::string salt;
            std::string nonce;
            std::string message;
            std::string proof;
        };

        RakNet::RakNetGUID guid;
        std::string playerName;
        std::string serverPassword;
        uint8_t connectIntent = IntentLegacy;
        SignIn signIn;

    };
}

#endif //OPENMW_BASESYSTEM_HPP
