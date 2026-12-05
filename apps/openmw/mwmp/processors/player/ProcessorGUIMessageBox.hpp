#ifndef OPENMW_PROCESSORGUIMESSAGEBOX_HPP
#define OPENMW_PROCESSORGUIMESSAGEBOX_HPP


#include "../PlayerProcessor.hpp"

namespace mwmp
{
    class ProcessorGUIMessageBox final: public PlayerProcessor
    {
    public:
        ProcessorGUIMessageBox()
        {
            BPP_INIT(ID_GUI_MESSAGEBOX)
        }

        void Do(PlayerPacket &packet, BasePlayer *player) override
        {
            if (isLocal())
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "ID_GUI_MESSAGEBOX, Type %d, MSG %s", player->guiMessageBox.type,
                                   player->guiMessageBox.label.c_str());

                switch(player->guiMessageBox.type)
                {
                    case BasePlayer::GUIMessageBox::MessageBox:
                        Main::get().getGuiController()->showMessageBox(player->guiMessageBox);
                        break;
                    case BasePlayer::GUIMessageBox::CustomMessageBox:
                        Main::get().getGuiController()->showCustomMessageBox(player->guiMessageBox);
                        break;
                    case BasePlayer::GUIMessageBox::InputDialog:
                    case BasePlayer::GUIMessageBox::PasswordDialog:
                        Main::get().getGuiController()->showInputBox(player->guiMessageBox);
                        break;
                    case BasePlayer::GUIMessageBox::ListBox:
                        Main::get().getGuiController()->showDialogList(player->guiMessageBox);
                        break;
                }
            }
        }
    };
}


#endif //OPENMW_PROCESSORGUIMESSAGEBOX_HPP
