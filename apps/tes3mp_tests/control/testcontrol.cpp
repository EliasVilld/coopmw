#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#endif
#include <utility> // Boost 1.74's asio uses std::exchange without including it
#include <boost/asio.hpp>

#include <components/openmw-mp/Control/ControlProtocol.hpp>
#include <components/openmw-mp/Control/ControlServer.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
    namespace asio = boost::asio;
    namespace control = mwmp::control;
    using asio::ip::tcp;
    using namespace std::chrono_literals;

    TEST(ControlProtocolTest, tokensAreLongAndDifferent)
    {
        const std::string token = control::makeToken();
        EXPECT_EQ(token.size(), 64u);
        EXPECT_EQ(token.find_first_not_of("0123456789abcdef"), std::string::npos);
        EXPECT_NE(token, control::makeToken());
    }

    TEST(ControlProtocolTest, sameToken)
    {
        EXPECT_TRUE(control::sameToken("abc", "abc"));
        EXPECT_FALSE(control::sameToken("abc", "abd"));
        EXPECT_FALSE(control::sameToken("abc", "ab"));
        EXPECT_FALSE(control::sameToken("", ""));
    }

    TEST(ControlProtocolTest, parsesRequest)
    {
        const auto request = control::parseRequest(R"({"id": 7, "cmd": "status"})");
        ASSERT_TRUE(request);
        EXPECT_EQ(request->id, 7);
        EXPECT_EQ(request->command, "status");
        EXPECT_TRUE(request->arguments.empty());
    }

    TEST(ControlProtocolTest, requestKeepsItsArguments)
    {
        const control::Request sent{ 3, "say", { { "text", "a {b} [c] \"d\" \\ \xC3\xA9\n" }, { "x.y", "" } } };
        const auto request = control::parseRequest(control::makeRequest(sent));
        ASSERT_TRUE(request);
        EXPECT_EQ(request->id, 3);
        EXPECT_EQ(request->command, "say");
        EXPECT_EQ(request->arguments, sent.arguments);
    }

    TEST(ControlProtocolTest, refusesInvalidRequests)
    {
        for (const std::string line : { "", "status", "{", "{}", R"({"id": 1})", R"({"cmd": "status"})",
                 R"({"id": "x", "cmd": "status"})", R"({"id": 1, "cmd": ""})", R"({"id": 1, "cmd": {"a": 1}})",
                 R"([{"id": 1, "cmd": "status"}])", "POST / HTTP/1.1" })
            EXPECT_FALSE(control::parseRequest(line)) << line;
        EXPECT_FALSE(control::parseRequest(std::string(4000, '[')));
        const std::string tooLong = "{\"id\": 1, \"cmd\": \"" + std::string(5000, 'a') + "\"}";
        EXPECT_FALSE(control::parseRequest(tooLong));
    }

    TEST(ControlProtocolTest, quotesText)
    {
        const std::string expected = "\"a\\\"b\\\\c\\u000a\"";
        EXPECT_EQ(control::quote("a\"b\\c\n"), expected);
    }

    TEST(ControlProtocolTest, defaultPort)
    {
        EXPECT_EQ(control::getDefaultPort(25565), 26565);
        EXPECT_EQ(control::getDefaultPort(65000), 64000);
    }

    TEST(ControlProtocolTest, accessFile)
    {
        const std::filesystem::path file = std::filesystem::temp_directory_path() / "tes3mp-test-control.token";
        std::filesystem::remove(file);
        EXPECT_FALSE(control::readAccess(file));
        control::writeAccess(file, { 1234, "first" });
        control::writeAccess(file, { 26565, "second" });
        const auto access = control::readAccess(file);
        ASSERT_TRUE(access);
        EXPECT_EQ(access->port, 26565);
        EXPECT_EQ(access->token, "second");
        std::filesystem::remove(file);
    }

    struct ControlServerTest : testing::Test
    {
        std::vector<std::string> mCommands;
        std::string mLog;
        std::unique_ptr<control::ControlServer> mServer = std::make_unique<control::ControlServer>(
            static_cast<std::uint16_t>(0), "secret",
            [this](const control::Request& request) -> std::string {
                mCommands.push_back(request.command);
                if (request.command == "fail")
                    throw std::runtime_error("failed");
                return "true";
            },
            [this](const std::string& message) { mLog += message; });
        asio::io_context mContext;

        tcp::socket connect()
        {
            tcp::socket socket(mContext);
            socket.connect({ asio::ip::address_v4::loopback(), mServer->getPort() });
            socket.non_blocking(true);
            return socket;
        }

        // What the server sends until a line is complete or the connection is closed
        std::string receive(tcp::socket& socket, std::chrono::milliseconds time = 2s)
        {
            std::string result;
            const auto end = std::chrono::steady_clock::now() + time;
            while (std::chrono::steady_clock::now() < end)
            {
                if (mServer)
                    mServer->poll();
                char c;
                boost::system::error_code error;
                if (socket.read_some(asio::buffer(&c, 1), error) == 1)
                {
                    if (c == '\n')
                        return result;
                    result += c;
                }
                else if (error != asio::error::would_block)
                    return result + "<closed>";
                else
                    std::this_thread::sleep_for(1ms);
            }
            return result + "<nothing>";
        }

        std::string exchange(tcp::socket& socket, const std::string& line)
        {
            boost::system::error_code ignored;
            socket.write_some(asio::buffer(line + "\n"), ignored);
            return receive(socket);
        }

        tcp::socket signIn()
        {
            tcp::socket socket = connect();
            EXPECT_EQ(exchange(socket, R"({"token": "secret"})"), control::makeGreeting());
            return socket;
        }
    };

    TEST_F(ControlServerTest, answersRequests)
    {
        tcp::socket socket = signIn();
        EXPECT_EQ(exchange(socket, R"({"id": 1, "cmd": "status"})"), control::makeResult(1, "true"));
        EXPECT_EQ(exchange(socket, R"({"id": 2, "cmd": "fail"})"), control::makeError(2, "failed"));
        EXPECT_EQ(exchange(socket, "nonsense"), control::makeError(0, "invalid request"));
        EXPECT_EQ(exchange(socket, R"({"id": 3, "cmd": "status"})"), control::makeResult(3, "true"));
        EXPECT_EQ(mCommands, (std::vector<std::string>{ "status", "fail", "status" }));
    }

    TEST_F(ControlServerTest, answersRequestsSentTogether)
    {
        tcp::socket socket = signIn();
        EXPECT_EQ(exchange(socket, "{\"id\": 1, \"cmd\": \"a\"}\n{\"id\": 2, \"cmd\": \"b\"}"),
            control::makeResult(1, "true"));
        EXPECT_EQ(receive(socket), control::makeResult(2, "true"));
    }

    TEST_F(ControlServerTest, refusesWrongTokenWithoutLoggingIt)
    {
        tcp::socket socket = connect();
        EXPECT_NE(exchange(socket, R"({"token": "guessed"})").find("wrong token"), std::string::npos);
        EXPECT_EQ(receive(socket), "<closed>");
        EXPECT_FALSE(mLog.empty());
        EXPECT_EQ(mLog.find("guessed"), std::string::npos);
        EXPECT_EQ(mLog.find("secret"), std::string::npos);
    }

    TEST_F(ControlServerTest, refusesCommandBeforeToken)
    {
        tcp::socket socket = connect();
        exchange(socket, R"({"id": 1, "cmd": "stop"})");
        EXPECT_TRUE(mCommands.empty());
    }

    TEST_F(ControlServerTest, pausesAfterThreeWrongTokens)
    {
        tcp::socket early = connect();
        for (int i = 0; i < 3; ++i)
        {
            tcp::socket socket = connect();
            exchange(socket, R"({"token": "guessed"})");
        }
        // Even with the right token, whether the connection is new or was opened before
        tcp::socket late = connect();
        EXPECT_EQ(exchange(late, R"({"token": "secret"})"), "<closed>");
        EXPECT_NE(exchange(early, R"({"token": "secret"})"), control::makeGreeting());
    }

    TEST_F(ControlServerTest, closesOnTooLongLine)
    {
        tcp::socket socket = signIn();
        EXPECT_EQ(exchange(socket, std::string(control::maxLineLength + 1, 'a')), "<closed>");
        EXPECT_TRUE(mCommands.empty());
    }

    TEST_F(ControlServerTest, limitsConnections)
    {
        std::vector<tcp::socket> sockets;
        for (int i = 0; i < 4; ++i)
            sockets.push_back(signIn());
        tcp::socket socket = connect();
        EXPECT_EQ(receive(socket), "<closed>");
        sockets.pop_back();
        for (int i = 0; i < 20; ++i)
        {
            mServer->poll();
            std::this_thread::sleep_for(1ms);
        }
        signIn();
    }

    TEST_F(ControlServerTest, closesSilentConnection)
    {
        tcp::socket socket = connect();
        EXPECT_EQ(receive(socket, 7s), "<closed>");
    }

    TEST_F(ControlServerTest, announcesStopToSignedInClientsOnly)
    {
        tcp::socket signedIn = signIn();
        tcp::socket stranger = connect();
        EXPECT_EQ(receive(stranger, 50ms), "<nothing>");
        mServer->announceStopped();
        mServer.reset();
        EXPECT_EQ(receive(signedIn), control::makeEvent("stopped"));
        EXPECT_EQ(receive(stranger), "<closed>");
    }

    TEST_F(ControlServerTest, refusesRequestsOnceClosed)
    {
        tcp::socket socket = signIn();
        // Received, but not read yet when the server starts to stop
        socket.write_some(asio::buffer(std::string("{\"id\": 1, \"cmd\": \"status\"}\n")));
        std::this_thread::sleep_for(50ms);
        mServer->close();
        EXPECT_EQ(receive(socket), control::makeError(1, "the server is stopping"));
        socket.write_some(asio::buffer(std::string("{\"id\": 2, \"cmd\": \"stop\"}\n")));
        std::this_thread::sleep_for(50ms);
        mServer->announceStopped();
        mServer.reset();
        EXPECT_TRUE(mCommands.empty());
    }

    TEST_F(ControlServerTest, handlesNoRequestWhenDestroyed)
    {
        tcp::socket socket = signIn();
        socket.write_some(asio::buffer(std::string("{\"id\": 1, \"cmd\": \"status\"}\n")));
        std::this_thread::sleep_for(50ms);
        mServer.reset();
        EXPECT_TRUE(mCommands.empty());
    }

    TEST_F(ControlServerTest, sendsEventsToSignedInClientsOnly)
    {
        tcp::socket signedIn = signIn();
        tcp::socket stranger = connect();
        EXPECT_EQ(receive(stranger, 50ms), "<nothing>");
        mServer->sendEvent("first");
        mServer->sendEvent("second");
        EXPECT_EQ(receive(signedIn), "first");
        EXPECT_EQ(receive(signedIn), "second");
        EXPECT_EQ(exchange(signedIn, R"({"id": 1, "cmd": "status"})"), control::makeResult(1, "true"));
        EXPECT_EQ(receive(stranger, 50ms), "<nothing>");
    }

    TEST_F(ControlServerTest, closesClientThatReadsNoEvent)
    {
        tcp::socket socket = signIn();
        for (int i = 0; i < 300; ++i)
            mServer->sendEvent(std::string(1000, 'a'));
        std::string received;
        for (int i = 0; i < 400 && received != "<closed>"; ++i)
            received = receive(socket);
        EXPECT_EQ(received.substr(received.size() - 8), "<closed>");
    }

    TEST_F(ControlServerTest, portIsTaken)
    {
        EXPECT_ANY_THROW(control::ControlServer(mServer->getPort(), "other", {}, {}));
    }
}
