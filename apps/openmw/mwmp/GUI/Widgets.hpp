#ifndef OPENMW_MWMP_GUI_WIDGETS_HPP
#define OPENMW_MWMP_GUI_WIDGETS_HPP

#include <optional>
#include <string>
#include <vector>

#include <MyGUI_Align.h>
#include <MyGUI_Button.h>
#include <MyGUI_Colour.h>
#include <MyGUI_Delegate.h>
#include <MyGUI_KeyCode.h>
#include <MyGUI_ScrollView.h>
#include <MyGUI_TextBox.h>
#include <MyGUI_Widget.h>

/*
    Reusable MWNet-Coop widgets, in the look of OpenMW's windows. Their skins (tes3mp_widgets.skin.xml) are
    made of OpenMW's own pieces: MW_Box borders, the font colours of the game, MW_ScrollView, MW_ArrowUp/Down.
    Registered with MyGUI's factory by registerWidgets (called by the window manager next to OpenMW's widgets), so a
    layout uses them by type name:

        <Widget type="Tes3mpCheckBox" skin="Tes3mp_CheckBox" .../>      check box: a box with a cross, and a caption
        <Widget type="Tes3mpSortHeader" skin="Tes3mp_SortHeader" .../>  column header: a click asks for a sort, the
                                                                      sorted column shows an arrow
        <Widget type="Tes3mpRowList" skin="Tes3mp_RowList" .../>        rows of cells under sort headers, sorted by the
                                                                      list; mouse and keyboard selection
        <Widget type="Tes3mpGlowButton" skin="Tes3mp_MenuButton" .../>  text button over a dark glow, as the game's
                                                                      menu images (main menu)
*/
namespace mwmp::gui
{
    void registerWidgets();

    // Caption cut to the width with "..." when it does not fit (font size of the player); true when cut
    bool setFittedCaption(MyGUI::TextBox* box, const std::string& text, int width);
    // OpenMW's text tool tip on a widget (empty text: none)
    void setTextToolTip(MyGUI::Widget* widget, const std::string& text);
    // Height of a line of text in the default font of the game (font size setting)
    int defaultFontHeight();
    // Local date and time "YYYY-MM-DD HH:MM" of a time in seconds since the epoch (0 or less: empty)
    std::string localDateTime(long long time);

    // Spacing of our windows, as the game's own layouts: the margin inside a window's client area and the gap between
    // two widgets (Padding and Spacing 8 of their boxes), the gap between two buttons of a row (4, the default
    // Spacing of their button rows)
    constexpr int WINDOW_PADDING = 8;
    constexpr int WIDGET_SPACING = 8;
    constexpr int BUTTON_SPACING = 4;
    // Visible buttons of a row resting on bottom (their auto-sized heights follow the font), BUTTON_SPACING apart:
    // from right leftwards (first one at the right), or from left rightwards. Return the other end of the row
    int alignButtonsRight(int right, int bottom, const std::vector<MyGUI::Widget*>& buttons);
    int alignButtonsLeft(int left, int bottom, const std::vector<MyGUI::Widget*>& buttons);

    // Check box (skin Tes3mp_CheckBox: MW_Box frame; a filled square, the frame chosen by the user).
    // A click (on the box or the caption), Space or Enter toggles it and raises eventCheckChanged;
    // setChecked raises nothing (restoring a saved value). Disabled: Button::setEnabled.
    // Layout properties: Caption, Checked (true/false).
    class Tes3mpCheckBox : public MyGUI::Button
    {
        MYGUI_RTTI_DERIVED(Tes3mpCheckBox)

    public:
        using EventHandle_CheckBool = MyGUI::delegates::MultiDelegate<Tes3mpCheckBox*, bool>;
        EventHandle_CheckBool eventCheckChanged;

        void setChecked(bool checked);
        bool getChecked() const { return mChecked; }
        // Same path as a click (test client)
        void toggle();

    protected:
        void initialiseOverride() override;
        void setPropertyOverride(std::string_view key, std::string_view value) override;
        void onMouseButtonClick() override;
        void onKeyButtonPressed(MyGUI::KeyCode key, MyGUI::Char character) override;

    private:
        MyGUI::Widget* mMark { nullptr };
        bool mChecked { false };
    };

    // Text button drawn as the game's menu images: the caption in a colour per state (normal, hover or key focus,
    // pressed) over a glow, dark copies of the caption around the letters. Its look is in its skin's properties:
    // CaptionFont, ColourNormal, ColourOver, ColourPressed, ColourDisabled, GlowColour, GlowAlpha (of each copy),
    // GlowSize (glow radius as a fraction of the font height), ShadowSize (drop shadow down and right, as a fraction of
    // the font height, 0: none), ShadowAlpha (at its core), ShadowBlur (radius of its fading edge, as a fraction of the
    // font height),
    // FontScale (of the interface's font height) and LineSpacing (line height to font height, for the one who stacks
    // such buttons). Sizes follow the font, so the look holds at any resolution.
    class Tes3mpGlowButton : public MyGUI::Button
    {
        MYGUI_RTTI_DERIVED(Tes3mpGlowButton)

    public:
        void setCaption(const MyGUI::UString& value) override;
        const MyGUI::UString& getCaption() const override { return mCaptionText; }
        void setFontHeight(int value) override;
        MyGUI::IntSize getTextSize() const override;
        float getFontScale() const { return mFontScale; }
        float getLineSpacing() const { return mLineSpacing; }
        const std::string& getCaptionFont() const { return mFont; }
        void setCaptionFont(const std::string& font);
        // Drawn in its hover colour: the mouse over it, or the key focus
        bool isLit() const { return mHover || mKeyLit; }

    protected:
        void initialiseOverride() override;
        void setPropertyOverride(std::string_view key, std::string_view value) override;
        void onMouseSetFocus(MyGUI::Widget* old) override;
        void onMouseLostFocus(MyGUI::Widget* next) override;
        void onMouseButtonPressed(int left, int top, MyGUI::MouseButton id) override;
        void onMouseButtonReleased(int left, int top, MyGUI::MouseButton id) override;
        void onKeySetFocus(MyGUI::Widget* old) override;
        void onKeyLostFocus(MyGUI::Widget* next) override;
        void baseUpdateEnable() override;

    private:
        void build(); // the glow's copies, then the caption over them (drawn in creation order)
        int pixels(float fraction) const; // a fraction of the font height, in pixels
        void paint();

        MyGUI::UString mCaptionText;
        std::vector<MyGUI::TextBox*> mGlow;
        MyGUI::TextBox* mText { nullptr };
        std::string mFont { "Default" };
        MyGUI::Colour mNormal { MyGUI::Colour::White };
        MyGUI::Colour mOver { MyGUI::Colour::White };
        MyGUI::Colour mPressed { MyGUI::Colour::White };
        MyGUI::Colour mDisabled { MyGUI::Colour::White };
        MyGUI::Colour mGlowColour { MyGUI::Colour::Black };
        float mGlowAlpha { 0.5f };
        float mGlowSize { 0.f };
        float mShadowSize { 0.f };
        float mShadowAlpha { 0.75f };
        float mShadowBlur { 0.f };
        float mFontScale { 1.f };
        float mLineSpacing { 1.5f };
        int mFontHeight { 0 };
        bool mHover { false };
        bool mKeyLit { false };
        bool mPressedDown { false };
    };

    // Sortable column header. The caption is the label; the sorted column takes the active colour and shows the up
    // (ascending) or down (descending) arrow of OpenMW's scroll bars at its right edge (skin children
    // "ArrowAscending" and "ArrowDescending"), out of the label. A click asks for a sort through eventSortRequested:
    // the other direction when the column is already sorted, else its first direction.
    // Layout properties: Caption, SortKey, FirstAscending (true/false).
    class Tes3mpSortHeader : public MyGUI::Button
    {
        MYGUI_RTTI_DERIVED(Tes3mpSortHeader)

    public:
        using EventHandle_SortRequest = MyGUI::delegates::MultiDelegate<Tes3mpSortHeader*, bool>;
        EventHandle_SortRequest eventSortRequested;

        void setSortKey(const std::string& key) { mSortKey = key; }
        const std::string& getSortKey() const { return mSortKey; }
        void setFirstAscending(bool ascending) { mFirstAscending = ascending; }
        // 0: not sorted by this column, 1: ascending, -1: descending
        void setSortState(int state);
        int getSortState() const { return mSortState; }
        // Same path as a click (test client)
        void requestSort();
        // Label and direction as shown ("Ping ^", "Ping v"), for the test client
        std::string describe() const;

    protected:
        void initialiseOverride() override;
        void setPropertyOverride(std::string_view key, std::string_view value) override;
        void onMouseButtonClick() override;

    private:
        MyGUI::Widget* mArrowAscending { nullptr };
        MyGUI::Widget* mArrowDescending { nullptr };
        std::string mSortKey;
        bool mFirstAscending { true };
        int mSortState { 0 };
    };

    // Rows of cells under sort headers (a header per sortable column). The owner gives the columns, then the rows in
    // its own order; the list sorts them by the chosen column (stable: ties keep the owner's order). A list with a
    // sortable column is always sorted, and its sort always shows on its header (arrow and colour) as after a click:
    // the owner's default sort (setDefaultSort), else the first sortable column in its first direction. Rows are
    // known by a key, kept selected across setRows and sorts.
    // Mouse: a click selects, a double click activates, the wheel scrolls. Keyboard (when the list has the key
    // focus): Up, Down, Home, End, Page Up, Page Down select, Enter activates; other keys go to eventUnhandledKey.
    // Layout property: RowHeight (default 20).
    class Tes3mpRowList : public MyGUI::Widget
    {
        MYGUI_RTTI_DERIVED(Tes3mpRowList)

    public:
        struct Column
        {
            std::string key;
            std::string caption;
            int width = 0;                                  // 0: takes the room left by the other columns
            MyGUI::Align align = MyGUI::Align::Left;        // text of the header and the cells
            bool firstAscending = true;                     // direction of the first click on the header
            bool sortable = true;
            bool reserveIcon = false; // a cell without icon keeps its room: texts aligned with or without one
        };

        struct Cell
        {
            std::string text;
            std::optional<double> sortNumber;    // sorted as a number when both cells have one
            std::string sortText;                // sorted as this text (no case) instead of the shown one
            bool unknown = false;                // no value: after the known values in both directions
            std::optional<MyGUI::Colour> colour; // own colour, kept when the row is selected
            std::string icon;                    // texture path, shown 16x16 before the text; empty: none
            std::string toolTip;
            std::string button;                  // caption of a button filling the cell instead of the text
        };

        struct Row
        {
            std::string key;
            std::vector<Cell> cells;
            bool dimmed = false; // disabled colour: an entry that cannot be used
            std::string toolTip;
        };

        using EventHandle_ListKey = MyGUI::delegates::MultiDelegate<Tes3mpRowList*, const std::string&>;
        using EventHandle_ListSort = MyGUI::delegates::MultiDelegate<Tes3mpRowList*, const std::string&, bool>;
        using EventHandle_ListKeyCode = MyGUI::delegates::MultiDelegate<Tes3mpRowList*, MyGUI::KeyCode>;
        EventHandle_ListKey eventSelectionChanged; // by the user (mouse, keyboard), not by setSelectedKey
        EventHandle_ListKey eventRowActivated;     // Enter, double click
        EventHandle_ListSort eventSortChanged;     // by a header click: column key, ascending
        EventHandle_ListKeyCode eventUnhandledKey;
        using EventHandle_ListCellButton = MyGUI::delegates::MultiDelegate<Tes3mpRowList*, const std::string&, const std::string&>;
        EventHandle_ListCellButton eventCellButton; // a cell's button: row key, column key (the row selected first)

        void setColumns(const std::vector<Column>& columns);
        const std::vector<Column>& getColumns() const { return mColumns; }
        // Sort shown when nothing else is chosen; set before or after setColumns
        void setDefaultSort(const std::string& columnKey, bool ascending);
        // Sort by a column key, without event ("" or a column that cannot sort: the default sort)
        void setSort(const std::string& columnKey, bool ascending);
        const std::string& getSortKey() const { return mSortKey; }
        bool getSortAscending() const { return mSortAscending; }
        // Rows in the default order of the owner
        void setRows(std::vector<Row> rows);
        // Rows as shown (sorted)
        size_t getRowCount() const { return mRows.size(); }
        const Row& getRow(size_t index) const { return mRows[index]; }

        // Selection by key, kept while the key is not listed (shown again when it comes back); scrolled into view
        void setSelectedKey(const std::string& key, bool scroll = true);
        const std::string& getSelectedKey() const { return mSelectedKey; }
        int getSelectedIndex() const;

        // Same paths as the keyboard and a header click (test client)
        void injectKey(MyGUI::KeyCode key);
        bool clickHeader(const std::string& columnKey);
        // Same path as a click on a cell's button; false when the row has no button in that column
        bool clickCellButton(const std::string& rowKey, const std::string& columnKey);
        // Headers as shown ("Name|Version|Ping ^|..."), for the test client
        std::string describeHeaders() const;
        // Rows shown with the lit background (every other row), for the test client
        int getStripeCount() const { return mStripeCount; }
        // Left of the first row from the left of the scroll view's client (0: under the headers)
        int getRowsInset() const;
        // A cell shown cut with "..." (row as shown), for the test client
        bool isCellCut(size_t row, size_t column) const;
        // Left of a cell's text in its row (row as shown, -1: none), for the test client
        int getCellTextLeft(size_t row, size_t column) const;

        // Width of a text as a cell shows it, to size a column to its content
        int measureText(const std::string& text) const;
        // Size of the list that shows its columns whole (the growing ones at this width) and this many rows
        MyGUI::IntSize sizeFor(int growingWidth, int rows) const;

        // Columns and rows laid out again when the width changes
        void setSize(const MyGUI::IntSize& size) override;
        void setCoord(const MyGUI::IntCoord& coord) override;
        using Base::setCoord;
        using Base::setSize;

    protected:
        void initialiseOverride() override;
        void setPropertyOverride(std::string_view key, std::string_view value) override;
        void onKeyButtonPressed(MyGUI::KeyCode key, MyGUI::Char character) override;

    private:
        struct RowWidgets
        {
            MyGUI::Widget* widget = nullptr;
            std::vector<MyGUI::TextBox*> cells;
            std::vector<bool> cut;
        };

        MyGUI::Widget* mHeaderBar { nullptr };
        MyGUI::ScrollView* mScrollView { nullptr };
        std::vector<Column> mColumns;
        std::vector<int> mColumnX;     // in a row
        std::vector<int> mColumnWidth;
        std::vector<Tes3mpSortHeader*> mHeaders; // one per column, nullptr when not sortable
        std::vector<Row> mDefaultRows; // as given
        std::vector<Row> mRows;        // as shown
        std::vector<RowWidgets> mRowWidgets;
        std::string mSortKey;
        bool mSortAscending { true };
        std::string mDefaultSortKey;
        bool mDefaultSortAscending { true };
        bool isSortable(const std::string& columnKey) const;
        std::string mSelectedKey;
        int mHoverIndex { -1 };
        int mRowHeight { 20 };
        int mStripeCount { 0 };
        int mLaidOutWidth { -1 };
        mutable MyGUI::TextBox* mMeasure { nullptr }; // hidden, for measureText()

        int contentWidth() const;
        void layoutColumns();
        void onResized();
        void sortRows();
        void buildRows();
        int rowIndexOf(MyGUI::Widget* widget) const;
        void selectIndex(int index, bool byUser);
        void updateColours();
        void scrollTo(int index);
        void forwardMouse(MyGUI::Widget* widget);

        void onHeaderSortRequested(Tes3mpSortHeader* header, bool ascending);
        void onRowClick(MyGUI::Widget* sender);
        void onCellButtonClick(MyGUI::Widget* sender);
        void onRowDoubleClick(MyGUI::Widget* sender);
        void onRowWheel(MyGUI::Widget* sender, int rel);
        void onRowKey(MyGUI::Widget* sender, MyGUI::KeyCode key, MyGUI::Char character);
        void onRowMouseSetFocus(MyGUI::Widget* sender, MyGUI::Widget* old);
        void onRowMouseLostFocus(MyGUI::Widget* sender, MyGUI::Widget* next);
    };

    // Ping cell of a server, as the server browser shows it: "N ms" with a good/fair/bad icon, "offline" in red
    // (offline: asked, no answer), "---" while not known; sorted by time, unknown last
    Tes3mpRowList::Cell pingCell(int ping, bool offline);
}

#endif // OPENMW_MWMP_GUI_WIDGETS_HPP
