#ifndef OPENMW_PROCESSORPLAYERREPUTATION_HPP
#define OPENMW_PROCESSORPLAYERREPUTATION_HPP


#include "../PlayerProcessor.hpp"
#include "apps/openmw/mwmp/Main.hpp"

namespace mwmp
{
    class ProcessorPlayerReputation final: public PlayerProcessor
    {
    public:
        ProcessorPlayerReputation()
        {
            BPP_INIT(ID_PLAYER_REPUTATION)
        }

        void Do(PlayerPacket &packet, BasePlayer *player) override
        {
            if (isRequest())
            {
                static_cast<LocalPlayer *>(player)->updateReputation(true);
            }
            else if (player != nullptr)
            {
                // About any player: the server only sends the reputation of another one when it is shared
                Main::get().getLocalPlayer()->setReputation(player->npcStats.mReputation);
            }
        }
    };
}


#endif //OPENMW_PROCESSORPLAYERREPUTATION_HPP
