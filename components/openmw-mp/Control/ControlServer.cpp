#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#endif
#include <boost/asio.hpp>

#include "ControlServer.hpp"

#include "ControlProtocol.hpp"

#include <algorithm>
#include <chrono>
#include <istream>
#include <vector>

namespace mwmp::control
{
    namespace
    {
        namespace asio = boost::asio;
        using asio::ip::tcp;
        using Clock = std::chrono::steady_clock;
        using ErrorCode = boost::system::error_code;

        constexpr std::size_t maxClients = 4;
        constexpr int maxFailures = 3;
        constexpr std::chrono::seconds failurePause(5);
        constexpr std::chrono::seconds signInTime(5);
    }

    struct ControlServer::Impl
    {
        struct Session : std::enable_shared_from_this<Session>
        {
            Session(Impl& server, tcp::socket socket)
                : mServer(server)
                , mSocket(std::move(socket))
                , mTimer(server.mContext)
                , mInput(maxLineLength)
            {
            }

            void start()
            {
                mTimer.expires_after(signInTime);
                mTimer.async_wait([self = shared_from_this()](ErrorCode error) {
                    if (!error && !self->mSignedIn)
                        self->close();
                });
                read();
            }

            void read()
            {
                // A line longer than the buffer is an error
                asio::async_read_until(
                    mSocket, mInput, '\n', [self = shared_from_this()](ErrorCode error, std::size_t) {
                        if (error)
                            return self->close();
                        std::istream stream(&self->mInput);
                        std::string line;
                        std::getline(stream, line);
                        self->handle(line);
                    });
            }

            void handle(const std::string& line)
            {
                if (!mSignedIn)
                {
                    const auto token = parseToken(line);
                    mSignedIn = mServer.signIn(token.value_or(std::string()));
                    if (mSignedIn)
                        mTimer.cancel();
                    write(mSignedIn ? makeGreeting() : makeError(0, "wrong token"), mSignedIn);
                    return;
                }

                const auto request = parseRequest(line);
                if (!request)
                    return write(makeError(0, "invalid request"), true);
                // What the handler would use may already be destroyed
                if (mServer.mClosed)
                    return write(makeError(request->id, "the server is stopping"), true);
                std::string answer;
                try
                {
                    answer = makeResult(request->id, mServer.mHandler(request->command));
                }
                catch (const std::exception& e)
                {
                    answer = makeError(request->id, e.what());
                }
                write(std::move(answer), true);
            }

            // The next line is only read once the answer is sent: a client that doesn't read fills no memory
            void write(std::string line, bool keepOpen)
            {
                mOutput = std::move(line) + '\n';
                asio::async_write(mSocket, asio::buffer(mOutput),
                    [self = shared_from_this(), keepOpen](ErrorCode error, std::size_t) {
                        if (error || !keepOpen)
                            return self->close();
                        self->read();
                    });
            }

            void close()
            {
                ErrorCode ignored;
                mTimer.cancel();
                mSocket.shutdown(tcp::socket::shutdown_both, ignored);
                mSocket.close(ignored);
                std::erase(mServer.mSessions, shared_from_this());
            }

            Impl& mServer;
            tcp::socket mSocket;
            asio::steady_timer mTimer;
            asio::streambuf mInput;
            std::string mOutput;
            bool mSignedIn = false;
        };

        Impl(std::uint16_t port, std::string token, Handler handler, Logger logger)
            : mAcceptor(mContext)
            , mToken(std::move(token))
            , mHandler(std::move(handler))
            , mLogger(std::move(logger))
        {
            const tcp::endpoint endpoint(asio::ip::address_v4::loopback(), port);
            mAcceptor.open(endpoint.protocol());
#ifdef _WIN32
            // No other program may listen on the same port
            mAcceptor.set_option(asio::detail::socket_option::boolean<SOL_SOCKET, SO_EXCLUSIVEADDRUSE>(true));
#else
            mAcceptor.set_option(tcp::acceptor::reuse_address(true));
#endif
            mAcceptor.bind(endpoint);
            mAcceptor.listen();
            accept();
        }

        void accept()
        {
            mAcceptor.async_accept([this](ErrorCode error, tcp::socket socket) {
                if (error == asio::error::operation_aborted)
                    return;
                ErrorCode addressError;
                if (!error && mSessions.size() < maxClients && Clock::now() >= mPausedUntil
                    && socket.remote_endpoint(addressError).address().is_loopback() && !addressError)
                {
                    mSessions.push_back(std::make_shared<Session>(*this, std::move(socket)));
                    mSessions.back()->start();
                }
                accept();
            });
        }

        bool signIn(const std::string& token)
        {
            // Connections opened before the pause don't escape it
            if (Clock::now() >= mPausedUntil && sameToken(token, mToken))
            {
                mFailures = 0;
                return true;
            }
            mLogger("Control channel: client refused, wrong token");
            if (++mFailures >= maxFailures)
            {
                mFailures = 0;
                mPausedUntil = Clock::now() + failurePause;
            }
            return false;
        }

        asio::io_context mContext;
        tcp::acceptor mAcceptor;
        std::vector<std::shared_ptr<Session>> mSessions;
        std::string mToken;
        Handler mHandler;
        Logger mLogger;
        bool mClosed = false;
        int mFailures = 0;
        Clock::time_point mPausedUntil{};
    };

    ControlServer::ControlServer(std::uint16_t port, std::string token, Handler handler, Logger logger)
        : mImpl(std::make_shared<Impl>(port, std::move(token), std::move(handler), std::move(logger)))
    {
    }

    ControlServer::~ControlServer()
    {
        close();
        for (const auto& session : std::vector(mImpl->mSessions))
            session->close();
        // The sessions kept by their pending operations refer to the server
        ErrorCode ignored;
        mImpl->mAcceptor.close(ignored);
        poll();
    }

    std::uint16_t ControlServer::getPort() const
    {
        return mImpl->mAcceptor.local_endpoint().port();
    }

    void ControlServer::poll()
    {
        // Bounded, so that clients never hold up the game
        for (int i = 0; i < 32 && mImpl->mContext.poll_one() > 0; ++i)
        {
        }
    }

    void ControlServer::close()
    {
        mImpl->mClosed = true;
    }

    void ControlServer::announceStopped()
    {
        close();
        poll(); // the answer to the request that stops the server, if it isn't entirely sent
        for (const auto& session : mImpl->mSessions)
        {
            if (!session->mSignedIn)
                continue;
            ErrorCode ignored;
            session->mSocket.non_blocking(true, ignored);
            session->mSocket.write_some(asio::buffer(makeEvent("stopped") + '\n'), ignored);
        }
    }
}
