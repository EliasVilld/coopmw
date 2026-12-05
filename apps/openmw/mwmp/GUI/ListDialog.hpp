#ifndef OPENMW_MWMP_GUI_LISTDIALOG_HPP
#define OPENMW_MWMP_GUI_LISTDIALOG_HPP


#include "apps/openmw/mwgui/windowbase.hpp"

namespace mwmp::gui
{
    class ListDialog : public MWGui::WindowModal
    {
    public:
        ListDialog(const std::string &message, const std::vector<std::string> &list);
        void mousePressed(MyGUI::Widget *_widget);
        void onFrame(float frameDuration);
    private:
        bool mMarkedToDelete;
        MyGUI::EditBox *mMessage;
        MyGUI::ListBox *mListBox;
        MyGUI::Button *mButton;
    };
}

#endif //OPENMW_MWMP_GUI_LISTDIALOG_HPP
