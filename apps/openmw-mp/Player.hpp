#ifndef OPENMW_PLAYER_HPP
#define OPENMW_PLAYER_HPP

#include <map>
#include <string>
#include <chrono>
#include <RakNetTypes.h>

#include <components/esm3/npcstats.hpp>
#include <components/esm3/cellid.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/esm3/loadcell.hpp>

#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Base/BasePlayer.hpp>
#include <components/openmw-mp/Packets/Player/PlayerPacket.hpp>
#include "Cell.hpp"
#include "CellController.hpp"

using TPlayers = std::map<RakNet::RakNetGUID, Player*>;
using TSlots = std::map<unsigned short, Player*>;

class Players
{
public:
    static void newPlayer(RakNet::RakNetGUID guid);
    static void deletePlayer(RakNet::RakNetGUID guid);
    static Player *getPlayer(RakNet::RakNetGUID guid);
    static Player *getPlayer(unsigned short id);
    static TPlayers *getPlayers();
    static unsigned short getLastPlayerId();
    static bool doesPlayerExist(RakNet::RakNetGUID guid);

private:
    static TPlayers players;
    static TSlots slots;
};

class Player : public mwmp::BasePlayer
{
    friend class Cell;
    unsigned short id;
public:

    enum
    {
        NOTLOADED=0,
        LOADED,
        POSTLOADED,
        KICKED
    };
    Player(RakNet::RakNetGUID guid);

    unsigned short getId();
    void setId(unsigned short id);

    bool isHandshaked();
    int getHandshakeAttempts();
    void incrementHandshakeAttempts();
    void setHandshake();

    // Character sign-in before the world loads (handshake with an intent other than legacy)
    struct SignInState
    {
        std::string name; // from the handshake, imposed afterwards
        uint8_t intent = 0;
        bool pending = false; // handshake received, sign-in not accepted yet
        bool challenged = false; // a challenge was sent and its proof is awaited
        bool accepted = false;
        std::string salt;
        std::string nonce;
        std::string proof;
    } signIn;
    // Name of the character shown in game, approved by the server scripts (empty: not set yet). The account is
    // signIn.name; a base info with another name is kept to this one until the scripts accept it
    std::string characterName;
    // Language of the player's Morrowind.esm (ISO 639-1 code), empty if it isn't an official one
    std::string gameLanguage;

    void setLoadState(int state);
    int getLoadState();

    virtual ~Player();

    CellController::TContainer *getCells();
    // To the players who have a cell of this one loaded; withAllies: and to the allies, wherever they are
    void sendToLoaded(mwmp::PlayerPacket *myPacket, bool withAllies = false);

    void forEachLoaded(std::function<void(Player *pl, Player *other)> func);

private:
    CellController::TContainer cells;
    int loadState;
    int handshakeCounter;

};

#endif //OPENMW_PLAYER_HPP
