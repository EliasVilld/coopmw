#ifndef OPENMW_PLAYERLIST_HPP
#define OPENMW_PLAYERLIST_HPP

#include <components/esm3/custommarkerstate.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/openmw-mp/Base/BasePlayer.hpp>

#include "../mwmechanics/aisequence.hpp"

#include "../mwworld/manualref.hpp"

#include "DedicatedPlayer.hpp"

#include <map>
#include <RakNetTypes.h>

namespace MWMechanics
{
    class Actor;
}

namespace mwmp
{
    class PlayerList
    {
    public:

        static void update(float dt);

        static DedicatedPlayer *newPlayer(RakNet::RakNetGUID guid);

        static void deletePlayer(RakNet::RakNetGUID guid);
        static void cleanUp();
        // P115: deletes every remote player copy (world still loaded: their references are removed from it)
        static void reset();

        static DedicatedPlayer *getPlayer(RakNet::RakNetGUID guid);
        static DedicatedPlayer *getPlayer(const MWWorld::Ptr &ptr);
        static DedicatedPlayer* getPlayer(int actorId);
        static std::vector<RakNet::RakNetGUID> getPlayersInCell(const ESM::Cell& cell);

        static bool isDedicatedPlayer(const MWWorld::Ptr &ptr);
        // coop 0.52, P5: true if this record (generated NPC or disguise creature record) belongs to a remote player;
        // works before DedicatedPlayer::ptr is set (placeObject adds the object to the scene first)
        static bool isDedicatedPlayerRecord(const ESM::RefId& recordId);
        static bool isDedicatedPlayerObject(const MWWorld::Ptr& ptr);

        static void enableMarkers(const ESM::Cell& cell);

        static void clearHitAttemptActor(ESM::RefNum actor);

        // coop 0.52 : lecture seule, pour la sonde du gym (GymProbe)
        static const std::map<RakNet::RakNetGUID, DedicatedPlayer *>& getPlayers() { return playerList; }

    private:

        static std::map<RakNet::RakNetGUID, DedicatedPlayer *> playerList;
    };
}

#endif //OPENMW_PLAYERLIST_HPP
