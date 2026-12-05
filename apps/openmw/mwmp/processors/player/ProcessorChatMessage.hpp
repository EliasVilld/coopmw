#ifndef OPENMW_PROCESSORCHATMESSAGE_HPP
#define OPENMW_PROCESSORCHATMESSAGE_HPP


#include "../PlayerProcessor.hpp"
#include "apps/openmw/mwmp/Main.hpp"
#include "apps/openmw/mwmp/GuiController.hpp"

namespace mwmp
{
    class ProcessorChatMessage final: public PlayerProcessor
    {
    public:
        ProcessorChatMessage()
        {
            BPP_INIT(ID_CHAT_MESSAGE)
        }

        void Do(PlayerPacket &packet, BasePlayer *player) override
        {
            if (player != nullptr)
                Main::get().getGuiController()->printChatMessage(player->chatMessage);
        }
    };
}

#endif //OPENMW_PROCESSORCHATMESSAGE_HPP
