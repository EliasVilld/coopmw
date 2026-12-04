#ifndef OPENMW_PROCESSORCOOPCHANNEL_HPP
#define OPENMW_PROCESSORCOOPCHANNEL_HPP

#include "../PlayerProcessor.hpp"

namespace mwmp
{
    // T108c (protocol 13): a coop channel message from a client, given to the server scripts (OnCoopChannel)
    class ProcessorCoopChannel : public PlayerProcessor
    {
    public:
        ProcessorCoopChannel()
        {
            BPP_INIT(ID_COOP_CHANNEL)
        }

        void Do(PlayerPacket &packet, Player &player) override
        {
            DEBUG_PRINTF(strPacketID.c_str());

            Script::Call<Script::CallbackIdentity("OnCoopChannel")>(player.getId(), player.coopChannel.channel.c_str(),
                player.coopChannel.payload.c_str());
        }
    };
}

#endif //OPENMW_PROCESSORCOOPCHANNEL_HPP
