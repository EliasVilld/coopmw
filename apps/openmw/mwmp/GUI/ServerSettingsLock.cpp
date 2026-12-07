#include "ServerSettingsLock.hpp"

#include <string>

#include <MyGUI_Widget.h>

#include "../GameSettingsSync.hpp"
#include "Localization.hpp"
#include "Widgets.hpp"

namespace
{
    const char* const LOCKED = "Tes3mpLocked";
    constexpr float LOCKED_ALPHA = 0.5f;
}

void mwmp::gui::ServerSettingsLock::update(MyGUI::Widget* widget)
{
    if (widget->getUserString("SettingCategory") != "Game")
        return;

    const bool locked = GameSettingsSync::isEnforced(std::string(widget->getUserString("SettingName")));
    if (locked == !widget->getUserString(LOCKED).empty())
        return;

    // A disabled widget takes neither the mouse nor the focus of the keyboard and the gamepad. The mouse then finds the
    // row it is in, which carries the tool tip and fades the label too
    widget->setEnabled(!locked);
    MyGUI::Widget* row = widget->getParent();
    if (locked)
    {
        widget->setUserString(LOCKED, "1");
        row->setAlpha(LOCKED_ALPHA);
        setTextToolTip(row, tr("SettingsLockedByServer"));
    }
    else
    {
        widget->clearUserString(LOCKED);
        row->setAlpha(1.f);
        for (const char* key : { "ToolTipType", "ToolTipLayout", "Caption_Text" })
            row->clearUserString(key);
    }
}

bool mwmp::gui::ServerSettingsLock::consumeChange()
{
    return GameSettingsSync::consumeChange();
}
