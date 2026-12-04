#ifndef OPENMW_PROCESSORPLAYERCHARCLASS_HPP
#define OPENMW_PROCESSORPLAYERCHARCLASS_HPP


#include "../PlayerProcessor.hpp"

namespace mwmp
{
    class ProcessorPlayerCharClass final: public PlayerProcessor
    {
    public:
        ProcessorPlayerCharClass()
        {
            BPP_INIT(ID_PLAYER_CHARCLASS)
        }

        void Do(PlayerPacket &packet, BasePlayer *player) override
        {
            if (isLocal())
            {
                if (isRequest())
                    static_cast<LocalPlayer *>(player)->sendClass();
                else
                    static_cast<LocalPlayer *>(player)->setClass();
            }
            // coop 0.52 (P179): the class of another player, relayed by the server
            else if (player != nullptr)
                static_cast<DedicatedPlayer *>(player)->setClass();
        }
    };
}


#endif //OPENMW_PROCESSORPLAYERCHARCLASS_HPP
