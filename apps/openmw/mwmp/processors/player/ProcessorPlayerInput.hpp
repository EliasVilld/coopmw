#ifndef OPENMW_PROCESSORPLAYERINPUT_HPP
#define OPENMW_PROCESSORPLAYERINPUT_HPP

#include "apps/openmw/mwmp/Main.hpp"
#include "../PlayerProcessor.hpp"

namespace mwmp
{
    class ProcessorPlayerInput final: public PlayerProcessor
    {
    public:
        ProcessorPlayerInput()
        {
            BPP_INIT(ID_PLAYER_INPUT)
        }

        void Do(PlayerPacket &packet, BasePlayer *player) override
        {
        }
    };
}


#endif //OPENMW_PROCESSORPLAYERINPUT_HPP
