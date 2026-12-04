#ifndef OPENMW_PROCESSORCOOPCHANNEL_HPP
#define OPENMW_PROCESSORCOOPCHANNEL_HPP

#include "../PlayerProcessor.hpp"
#include "../../CoopChannel.hpp"

namespace mwmp
{
    // T108c (protocol 13): a coop channel message from the server scripts, handed to the channel's listeners
    class ProcessorCoopChannel final: public PlayerProcessor
    {
    public:
        ProcessorCoopChannel()
        {
            BPP_INIT(ID_COOP_CHANNEL)
        }

        void Do(PlayerPacket &packet, BasePlayer *player) override
        {
            if (isLocal())
                CoopChannel::receive(player->coopChannel);
        }
    };
}

#endif //OPENMW_PROCESSORCOOPCHANNEL_HPP
