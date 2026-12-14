#include "Widgets.hpp"

#include "Localization.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>

#include <MyGUI_Button.h>
#include <MyGUI_FactoryManager.h>
#include <MyGUI_FontManager.h>
#include <MyGUI_Gui.h>
#include <MyGUI_ImageBox.h>
#include <MyGUI_InputManager.h>
#include <MyGUI_LanguageManager.h>
#include <MyGUI_StringUtility.h>
#include <MyGUI_TextIterator.h>

namespace mwmp::gui
{
    void registerWidgets()
    {
        MyGUI::FactoryManager& factory = MyGUI::FactoryManager::getInstance();
        factory.registerFactory<Tes3mpCheckBox>("Widget");
        factory.registerFactory<Tes3mpSortHeader>("Widget");
        factory.registerFactory<Tes3mpRowList>("Widget");
        factory.registerFactory<Tes3mpGlowButton>("Widget");
    }

    namespace
    {
        // Font colours of the game (GMST FontColor_color_<name>), as OpenMW's skins use them
        MyGUI::Colour fontColour(const std::string& name)
        {
            return MyGUI::Colour::parse(MyGUI::LanguageManager::getInstance().replaceTags("#{fontcolour=" + name + "}"));
        }

        std::string lowerCase(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        }

        void setToolTip(MyGUI::Widget* widget, const std::string& text)
        {
            // OpenMW's text tool tip (MWGui::ToolTips), as text: no MyGUI tags
            widget->setUserString("ToolTipType", "Layout");
            widget->setUserString("ToolTipLayout", "TextToolTip");
            widget->setUserString("Caption_Text", MyGUI::TextIterator::toTagsString(text).asUTF8());
        }

        const int ICON_SIZE = 16;
        const int COLUMN_GAP = 6;
        const int ROW_PADDING = 4; // row height = font height + this, at least the layout's
        const int ROW_MARGIN = 4; // before the first column
        const char* ROW_INDEX = "Tes3mpRow";
        const char* CELL_COLUMN = "Tes3mpColumn";
    }

    bool setFittedCaption(MyGUI::TextBox* box, const std::string& wholeText, int width)
    {
        // one line, as text: a name given by a server has neither line breaks nor MyGUI tags
        std::string text = wholeText;
        std::replace_if(text.begin(), text.end(), [](char c) { return c == '\n' || c == '\r' || c == '\t'; }, ' ');
        const auto setCaption = [box](const std::string& shown) { box->setCaption(MyGUI::TextIterator::toTagsString(shown)); };
        setCaption(text);
        if (width <= 0 || box->getTextSize().width <= width)
            return false;
        // Code point boundaries of the UTF-8 text, then the longest start that fits with "..."
        std::vector<size_t> ends;
        for (size_t i = 1; i <= text.size(); ++i)
            if (i == text.size() || (static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
                ends.push_back(i);
        size_t low = 0, high = ends.size();
        while (low < high)
        {
            const size_t middle = (low + high + 1) / 2;
            setCaption(text.substr(0, ends[middle - 1]) + "...");
            if (box->getTextSize().width <= width)
                low = middle;
            else
                high = middle - 1;
        }
        std::string kept = low ? text.substr(0, ends[low - 1]) : std::string();
        while (!kept.empty() && kept.back() == ' ')
            kept.pop_back();
        setCaption(kept + "...");
        return true;
    }

    void setTextToolTip(MyGUI::Widget* widget, const std::string& text)
    {
        if (text.empty())
        {
            widget->clearUserStrings();
            return;
        }
        setToolTip(widget, text);
    }

    std::string localDateTime(long long time)
    {
        if (time <= 0)
            return std::string();
        const std::time_t value = static_cast<std::time_t>(time);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &value);
#else
        localtime_r(&value, &local);
#endif
        char text[32];
        std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", &local);
        return text;
    }

    int defaultFontHeight()
    {
        MyGUI::IFont* font = MyGUI::FontManager::getInstance().getByName(MyGUI::FontManager::getInstance().getDefaultFont());
        return font != nullptr ? font->getDefaultHeight() : 16;
    }

    int alignButtonsRight(int right, int bottom, const std::vector<MyGUI::Widget*>& buttons)
    {
        int left = right + BUTTON_SPACING;
        for (MyGUI::Widget* button : buttons)
        {
            if (button == nullptr || !button->getVisible())
                continue;
            left -= BUTTON_SPACING + button->getWidth();
            button->setPosition(left, bottom - button->getHeight());
        }
        return left;
    }

    int alignButtonsLeft(int left, int bottom, const std::vector<MyGUI::Widget*>& buttons)
    {
        int right = left - BUTTON_SPACING;
        for (MyGUI::Widget* button : buttons)
        {
            if (button == nullptr || !button->getVisible())
                continue;
            button->setPosition(right + BUTTON_SPACING, bottom - button->getHeight());
            right = button->getRight();
        }
        return right;
    }

    // ---------------------------------------------------------------- Tes3mpGlowButton

    void Tes3mpGlowButton::initialiseOverride()
    {
        Base::initialiseOverride();
        build();
    }

    void Tes3mpGlowButton::setPropertyOverride(std::string_view key, std::string_view value)
    {
        if (key == "CaptionFont")
            mFont = value;
        else if (key == "ColourNormal")
            mNormal = MyGUI::Colour::parse(value);
        else if (key == "ColourOver")
            mOver = MyGUI::Colour::parse(value);
        else if (key == "ColourPressed")
            mPressed = MyGUI::Colour::parse(value);
        else if (key == "ColourDisabled")
            mDisabled = MyGUI::Colour::parse(value);
        else if (key == "GlowColour")
            mGlowColour = MyGUI::Colour::parse(value);
        else if (key == "GlowAlpha")
            mGlowAlpha = std::clamp(MyGUI::utility::parseValue<float>(value), 0.f, 1.f);
        else if (key == "GlowSize")
            mGlowSize = std::clamp(MyGUI::utility::parseValue<float>(value), 0.f, 0.25f);
        else if (key == "ShadowSize")
            mShadowSize = std::clamp(MyGUI::utility::parseValue<float>(value), 0.f, 0.25f);
        else if (key == "ShadowAlpha")
            mShadowAlpha = std::clamp(MyGUI::utility::parseValue<float>(value), 0.f, 1.f);
        else if (key == "ShadowBlur")
            mShadowBlur = std::clamp(MyGUI::utility::parseValue<float>(value), 0.f, 0.25f);
        else if (key == "FontScale")
            mFontScale = std::clamp(MyGUI::utility::parseValue<float>(value), 0.5f, 4.f);
        else if (key == "LineSpacing")
            mLineSpacing = std::clamp(MyGUI::utility::parseValue<float>(value), 1.f, 3.f);
        else
        {
            Base::setPropertyOverride(key, value);
            return;
        }
        build();
    }

    void Tes3mpGlowButton::build()
    {
        for (MyGUI::TextBox* copy : mGlow)
            MyGUI::Gui::getInstance().destroyWidget(copy);
        mGlow.clear();
        if (mText != nullptr)
            MyGUI::Gui::getInstance().destroyWidget(mText);

        // the shadow first (a disc of copies fading outwards, so that where they all overlap the shadow has its alpha),
        // then every point within the glow's radius but the centre
        struct Copy
        {
            MyGUI::IntPoint offset;
            MyGUI::Colour colour;
            float alpha;
        };
        std::vector<Copy> copies;
        const int shadow = mShadowSize > 0.f ? std::max(1, pixels(mShadowSize)) : 0;
        if (shadow > 0)
        {
            const int blur = pixels(mShadowBlur);
            std::vector<std::pair<MyGUI::IntPoint, float>> disc; // offset, weight (1 at the centre, less outwards)
            float total = 0.f;
            for (int dy = -blur; dy <= blur; ++dy)
                for (int dx = -blur; dx <= blur; ++dx)
                    if (dx * dx + dy * dy <= blur * blur + blur)
                    {
                        const float weight = 1.f - std::sqrt(static_cast<float>(dx * dx + dy * dy)) / (blur + 1);
                        disc.emplace_back(MyGUI::IntPoint(shadow + dx, shadow + dy), weight);
                        total += weight;
                    }
            const float clear = 1.f - std::min(mShadowAlpha, 0.99f);
            for (const auto& [offset, weight] : disc)
                copies.push_back({ offset, MyGUI::Colour::Black, 1.f - std::pow(clear, weight / total) });
        }
        const int radius = pixels(mGlowSize);
        for (int dy = -radius; dy <= radius; ++dy)
            for (int dx = -radius; dx <= radius; ++dx)
                if ((dx != 0 || dy != 0) && dx * dx + dy * dy <= radius * radius + radius)
                    copies.push_back({ MyGUI::IntPoint(dx, dy), mGlowColour, mGlowAlpha });

        auto makeText = [this](const MyGUI::IntPoint& offset) {
            MyGUI::TextBox* text = createWidget<MyGUI::TextBox>("SandText",
                MyGUI::IntCoord(offset.left, offset.top, getWidth(), getHeight()), MyGUI::Align::Stretch);
            text->setNeedMouseFocus(false);
            text->setTextAlign(MyGUI::Align::Center);
            text->setFontName(mFont);
            if (mFontHeight > 0)
                text->setFontHeight(mFontHeight);
            text->setCaption(mCaptionText);
            return text;
        };
        for (const Copy& item : copies)
        {
            MyGUI::TextBox* copy = makeText(item.offset);
            copy->setTextColour(item.colour);
            copy->setAlpha(item.alpha);
            mGlow.push_back(copy);
        }
        mText = makeText(MyGUI::IntPoint());
        paint();
    }

    int Tes3mpGlowButton::pixels(float fraction) const
    {
        int height = mFontHeight;
        if (height <= 0)
            if (MyGUI::IFont* font = MyGUI::FontManager::getInstance().getByName(mFont))
                height = font->getDefaultHeight();
        return static_cast<int>(std::lround(fraction * static_cast<float>(height)));
    }

    void Tes3mpGlowButton::paint()
    {
        if (mText != nullptr)
            mText->setTextColour(
                !getInheritedEnabled() ? mDisabled : mPressedDown ? mPressed : isLit() ? mOver : mNormal);
    }

    void Tes3mpGlowButton::setCaptionFont(const std::string& font)
    {
        if (font == mFont)
            return;
        mFont = font;
        build();
    }

    void Tes3mpGlowButton::setCaption(const MyGUI::UString& value)
    {
        mCaptionText = value;
        for (MyGUI::TextBox* copy : mGlow)
            copy->setCaption(value);
        if (mText != nullptr)
            mText->setCaption(value);
    }

    void Tes3mpGlowButton::setFontHeight(int value)
    {
        if (value == mFontHeight)
            return;
        mFontHeight = value;
        build(); // the glow and the shadow follow the font height
    }

    MyGUI::IntSize Tes3mpGlowButton::getTextSize() const
    {
        return mText != nullptr ? mText->getTextSize() : MyGUI::IntSize();
    }

    void Tes3mpGlowButton::onMouseSetFocus(MyGUI::Widget* old)
    {
        Base::onMouseSetFocus(old);
        mHover = true;
        paint();
    }

    void Tes3mpGlowButton::onMouseLostFocus(MyGUI::Widget* next)
    {
        Base::onMouseLostFocus(next);
        mHover = false;
        mPressedDown = false;
        paint();
    }

    void Tes3mpGlowButton::onMouseButtonPressed(int left, int top, MyGUI::MouseButton id)
    {
        Base::onMouseButtonPressed(left, top, id);
        mPressedDown = id == MyGUI::MouseButton::Left;
        paint();
    }

    void Tes3mpGlowButton::onMouseButtonReleased(int left, int top, MyGUI::MouseButton id)
    {
        Base::onMouseButtonReleased(left, top, id);
        mPressedDown = false;
        paint();
    }

    void Tes3mpGlowButton::baseUpdateEnable()
    {
        Base::baseUpdateEnable();
        if (!getInheritedEnabled())
            mHover = mKeyLit = mPressedDown = false;
        paint();
    }

    // Key focus shown as the mouse's, as the game's image buttons do
    void Tes3mpGlowButton::onKeySetFocus(MyGUI::Widget* old)
    {
        Base::onKeySetFocus(old);
        mKeyLit = true;
        paint();
    }

    void Tes3mpGlowButton::onKeyLostFocus(MyGUI::Widget* next)
    {
        Base::onKeyLostFocus(next);
        mKeyLit = false;
        paint();
    }

    // ---------------------------------------------------------------- Tes3mpCheckBox

    void Tes3mpCheckBox::initialiseOverride()
    {
        Base::initialiseOverride();
        assignWidget(mMark, "Mark");
        // the box and its mark draw only: a click on them is the check box's (the skin's NeedMouse is not applied
        // to these children)
        MyGUI::Widget* box = nullptr;
        assignWidget(box, "Box");
        for (MyGUI::Widget* child : { box, mMark })
            if (child != nullptr)
                child->setNeedMouseFocus(false);
        setChecked(mChecked);
    }

    void Tes3mpCheckBox::setPropertyOverride(std::string_view key, std::string_view value)
    {
        if (key == "Checked")
            setChecked(MyGUI::utility::parseValue<bool>(value));
        else
            Base::setPropertyOverride(key, value);
    }

    void Tes3mpCheckBox::setChecked(bool checked)
    {
        mChecked = checked;
        if (mMark != nullptr)
            mMark->setVisible(checked); // a filled square in the box
    }

    void Tes3mpCheckBox::toggle()
    {
        setChecked(!mChecked);
        eventCheckChanged(this, mChecked);
    }

    void Tes3mpCheckBox::onMouseButtonClick()
    {
        Base::onMouseButtonClick();
        toggle();
    }

    void Tes3mpCheckBox::onKeyButtonPressed(MyGUI::KeyCode key, MyGUI::Char character)
    {
        if (key == MyGUI::KeyCode::Space || key == MyGUI::KeyCode::Return || key == MyGUI::KeyCode::NumpadEnter)
            toggle();
        else
            Base::onKeyButtonPressed(key, character);
    }

    // ---------------------------------------------------------------- Tes3mpSortHeader

    void Tes3mpSortHeader::initialiseOverride()
    {
        Base::initialiseOverride();
        assignWidget(mArrowAscending, "ArrowAscending");
        assignWidget(mArrowDescending, "ArrowDescending");
        setSortState(mSortState);
    }

    void Tes3mpSortHeader::setPropertyOverride(std::string_view key, std::string_view value)
    {
        if (key == "SortKey")
            mSortKey = value;
        else if (key == "FirstAscending")
            mFirstAscending = MyGUI::utility::parseValue<bool>(value);
        else
            Base::setPropertyOverride(key, value);
    }

    void Tes3mpSortHeader::setSortState(int state)
    {
        mSortState = state > 0 ? 1 : (state < 0 ? -1 : 0);
        if (mArrowAscending != nullptr)
            mArrowAscending->setVisible(mSortState > 0);
        if (mArrowDescending != nullptr)
            mArrowDescending->setVisible(mSortState < 0);
        setStateSelected(mSortState != 0);
    }

    std::string Tes3mpSortHeader::describe() const
    {
        const std::string label = getCaption().asUTF8();
        return mSortState > 0 ? label + " ^" : (mSortState < 0 ? label + " v" : label);
    }

    void Tes3mpSortHeader::requestSort()
    {
        eventSortRequested(this, mSortState != 0 ? mSortState < 0 : mFirstAscending);
    }

    void Tes3mpSortHeader::onMouseButtonClick()
    {
        Base::onMouseButtonClick();
        requestSort();
    }

    // ---------------------------------------------------------------- Tes3mpRowList

    void Tes3mpRowList::initialiseOverride()
    {
        Base::initialiseOverride();
        assignWidget(mHeaderBar, "HeaderBar");
        assignWidget(mScrollView, "ScrollView");
        if (mScrollView == nullptr) // skin without children: a bare scroll view, no header bar
            mScrollView = createWidgetReal<MyGUI::ScrollView>("MW_ScrollView", MyGUI::FloatCoord(0.f, 0.f, 1.f, 1.f),
                MyGUI::Align::Stretch);
        // rows at the left under their headers, also when they leave the scroll bar out (the canvas is then narrower
        // than the view: centred, it would slide by half the bar)
        mScrollView->setCanvasAlign(MyGUI::Align::Left | MyGUI::Align::Top);
        mScrollView->eventMouseWheel += MyGUI::newDelegate(this, &Tes3mpRowList::onRowWheel);
        mScrollView->eventKeyButtonPressed += MyGUI::newDelegate(this, &Tes3mpRowList::onRowKey);
        setNeedKeyFocus(true);
        mRowHeight = std::max(mRowHeight, defaultFontHeight() + ROW_PADDING); // font size setting
    }

    void Tes3mpRowList::setPropertyOverride(std::string_view key, std::string_view value)
    {
        if (key == "RowHeight")
            mRowHeight = std::max({ 8, MyGUI::utility::parseValue<int>(value), defaultFontHeight() + ROW_PADDING });
        else
            Base::setPropertyOverride(key, value);
    }

    int Tes3mpRowList::getRowsInset() const
    {
        return mRowWidgets.empty() ? 0 : mRowWidgets.front().widget->getAbsoluteLeft() - mScrollView->getAbsoluteLeft();
    }

    int Tes3mpRowList::measureText(const std::string& text) const
    {
        if (mMeasure == nullptr)
        {
            mMeasure = const_cast<Tes3mpRowList*>(this)->createWidget<MyGUI::TextBox>(
                "SandText", MyGUI::IntCoord(0, 0, 10, 10), MyGUI::Align::Default);
            mMeasure->setVisible(false);
        }
        mMeasure->setCaption(MyGUI::TextIterator::toTagsString(text));
        return mMeasure->getTextSize().width;
    }

    MyGUI::IntSize Tes3mpRowList::sizeFor(int growingWidth, int rows) const
    {
        int width = ROW_MARGIN + COLUMN_GAP * static_cast<int>(mColumns.size());
        for (const Column& column : mColumns)
            width += column.width > 0 ? column.width : growingWidth;
        const MyGUI::IntCoord view = mScrollView->getViewCoord();
        return { width + getWidth() - view.width, rows * mRowHeight + getHeight() - view.height };
    }

    int Tes3mpRowList::contentWidth() const
    {
        // Room of the rows: the client of the scroll view, its scroll bar left out
        return mScrollView->getViewCoord().width;
    }

    void Tes3mpRowList::setSize(const MyGUI::IntSize& size)
    {
        Base::setSize(size);
        onResized();
    }

    void Tes3mpRowList::setCoord(const MyGUI::IntCoord& coord)
    {
        Base::setCoord(coord);
        onResized();
    }

    void Tes3mpRowList::onResized()
    {
        // A resized list (window fitted to the screen) lays its columns and rows out again
        const int width = contentWidth();
        if (width == mLaidOutWidth || mColumns.empty())
            return;
        layoutColumns();
        buildRows();
    }

    void Tes3mpRowList::layoutColumns()
    {
        const int gaps = ROW_MARGIN + COLUMN_GAP * static_cast<int>(mColumns.size());
        int fixed = 0;
        int growing = 0;
        for (const Column& column : mColumns)
        {
            fixed += std::max(0, column.width);
            growing += column.width <= 0 ? 1 : 0;
        }
        mLaidOutWidth = contentWidth();
        const int room = std::max(0, mLaidOutWidth - gaps - fixed);

        mColumnX.clear();
        mColumnWidth.clear();
        int x = ROW_MARGIN;
        for (const Column& column : mColumns)
        {
            const int width = column.width > 0 ? column.width : room / std::max(1, growing);
            mColumnX.push_back(x);
            mColumnWidth.push_back(width);
            x += width + COLUMN_GAP;
        }

        // Headers over their column: the rows start at the left of the scroll view's client
        if (mHeaderBar == nullptr)
            return;
        const int inset = mScrollView->getAbsoluteLeft() - mHeaderBar->getAbsoluteLeft();
        for (size_t c = 0; c < mHeaders.size(); ++c)
            if (mHeaders[c] != nullptr)
                mHeaders[c]->setCoord(inset + mColumnX[c], 0, mColumnWidth[c], mHeaderBar->getHeight());
    }

    void Tes3mpRowList::setColumns(const std::vector<Column>& columns)
    {
        for (Tes3mpSortHeader* header : mHeaders)
            if (header != nullptr)
                MyGUI::Gui::getInstance().destroyWidget(header);
        mHeaders.clear();
        mColumns = columns;
        for (const Column& column : mColumns)
        {
            Tes3mpSortHeader* header = nullptr;
            if (mHeaderBar != nullptr)
            {
                header = mHeaderBar->createWidget<Tes3mpSortHeader>("Tes3mp_SortHeader", MyGUI::IntCoord(),
                    MyGUI::Align::Left | MyGUI::Align::Top);
                header->setCaption(column.caption.empty() ? std::string() : tr(column.caption)); // an l10n key
                header->setTextAlign(column.align | MyGUI::Align::Bottom);
                header->setSortKey(column.key);
                header->setFirstAscending(column.firstAscending);
                header->setEnabled(column.sortable);
                header->eventSortRequested += MyGUI::newDelegate(this, &Tes3mpRowList::onHeaderSortRequested);
            }
            mHeaders.push_back(header);
        }
        layoutColumns();
        setSort(mSortKey, mSortAscending);
    }

    bool Tes3mpRowList::isSortable(const std::string& columnKey) const
    {
        return std::any_of(mColumns.begin(), mColumns.end(),
            [&](const Column& column) { return column.sortable && column.key == columnKey; });
    }

    void Tes3mpRowList::setDefaultSort(const std::string& columnKey, bool ascending)
    {
        mDefaultSortKey = columnKey;
        mDefaultSortAscending = ascending;
        if (!mColumns.empty() && !isSortable(mSortKey))
            setSort(columnKey, ascending);
    }

    void Tes3mpRowList::setSort(const std::string& columnKey, bool ascending)
    {
        std::string key = columnKey;
        if (!isSortable(key))
        {
            // never unsorted: the owner's default, else the first sortable column
            key = mDefaultSortKey;
            ascending = mDefaultSortAscending;
            if (!isSortable(key))
            {
                key.clear();
                for (const Column& column : mColumns)
                    if (column.sortable)
                    {
                        key = column.key;
                        ascending = column.firstAscending;
                        break;
                    }
            }
        }
        mSortKey = key;
        mSortAscending = ascending;
        for (Tes3mpSortHeader* header : mHeaders)
            if (header != nullptr)
                header->setSortState(header->getSortKey() == key ? (ascending ? 1 : -1) : 0);
        sortRows();
        buildRows();
    }

    void Tes3mpRowList::onCellButtonClick(MyGUI::Widget* sender)
    {
        const int index = rowIndexOf(sender);
        if (index < 0 || index >= static_cast<int>(mRows.size()))
            return;
        const std::string rowKey = mRows[index].key;
        const std::string columnKey(sender->getUserString(CELL_COLUMN));
        selectIndex(index, true);
        eventCellButton(this, rowKey, columnKey);
    }

    bool Tes3mpRowList::clickCellButton(const std::string& rowKey, const std::string& columnKey)
    {
        for (size_t r = 0; r < mRows.size(); ++r)
        {
            if (mRows[r].key != rowKey)
                continue;
            for (size_t c = 0; c < mColumns.size() && c < mRows[r].cells.size(); ++c)
                if (mColumns[c].key == columnKey && !mRows[r].cells[c].button.empty())
                {
                    selectIndex(static_cast<int>(r), true);
                    eventCellButton(this, rowKey, columnKey);
                    return true;
                }
        }
        return false;
    }

    bool Tes3mpRowList::clickHeader(const std::string& columnKey)
    {
        for (Tes3mpSortHeader* header : mHeaders)
            if (header != nullptr && header->getSortKey() == columnKey && header->getEnabled())
            {
                header->requestSort();
                return true;
            }
        return false;
    }

    std::string Tes3mpRowList::describeHeaders() const
    {
        std::string text;
        for (size_t c = 0; c < mColumns.size(); ++c)
            text += (c ? "|" : "") + (mHeaders[c] != nullptr ? mHeaders[c]->describe() : mColumns[c].caption);
        return text;
    }

    void Tes3mpRowList::onHeaderSortRequested(Tes3mpSortHeader* header, bool ascending)
    {
        setSort(header->getSortKey(), ascending);
        eventSortChanged(this, mSortKey, mSortAscending);
    }

    void Tes3mpRowList::setRows(std::vector<Row> rows)
    {
        mDefaultRows = std::move(rows);
        sortRows();
        buildRows();
    }

    void Tes3mpRowList::sortRows()
    {
        mRows = mDefaultRows;
        size_t column = mColumns.size();
        for (size_t c = 0; c < mColumns.size(); ++c)
            if (mColumns[c].key == mSortKey && mColumns[c].sortable)
                column = c;
        if (column == mColumns.size())
            return; // default order

        const bool ascending = mSortAscending;
        std::stable_sort(mRows.begin(), mRows.end(), [column, ascending](const Row& a, const Row& b) {
            static const Cell none;
            const Cell& x = column < a.cells.size() ? a.cells[column] : none;
            const Cell& y = column < b.cells.size() ? b.cells[column] : none;
            if (x.unknown != y.unknown)
                return y.unknown; // known values first, in both directions
            int order = 0;
            if (x.sortNumber && y.sortNumber)
                order = *x.sortNumber < *y.sortNumber ? -1 : (*y.sortNumber < *x.sortNumber ? 1 : 0);
            else
                order = lowerCase(x.sortText.empty() ? x.text : x.sortText)
                            .compare(lowerCase(y.sortText.empty() ? y.text : y.sortText));
            return ascending ? order < 0 : order > 0;
        });
    }

    void Tes3mpRowList::forwardMouse(MyGUI::Widget* widget)
    {
        widget->eventMouseButtonClick += MyGUI::newDelegate(this, &Tes3mpRowList::onRowClick);
        widget->eventMouseButtonDoubleClick += MyGUI::newDelegate(this, &Tes3mpRowList::onRowDoubleClick);
        widget->eventMouseWheel += MyGUI::newDelegate(this, &Tes3mpRowList::onRowWheel);
        widget->eventMouseSetFocus += MyGUI::newDelegate(this, &Tes3mpRowList::onRowMouseSetFocus);
        widget->eventMouseLostFocus += MyGUI::newDelegate(this, &Tes3mpRowList::onRowMouseLostFocus);
    }

    void Tes3mpRowList::buildRows()
    {
        const int offset = mScrollView->getViewOffset().top;
        mRowWidgets.clear();
        mStripeCount = 0;
        mHoverIndex = -1;
        while (mScrollView->getChildCount())
            MyGUI::Gui::getInstance().destroyWidget(mScrollView->getChildAt(0));

        const int rowWidth = contentWidth();
        for (size_t r = 0; r < mRows.size(); ++r)
        {
            const Row& row = mRows[r];
            RowWidgets widgets;
            widgets.widget = mScrollView->createWidget<MyGUI::Widget>("",
                MyGUI::IntCoord(0, static_cast<int>(r) * mRowHeight, rowWidth, mRowHeight),
                MyGUI::Align::Left | MyGUI::Align::Top);
            widgets.widget->setUserString(ROW_INDEX, std::to_string(r));
            if (!row.toolTip.empty())
                setToolTip(widgets.widget, row.toolTip);
            forwardMouse(widgets.widget);

            // Every other row lightly lit, under its cells (kept by the sort: built again in the shown order)
            if (r % 2 == 1)
            {
                MyGUI::Widget* stripe = widgets.widget->createWidget<MyGUI::Widget>("Tes3mp_RowStripe",
                    MyGUI::IntCoord(0, 0, rowWidth, mRowHeight), MyGUI::Align::Stretch);
                stripe->setNeedMouseFocus(false);
                ++mStripeCount;
            }

            for (size_t c = 0; c < mColumns.size(); ++c)
            {
                static const Cell none;
                const Cell& cell = c < row.cells.size() ? row.cells[c] : none;
                int x = mColumnX[c];
                int width = mColumnWidth[c];
                // A widget with its own tool tip takes the mouse (and gives its clicks to the row)
                const bool ownTip = !cell.toolTip.empty();
                if (!cell.icon.empty())
                {
                    MyGUI::ImageBox* icon = widgets.widget->createWidget<MyGUI::ImageBox>("ImageBox",
                        MyGUI::IntCoord(x, (mRowHeight - ICON_SIZE) / 2, ICON_SIZE, ICON_SIZE),
                        MyGUI::Align::Left | MyGUI::Align::Top);
                    icon->setImageTexture(cell.icon);
                    icon->setNeedMouseFocus(ownTip);
                    if (ownTip)
                    {
                        setToolTip(icon, cell.toolTip);
                        forwardMouse(icon);
                    }
                }
                if (!cell.icon.empty() || mColumns[c].reserveIcon)
                {
                    x += ICON_SIZE + COLUMN_GAP / 2;
                    width -= ICON_SIZE + COLUMN_GAP / 2;
                }
                MyGUI::TextBox* text = widgets.widget->createWidget<MyGUI::TextBox>("SandText",
                    MyGUI::IntCoord(x, 0, std::max(0, width), mRowHeight), MyGUI::Align::Left | MyGUI::Align::Top);
                text->setTextAlign(mColumns[c].align | MyGUI::Align::Bottom);
                // A text longer than its column ends with "...", the whole text in the tool tip
                const bool cut = setFittedCaption(text, cell.text, width);
                const std::string tip = cut ? (cell.toolTip.empty() ? cell.text : cell.text + "\n\n" + cell.toolTip) : cell.toolTip;
                text->setNeedMouseFocus(!tip.empty());
                if (!tip.empty())
                {
                    setToolTip(text, tip);
                    forwardMouse(text);
                }
                if (!cell.button.empty())
                {
                    text->setCaption("");
                    text->setNeedMouseFocus(false);
                    MyGUI::Button* button = widgets.widget->createWidget<MyGUI::Button>("MW_Button",
                        MyGUI::IntCoord(x, 0, std::max(0, width), mRowHeight), MyGUI::Align::Left | MyGUI::Align::Top);
                    button->setCaption(MyGUI::TextIterator::toTagsString(cell.button));
                    button->setUserString(ROW_INDEX, std::to_string(r));
                    button->setUserString(CELL_COLUMN, mColumns[c].key);
                    button->eventMouseButtonClick += MyGUI::newDelegate(this, &Tes3mpRowList::onCellButtonClick);
                    button->eventMouseWheel += MyGUI::newDelegate(this, &Tes3mpRowList::onRowWheel);
                    if (!cell.toolTip.empty())
                        setToolTip(button, cell.toolTip);
                }
                widgets.cells.push_back(text);
                widgets.cut.push_back(cut);
            }
            mRowWidgets.push_back(std::move(widgets));
        }

        const int height = static_cast<int>(mRows.size()) * mRowHeight;
        mScrollView->setVisibleVScroll(false);
        mScrollView->setCanvasSize(rowWidth, std::max(mScrollView->getHeight(), height));
        mScrollView->setVisibleVScroll(true);
        const int lowest = mScrollView->getViewCoord().height - mScrollView->getCanvasSize().height;
        mScrollView->setViewOffset(MyGUI::IntPoint(0, std::clamp(offset, std::min(0, lowest), 0)));
        updateColours();
    }

    Tes3mpRowList::Cell pingCell(int ping, bool offline)
    {
        static const int PING_GOOD = 100; // ms, under: good
        static const int PING_FAIR = 250; // ms, under: fair, else bad
        Tes3mpRowList::Cell cell;
        cell.text = ping >= 0 ? std::to_string(ping) + " ms" : (offline ? tr("Offline") : "---");
        cell.sortNumber = ping;
        cell.unknown = ping < 0;
        if (ping >= 0)
        {
            const std::string state = ping < PING_GOOD ? "good" : (ping < PING_FAIR ? "fair" : "bad");
            cell.icon = "textures/tes3mp/ping_" + state + ".png";
            cell.toolTip = tr("PingTip", { { "ping", std::to_string(ping) }, { "state", tr(ping < PING_GOOD ? "PingGood" : (ping < PING_FAIR ? "PingFair" : "PingBad")) } });
        }
        else
            cell.toolTip = offline ? tr("PingOfflineTip") : tr("PingSilentTip");
        if (offline)
            cell.colour = MyGUI::Colour(0.90f, 0.30f, 0.25f); // the red of an incompatible server
        return cell;
    }

    bool Tes3mpRowList::isCellCut(size_t row, size_t column) const
    {
        return row < mRowWidgets.size() && column < mRowWidgets[row].cut.size() && mRowWidgets[row].cut[column];
    }

    int Tes3mpRowList::getCellTextLeft(size_t row, size_t column) const
    {
        if (row >= mRowWidgets.size() || column >= mRowWidgets[row].cells.size())
            return -1;
        return mRowWidgets[row].cells[column]->getLeft();
    }

    int Tes3mpRowList::getSelectedIndex() const
    {
        if (mSelectedKey.empty())
            return -1;
        for (size_t r = 0; r < mRows.size(); ++r)
            if (mRows[r].key == mSelectedKey)
                return static_cast<int>(r);
        return -1;
    }

    void Tes3mpRowList::setSelectedKey(const std::string& key, bool scroll)
    {
        mSelectedKey = key;
        updateColours();
        if (scroll)
            scrollTo(getSelectedIndex());
    }

    void Tes3mpRowList::selectIndex(int index, bool byUser)
    {
        if (index < 0 || index >= static_cast<int>(mRows.size()))
            return;
        const bool changed = mRows[index].key != mSelectedKey;
        setSelectedKey(mRows[index].key);
        if (byUser && changed)
            eventSelectionChanged(this, mSelectedKey);
    }

    void Tes3mpRowList::updateColours()
    {
        const MyGUI::Colour normal = fontColour("normal");
        const MyGUI::Colour over = fontColour("normal_over");
        const MyGUI::Colour disabled = fontColour("disabled");
        const MyGUI::Colour active = fontColour("active");
        const int selected = getSelectedIndex();
        for (size_t r = 0; r < mRowWidgets.size(); ++r)
        {
            const Row& row = mRows[r];
            const int index = static_cast<int>(r);
            const MyGUI::Colour colour
                = index == selected ? active : (row.dimmed ? disabled : (index == mHoverIndex ? over : normal));
            for (size_t c = 0; c < mRowWidgets[r].cells.size(); ++c)
            {
                const bool own = c < row.cells.size() && row.cells[c].colour.has_value();
                mRowWidgets[r].cells[c]->setTextColour(own ? *row.cells[c].colour : colour);
            }
        }
    }

    void Tes3mpRowList::scrollTo(int index)
    {
        if (index < 0)
            return;
        const int top = index * mRowHeight;
        const int viewHeight = mScrollView->getViewCoord().height;
        int shown = -mScrollView->getViewOffset().top;
        if (top < shown)
            shown = top;
        else if (top + mRowHeight > shown + viewHeight)
            shown = top + mRowHeight - viewHeight;
        mScrollView->setViewOffset(MyGUI::IntPoint(0, -shown));
    }

    int Tes3mpRowList::rowIndexOf(MyGUI::Widget* widget) const
    {
        for (; widget != nullptr && widget != this; widget = widget->getParent())
        {
            const std::string_view index = widget->getUserString(ROW_INDEX);
            if (!index.empty())
            {
                const int r = MyGUI::utility::parseValue<int>(index);
                return r >= 0 && r < static_cast<int>(mRows.size()) ? r : -1;
            }
        }
        return -1;
    }

    void Tes3mpRowList::onRowClick(MyGUI::Widget* sender)
    {
        MyGUI::InputManager::getInstance().setKeyFocusWidget(this);
        selectIndex(rowIndexOf(sender), true);
    }

    void Tes3mpRowList::onRowDoubleClick(MyGUI::Widget* sender)
    {
        const int index = rowIndexOf(sender);
        if (index < 0)
            return;
        selectIndex(index, true);
        eventRowActivated(this, mRows[index].key);
    }

    void Tes3mpRowList::onRowWheel(MyGUI::Widget* /*sender*/, int rel)
    {
        const int top = mScrollView->getViewOffset().top + static_cast<int>(rel * 0.3f);
        const int lowest = mScrollView->getViewCoord().height - mScrollView->getCanvasSize().height;
        mScrollView->setViewOffset(MyGUI::IntPoint(0, std::clamp(top, std::min(0, lowest), 0)));
    }

    void Tes3mpRowList::onRowMouseSetFocus(MyGUI::Widget* sender, MyGUI::Widget* /*old*/)
    {
        mHoverIndex = rowIndexOf(sender);
        updateColours();
    }

    void Tes3mpRowList::onRowMouseLostFocus(MyGUI::Widget* sender, MyGUI::Widget* next)
    {
        if (rowIndexOf(next) == rowIndexOf(sender))
            return; // between the cells of one row
        mHoverIndex = -1;
        updateColours();
    }

    void Tes3mpRowList::onRowKey(MyGUI::Widget* /*sender*/, MyGUI::KeyCode key, MyGUI::Char /*character*/)
    {
        injectKey(key);
    }

    void Tes3mpRowList::onKeyButtonPressed(MyGUI::KeyCode key, MyGUI::Char character)
    {
        Base::onKeyButtonPressed(key, character);
        injectKey(key);
    }

    void Tes3mpRowList::injectKey(MyGUI::KeyCode key)
    {
        const int count = static_cast<int>(mRows.size());
        const int current = getSelectedIndex();
        const int page = std::max(1, mScrollView->getViewCoord().height / mRowHeight - 1);
        int next = 0;
        if (key == MyGUI::KeyCode::ArrowUp)
            next = current < 0 ? 0 : current - 1;
        else if (key == MyGUI::KeyCode::ArrowDown)
            next = current < 0 ? 0 : current + 1;
        else if (key == MyGUI::KeyCode::PageUp)
            next = current < 0 ? 0 : current - page;
        else if (key == MyGUI::KeyCode::PageDown)
            next = current < 0 ? 0 : current + page;
        else if (key == MyGUI::KeyCode::Home)
            next = 0;
        else if (key == MyGUI::KeyCode::End)
            next = count - 1;
        else if (key == MyGUI::KeyCode::Return || key == MyGUI::KeyCode::NumpadEnter)
        {
            if (current >= 0)
                eventRowActivated(this, mRows[current].key);
            return;
        }
        else
        {
            eventUnhandledKey(this, key);
            return;
        }
        if (count > 0)
            selectIndex(std::clamp(next, 0, count - 1), true);
    }
}
