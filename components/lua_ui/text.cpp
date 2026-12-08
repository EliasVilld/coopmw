#include "text.hpp"

#include <components/fontloader/fontloader.hpp> // tes3mp addition (coop 0.52)

#include "alignment.hpp"

namespace LuaUi
{
    LuaText::LuaText()
        : mAutoSized(true)
        , mSharp(false) // tes3mp addition (coop 0.52)
    {
    }

    void LuaText::initialize()
    {
        changeWidgetSkin("LuaText");
        setEditStatic(true);
        setVisibleHScroll(false);
        setVisibleVScroll(false);

        WidgetExtension::initialize();
    }

    void LuaText::updateProperties()
    {
        mAutoSized = propertyValue("autoSize", true);

        setCaption(propertyValue("text", std::string()));
        /* tes3mp change (coop 0.52): textSharp, a font made for the size of the text */
        const int textSize = propertyValue("textSize", 10);
        const bool sharp = propertyValue("textSharp", false);
        if (sharp || mSharp)
            setFontName(sharp ? Gui::FontLoader::getSharpFont(textSize) : "DefaultFont");
        mSharp = sharp;
        setFontHeight(textSize);
        /* End of tes3mp change */
        setTextColour(propertyValue("textColor", MyGUI::Colour(0, 0, 0, 1)));
        setEditMultiLine(propertyValue("multiline", false));
        setEditWordWrap(propertyValue("wordWrap", false));

        Alignment horizontal(propertyValue("textAlignH", Alignment::Start));
        Alignment vertical(propertyValue("textAlignV", Alignment::Start));
        setTextAlign(alignmentToMyGui(horizontal, vertical));

        setTextShadow(propertyValue("textShadow", false));
        setTextShadowColour(propertyValue("textShadowColor", MyGUI::Colour(0, 0, 0, 1)));

        WidgetExtension::updateProperties();
    }

    void LuaText::setCaption(const MyGUI::UString& caption)
    {
        MyGUI::TextBox::setCaption(caption);
        if (mAutoSized)
            updateCoord();
    }

    const std::vector<std::string_view>& LuaText::allUsedProperties() const
    {
        static std::vector<std::string_view> usedProps = std::invoke([this] {
            std::vector<std::string_view> props = { "text", "textSize", "textColor", "wordWrap", "textAlignH",
                "textAlignV", "multiline", "readOnly", "autoSize", "textShadow", "textShadowColor",
                "textSharp" }; // tes3mp change (coop 0.52)
            auto baseProps = WidgetExtension::allUsedProperties();
            props.insert(props.end(), baseProps.begin(), baseProps.end());
            return props;
        });
        return usedProps;
    }

    MyGUI::IntSize LuaText::calculateSize() const
    {
        if (mAutoSized)
            return getTextSize();
        else
            return WidgetExtension::calculateSize();
    }

    MyGUI::IntCoord LuaText::getTextRegion() const
    {
        const MyGUI::IntPoint offset = WidgetExtension::getContentOffset();
        const MyGUI::IntSize size = WidgetExtension::getContentSize();
        return MyGUI::IntCoord(offset, size);
    }

    MyGUI::IntSize LuaText::getViewSize() const
    {
        return WidgetExtension::getContentSize();
    }
}
