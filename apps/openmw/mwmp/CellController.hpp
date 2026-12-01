#ifndef OPENMW_CELLCONTROLLER_HPP
#define OPENMW_CELLCONTROLLER_HPP

#include "Cell.hpp"
#include "ActorList.hpp"
#include "LocalActor.hpp"
#include "DedicatedActor.hpp"
#include "../mwworld/cellstore.hpp"

namespace mwmp
{
    class CellController
    {
    public:

        CellController();
        virtual ~CellController();

        void updateLocal(bool forceUpdate);
        void updateDedicated(float dt);
        // P76: re-apply the movement received from the authority after the AI ran on the copies
        void applyDedicatedMovement();

        void initializeCell(const ESM::Cell& cell);
        // coop 0.52 : autorite annoncee par le serveur pour une cellule pas encore chargee, appliquee au chargement
        void setPendingAuthority(const ESM::Cell& cell, const RakNet::RakNetGUID& guid);
        void clearPendingAuthority(const ESM::Cell& cell);
        void uninitializeCell(const ESM::Cell& cell);
        void uninitializeCells();

        void readPositions(mwmp::ActorList& actorList);
        void readAnimFlags(mwmp::ActorList& actorList);
        void readAnimPlay(mwmp::ActorList& actorList);
        void readStatsDynamic(mwmp::ActorList& actorList);
        void readDeath(mwmp::ActorList& actorList);
        void readEquipment(mwmp::ActorList& actorList);
        void readSpeech(mwmp::ActorList& actorList);
        void readSpellsActive(mwmp::ActorList& actorList);
        void readAi(mwmp::ActorList& actorList);
        void readAttack(mwmp::ActorList& actorList);
        void readCast(mwmp::ActorList& actorList);
        void readCellChange(mwmp::ActorList& actorList);

        bool hasQueuedDeathState(MWWorld::Ptr ptr);
        unsigned int getQueuedDeathState(MWWorld::Ptr ptr);
        void clearQueuedDeathState(MWWorld::Ptr ptr);
        void setQueuedDeathState(MWWorld::Ptr ptr, unsigned int deathState);

        void setLocalActorRecord(std::string actorIndex, std::string cellIndex);
        void removeLocalActorRecord(std::string actorIndex);
        
        bool isLocalActor(MWWorld::Ptr ptr);
        bool isLocalActor(int refNum, int mpNum);
        virtual LocalActor *getLocalActor(MWWorld::Ptr ptr);
        virtual LocalActor *getLocalActor(int refNum, int mpNum);

        void setDedicatedActorRecord(std::string actorIndex, std::string cellIndex);
        void removeDedicatedActorRecord(std::string actorIndex);
        
        bool isDedicatedActor(MWWorld::Ptr ptr);
        bool isDedicatedActor(int refNum, int mpNum);
        virtual DedicatedActor *getDedicatedActor(MWWorld::Ptr ptr);
        virtual DedicatedActor *getDedicatedActor(int refNum, int mpNum);

        std::string generateMapIndex(int refNumindex, int mpNum);
        std::string generateMapIndex(MWWorld::Ptr ptr);
        std::string generateMapIndex(mwmp::BaseActor baseActor);

        bool hasLocalAuthority(const ESM::Cell& cell);
        bool isInitializedCell(const std::string& cellDescription);
        bool isInitializedCell(const ESM::Cell& cell);
        bool isActiveWorldCell(const ESM::Cell& cell);
        virtual Cell *getCell(const ESM::Cell& cell);

        virtual MWWorld::CellStore *getCellStore(const ESM::Cell& cell);

        bool isSameCell(const ESM::Cell& cell, const ESM::Cell& otherCell);

        int getCellSize() const;

        // P115: every cell, actor and pending table of the previous server forgotten (back to the server browser)
        void reset();
        static size_t getInitializedCellCount() { return cellsInitialized.size(); }

    private:
        static std::map<std::string, mwmp::Cell *> cellsInitialized;
        static std::map<std::string, std::string> localActorsToCells;
        static std::map<std::string, std::string> dedicatedActorsToCells;
        static std::map<std::string, unsigned int> queuedDeathStates;
        static std::map<std::string, RakNet::RakNetGUID> pendingAuthorities;
    };
}

#endif //OPENMW_CELLCONTROLLER_HPP
