#include "ServerDetailsWindow.hpp"

#include "Localization.hpp"

#include <algorithm>
#include <sstream>
#include <thread>

#include <MyGUI_LayerManager.h>
#include <MyGUI_RenderManager.h>
#include <MyGUI_TextIterator.h>
#include <MyGUI_Window.h>

#include <components/openmw-mp/TimedLog.hpp>

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwbase/windowmanager.hpp"

#include "../ClientExtension.hpp"
#include "../BackgroundTasks.hpp"
#include "../MasterQuery.hpp"
#include "PromptDialog.hpp"
#include "RequiredModsDialog.hpp"
#include "ServerRules.hpp"
#include "Widgets.hpp"

namespace mwmp::gui
{
    namespace
    {
        std::string oneLine(std::string text)
        {
            std::replace(text.begin(), text.end(), '\n', ' ');
            return text;
        }

        const char* stateName(ServerDetailsWindow::State state)
        {
            switch (state)
            {
                case ServerDetailsWindow::State::Asking:
                    return "asking";
                case ServerDetailsWindow::State::Answered:
                    return "answered";
                case ServerDetailsWindow::State::List:
                    return "list";
                default:
                    return "closed";
            }
        }
    }

    ServerDetailsWindow::ServerDetailsWindow()
        : WindowModal("tes3mp_server_details.layout")
    {
        getWidget(mName, "Name");
        getWidget(mDescription, "Description");
        getWidget(mAddress, "Address");
        getWidget(mVersion, "Version");
        getWidget(mMode, "Mode");
        getWidget(mPlayers, "Players");
        getWidget(mPassword, "Password");
        getWidget(mModded, "Modded");
        getWidget(mLanguage, "Language");
        getWidget(mModLabel, "ModLabel");
        getWidget(mModList, "ModList");
        getWidget(mPlayerList, "PlayerList");
        getWidget(mRuleList, "RuleList");
        getWidget(mPlayerLabel, "PlayerLabel");
        getWidget(mRuleLabel, "RuleLabel");
        getWidget(mStatus, "Status");
        getWidget(mCloseButton, "CloseButton");
        mCloseButton->eventMouseButtonClick += MyGUI::newDelegate(this, &ServerDetailsWindow::onCloseClicked);
        const MyGUI::IntCoord client = mMainWidget->getClientCoord();
        alignButtonsRight(client.width - WINDOW_PADDING, client.height - WINDOW_PADDING, { mCloseButton });
        // the status beside Close (the button's height follows the font)
        mStatus->setCoord(mStatus->getLeft(), mCloseButton->getTop(), mStatus->getWidth(), mCloseButton->getHeight());
        mSectionsTop = mPlayerLabel->getTop();
        mLabelToList = mPlayerList->getTop() - mPlayerLabel->getTop();
        mListHeight = mPlayerList->getHeight();
        mListsToMods = mModLabel->getTop() - mPlayerList->getBottom();
        mModList->eventCellButton += MyGUI::newDelegate(this, &ServerDetailsWindow::onModLinkClicked);
        setModRows(*mModList, {}, false);
        mConfirm = std::make_unique<PromptDialog>();
        mConfirm->setFrameOwner([this](float dt) { onFrame(dt); });
        mLinks = std::make_unique<LinkRows>(mMainWidget, *mConfirm);
        if (MyGUI::Window* window = mMainWidget->castType<MyGUI::Window>(false))
            window->eventWindowChangeCoord += MyGUI::newDelegate(this, &ServerDetailsWindow::onWindowResized);
        mDefaultSize = mMainWidget->getSize();
        placeLists();
    }

    ServerDetailsWindow::~ServerDetailsWindow() = default;

    void ServerDetailsWindow::onModLinkClicked(
        Tes3mpRowList* /*sender*/, const std::string& rowKey, const std::string& /*columnKey*/)
    {
        const size_t index = static_cast<size_t>(std::atoi(rowKey.c_str()));
        if (index < mMods.size() && !mMods[index].link.empty())
            confirmModLink(*mConfirm, mMods[index].link);
    }

    void ServerDetailsWindow::onWindowResized(MyGUI::Window* /*sender*/)
    {
        placeLists();
    }

    void ServerDetailsWindow::setTestSize(const MyGUI::IntSize& size)
    {
        mMainWidget->setSize(size);
        placeLists();
    }

    bool ServerDetailsWindow::clickLink(std::size_t index)
    {
        return mLinks->click(index);
    }

    void ServerDetailsWindow::placeLists()
    {
        const int inner = mPlayerList->getParent()->getWidth() - 2 * WINDOW_PADDING;
        // the links under the server's lines, the lists under them
        int top = mLinks->place(WINDOW_PADDING, mSectionsTop, inner);
        if (top != mSectionsTop)
            top += WIDGET_SPACING;
        // the client area less the margins on each side and the gap between the lists
        const int width = inner - WIDGET_SPACING;
        const int players = width * 2 / 5;
        const int listTop = top + mLabelToList;
        mPlayerLabel->setCoord(WINDOW_PADDING, top, players, mPlayerLabel->getHeight());
        mPlayerList->setCoord(WINDOW_PADDING, listTop, players, mListHeight);
        const int rulesLeft = WINDOW_PADDING + players + WIDGET_SPACING;
        mRuleLabel->setCoord(rulesLeft, top, width - players, mRuleLabel->getHeight());
        mRuleList->setCoord(rulesLeft, listTop, width - players, mListHeight);
        // the mods down to WIDGET_SPACING above the bottom row
        const int modsTop = mPlayerList->getBottom() + mListsToMods;
        mModLabel->setCoord(WINDOW_PADDING, modsTop, inner, mModLabel->getHeight());
        const int modListTop = modsTop + mLabelToList;
        mModList->setCoord(WINDOW_PADDING, modListTop, inner,
            std::max(0, mCloseButton->getTop() - WIDGET_SPACING - modListTop));
    }

    void ServerDetailsWindow::open(
        const std::string& addr, const ServerDetails& known, int playerCount, bool answersPings)
    {
        mAddr = addr;
        mPlayerCount = playerCount;
        show(known, playerCount, false);

        const std::size_t colon = addr.rfind(':');
        const int port = colon == std::string::npos ? 0 : std::atoi(addr.c_str() + colon + 1);
        if (answersPings && colon != std::string::npos && port > 0 && port <= 65535)
        {
            mState = State::Asking;
            mStatus->setCaption(tr("DetailsAsking"));
            // the thread owns a share of the state, never the window
            std::shared_ptr<ServerDetailsQuery> query = std::make_shared<ServerDetailsQuery>();
            mQuery = query;
            const std::string host = addr.substr(0, colon);
            LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "Server details: asking %s", addr.c_str());
            BackgroundTasks::run([query, host, port]() {
                ServerDetails details;
                const bool answered = MasterQuery::queryDetails(host, static_cast<unsigned short>(port), details);
                {
                    std::lock_guard<std::mutex> lock(query->mutex);
                    query->details = std::move(details);
                }
                query->answered = answered;
                query->done = true;
            });
        }
        else
        {
            mQuery.reset();
            mState = State::List;
            mStatus->setCaption(tr("DetailsFromList"));
        }

        // the layout's size, smaller on a screen that cannot hold it
        const MyGUI::IntSize view = MyGUI::RenderManager::getInstance().getViewSize();
        mMainWidget->setSize(std::min(mDefaultSize.width, view.width - 2 * WINDOW_PADDING),
            std::min(mDefaultSize.height, view.height - 2 * WINDOW_PADDING));
        placeLists();
        center();
        if (!isVisible())
            setVisible(true);
        MyGUI::LayerManager::getInstance().upLayerItem(mMainWidget);
        MWBase::Environment::get().getWindowManager()->setKeyFocusWidget(mCloseButton);
    }

    void ServerDetailsWindow::show(const ServerDetails& details, int playerCount, bool modsKnown)
    {
        mName->setCaption(MyGUI::TextIterator::toTagsString(details.name));
        // the description and the web addresses leave the rules
        const SortedServerRules sorted = sortServerRules(details.rules);
        // text as written by the server (no MyGUI colour tags)
        mDescription->setOnlyText(details.description.empty() ? sorted.description : details.description);
        mDescription->setVScrollPosition(0);
        mAddress->setCaption(MyGUI::TextIterator::toTagsString(mAddr));
        std::string version = details.version.empty() ? tr("Unknown") : details.version;
        if (details.protocol >= 0 && !details.version.empty())
            version += tr("VersionProtocol", { { "protocol", std::to_string(details.protocol) } });
        mVersion->setCaption(MyGUI::TextIterator::toTagsString(version));
        mMode->setCaption(MyGUI::TextIterator::toTagsString(details.gameMode));
        mPlayers->setCaption(std::to_string(playerCount) + " / " + std::to_string(details.maxPlayers));
        mPassword->setCaption(details.version.empty() ? tr("Unknown") : (details.passworded ? tr("Yes") : tr("No")));
        mPlayerList->removeAllItems();
        for (const std::string& player : details.players)
            mPlayerList->addItem(MyGUI::TextIterator::toTagsString(player));
        mRuleList->removeAllItems();
        for (const auto& rule : sorted.rules)
            mRuleList->addItem(MyGUI::TextIterator::toTagsString(rule.first + ": " + rule.second));
        mLinks->setLinks(sorted.links);
        mLanguage->setCaption(languageText(sorted.language));
        // a server without our required mods (TES3MP 0.8.1): its content files, from the server list
        const bool contentFiles = !modsKnown && !details.mods.empty();
        mModLabel->setCaption(MyGUI::TextIterator::toTagsString(tr(contentFiles ? "DetailsContentFiles" : "DetailsMods")));
        mModded->setCaption(modsKnown || contentFiles ? moddedText(details.mods.size()) : tr("Unknown"));
        mMods = modsKnown || contentFiles ? details.mods : std::vector<ServerDetails::Mod>();
        std::vector<ModRow> rows;
        for (const ServerDetails::Mod& mod : mMods)
            rows.push_back({ mod.name, mod.version, std::string(), mod.link, mod.type });
        setModRows(*mModList, rows, false);
        placeLists();
    }

    void ServerDetailsWindow::close()
    {
        mConfirm->close();
        mState = State::Closed;
        mQuery.reset(); // a query still running ends alone, its answer dropped
        if (isVisible())
            setVisible(false);
    }

    bool ServerDetailsWindow::exit()
    {
        mConfirm->close();
        mState = State::Closed;
        mQuery.reset();
        return true; // hidden by the window manager
    }

    void ServerDetailsWindow::onCloseClicked(MyGUI::Widget* /*sender*/)
    {
        close();
    }

    void ServerDetailsWindow::onFrame(float duration)
    {
        WindowModal::onFrame(duration);
        if (mQuery && mQuery->done)
        {
            std::shared_ptr<ServerDetailsQuery> query = std::move(mQuery);
            if (query->answered)
            {
                ServerDetails details;
                {
                    std::lock_guard<std::mutex> lock(query->mutex);
                    details = query->details;
                }
                mState = State::Answered;
                show(details, static_cast<int>(details.players.size()), true);
                mStatus->setCaption(tr("DetailsFromServer"));
                LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(),
                    "Server details: %s answered, %u player(s), %u rule(s), %u mod(s)", mAddr.c_str(),
                    (unsigned)details.players.size(), (unsigned)details.rules.size(), (unsigned)details.mods.size());
            }
            else
            {
                mState = State::List;
                mStatus->setCaption(tr("DetailsSilent"));
                LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "Server details: no answer from %s", mAddr.c_str());
            }
        }
        if (mFrameOwner)
            mFrameOwner(duration); // the browser goes on behind this window
    }

    std::string ServerDetailsWindow::describe() const
    {
        if (mState == State::Closed)
            return "details=closed";
        std::ostringstream out;
        out << "details=" << stateName(mState) << " detailsaddr=" << mAddr << " detailsname=\""
            << mName->getCaption().asUTF8() << "\" detailsversion=\"" << mVersion->getCaption().asUTF8()
            << "\" detailsmode=\"" << mMode->getCaption().asUTF8() << "\" detailsplayers=\""
            << mPlayers->getCaption().asUTF8() << "\" detailspassword=" << mPassword->getCaption().asUTF8()
            << " detailsdescription=\"" << oneLine(mDescription->getOnlyText().asUTF8()) << "\" detailsnames=\"";
        for (size_t i = 0; i < mPlayerList->getItemCount(); ++i)
            out << (i ? "," : "") << MyGUI::TextIterator::getOnlyText(mPlayerList->getItemNameAt(i)).asUTF8();
        out << "\" detailsrules=\"";
        for (size_t i = 0; i < mRuleList->getItemCount(); ++i)
            out << (i ? ";" : "") << MyGUI::TextIterator::getOnlyText(mRuleList->getItemNameAt(i)).asUTF8();
        out << "\" detailsmodded=\"" << mModded->getCaption().asUTF8() << "\" detailsmods=\"";
        // mods as shown (sorted): name/version/link, and the headers
        for (size_t i = 0; i < mModList->getRowCount(); ++i)
        {
            const Tes3mpRowList::Row& row = mModList->getRow(i);
            const size_t index = static_cast<size_t>(std::atoi(row.key.c_str()));
            out << (i ? ";" : "") << (row.cells.empty() ? "" : row.cells[0].text) << "/"
                << (row.cells.size() > 2 ? row.cells[2].text : "") << "/"
                << (index < mMods.size() && !mMods[index].link.empty() ? mMods[index].link : "-");
        }
        out << "\" detailsmodheaders=\"" << mModList->describeHeaders() << "\"";
        if (mConfirm->isOpen())
            out << " detailsquestion=\"" << oneLine(mConfirm->getOptions().message) << "\"";
        out << " detailsstatus=\"" << mStatus->getCaption().asUTF8() << "\"";
        // window size and the two lists (left+width x height)
        out << " detailssize=" << mMainWidget->getWidth() << "x" << mMainWidget->getHeight() << " detailslists="
            << mPlayerList->getLeft() << "+" << mPlayerList->getWidth() << "x" << mPlayerList->getHeight() << ","
            << mRuleList->getLeft() << "+" << mRuleList->getWidth() << "x" << mRuleList->getHeight();
        // share of the players list in percent, and the rules list reaching the right margin
        const int both = mPlayerList->getWidth() + mRuleList->getWidth();
        out << " detailsratio=" << (both > 0 ? mPlayerList->getWidth() * 100 / both : 0) << " detailsfit="
            << (mRuleList->getRight() == mRuleList->getParent()->getWidth() - 8 ? 1 : 0);
        // the mods' title, the links, the lists under the links and the mods list over the bottom row
        out << " detailsmodlabel=\"" << mModLabel->getCaption().asUTF8() << "\" detailslinks=" << mLinks->describe()
            << " detailslinksclear=" << (mLinks->bottom() <= mPlayerLabel->getTop() ? 1 : 0)
            << " detailsmodsclear=" << (mModList->getBottom() <= mCloseButton->getTop() ? 1 : 0)
            << " detailslanguage=\"" << mLanguage->getCaption().asUTF8() << "\" detailsmodtypes=\"";
        for (size_t i = 0; i < mModList->getRowCount(); ++i)
            out << (i ? ";" : "") << mModList->getRow(i).cells[1].text;
        out << "\"";
        return out.str();
    }
}
