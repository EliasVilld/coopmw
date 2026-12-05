#include "ServerDetailsWindow.hpp"

#include <algorithm>
#include <sstream>
#include <thread>

#include <MyGUI_LayerManager.h>
#include <MyGUI_TextIterator.h>

#include <components/openmw-mp/TimedLog.hpp>

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwbase/windowmanager.hpp"

#include "../ClientExtension.hpp"
#include "../MasterQuery.hpp"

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
        getWidget(mPlayerList, "PlayerList");
        getWidget(mRuleList, "RuleList");
        getWidget(mStatus, "Status");
        getWidget(mCloseButton, "CloseButton");
        mCloseButton->eventMouseButtonClick += MyGUI::newDelegate(this, &ServerDetailsWindow::onCloseClicked);
    }

    void ServerDetailsWindow::open(
        const std::string& addr, const ServerDetails& known, int playerCount, bool answersPings)
    {
        mAddr = addr;
        mPlayerCount = playerCount;
        show(known, playerCount);

        const std::size_t colon = addr.rfind(':');
        const int port = colon == std::string::npos ? 0 : std::atoi(addr.c_str() + colon + 1);
        if (answersPings && colon != std::string::npos && port > 0 && port <= 65535)
        {
            mState = State::Asking;
            mStatus->setCaption("Asking the server...");
            // the thread owns a share of the state, never the window
            std::shared_ptr<ServerDetailsQuery> query = std::make_shared<ServerDetailsQuery>();
            mQuery = query;
            const std::string host = addr.substr(0, colon);
            LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "Server details: asking %s", addr.c_str());
            std::thread([query, host, port]() {
                ServerDetails details;
                const bool answered = MasterQuery::queryDetails(host, static_cast<unsigned short>(port), details);
                {
                    std::lock_guard<std::mutex> lock(query->mutex);
                    query->details = std::move(details);
                }
                query->answered = answered;
                query->done = true;
            }).detach();
        }
        else
        {
            mQuery.reset();
            mState = State::List;
            mStatus->setCaption("Details given by the server list.");
        }

        center();
        if (!isVisible())
            setVisible(true);
        MyGUI::LayerManager::getInstance().upLayerItem(mMainWidget);
        MWBase::Environment::get().getWindowManager()->setKeyFocusWidget(mCloseButton);
    }

    void ServerDetailsWindow::show(const ServerDetails& details, int playerCount)
    {
        mName->setCaption(MyGUI::TextIterator::toTagsString(details.name));
        // text as written by the server (no MyGUI colour tags)
        mDescription->setOnlyText(details.description);
        mDescription->setVScrollPosition(0);
        mAddress->setCaption(mAddr);
        std::string version = details.version.empty() ? "unknown" : "TES3MP " + details.version;
        if (details.protocol >= 0 && !details.version.empty())
            version += ", protocol " + std::to_string(details.protocol);
        mVersion->setCaption(version);
        mMode->setCaption(MyGUI::TextIterator::toTagsString(details.gameMode));
        mPlayers->setCaption(std::to_string(playerCount) + " / " + std::to_string(details.maxPlayers));
        mPassword->setCaption(details.version.empty() ? "unknown" : (details.passworded ? "yes" : "no"));
        mPlayerList->removeAllItems();
        for (const std::string& player : details.players)
            mPlayerList->addItem(MyGUI::TextIterator::toTagsString(player));
        mRuleList->removeAllItems();
        for (const auto& rule : details.rules)
            mRuleList->addItem(MyGUI::TextIterator::toTagsString(rule.first + ": " + rule.second));
    }

    void ServerDetailsWindow::close()
    {
        mState = State::Closed;
        mQuery.reset(); // a query still running ends alone, its answer dropped
        if (isVisible())
            setVisible(false);
    }

    bool ServerDetailsWindow::exit()
    {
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
                show(details, static_cast<int>(details.players.size()));
                mStatus->setCaption("Details given by the server.");
                LOG_MESSAGE_SIMPLE(ClientExtension::traceLevel(), "Server details: %s answered, %u player(s), %u rule(s)",
                    mAddr.c_str(), (unsigned)details.players.size(), (unsigned)details.rules.size());
            }
            else
            {
                mState = State::List;
                mStatus->setCaption("The server did not answer: details given by the server list.");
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
        out << "\" detailsstatus=\"" << mStatus->getCaption().asUTF8() << "\"";
        return out.str();
    }
}
