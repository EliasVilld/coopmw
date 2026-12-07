#ifndef OPENMW_CONTROLPROTOCOL_HPP
#define OPENMW_CONTROLPROTOCOL_HPP

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>

// Control channel of the server, for the host's tools: JSON objects, one per line, over TCP on 127.0.0.1.
// The client first sends {"token": "..."}, answered by {"ok": true, "protocol": n}, then requests {"id": n, "cmd": "..."}
// with the arguments of the command as other text values, answered by {"id": n, "ok": true, "result": ...} or {"id": n, "ok": false, "error": "..."}. The server
// also sends events, {"event": "..."} with their values, at any time; the last is "stopped", once everything is saved.
namespace mwmp::control
{
    constexpr int protocolVersion = 1;
    constexpr std::size_t maxLineLength = 4096;

    using Arguments = std::map<std::string, std::string>;

    struct Request
    {
        std::int64_t id = 0;
        std::string command;
        Arguments arguments;
    };

    // Port and token of a running server, in a file that only the user running it can read
    struct Access
    {
        std::uint16_t port = 0;
        std::string token;
    };

    // 32 random bytes, in hexadecimal
    std::string makeToken();

    // Takes as long wherever the first difference is
    bool sameToken(std::string_view left, std::string_view right);

    std::optional<std::string> parseToken(const std::string& line);
    std::optional<Request> parseRequest(const std::string& line);

    // JSON string, quotes included
    std::string quote(std::string_view text);
    // JSON object of texts
    std::string makeObject(const Arguments& values);

    // Lines, without their end; result is JSON
    std::string makeTokenLine(std::string_view token);
    std::string makeGreeting();
    std::string makeRequest(const Request& request);
    std::string makeResult(std::int64_t id, std::string_view result);
    std::string makeError(std::int64_t id, std::string_view error);
    std::string makeEvent(std::string_view name);

    std::uint16_t getDefaultPort(std::uint16_t gamePort);

    std::filesystem::path getAccessFile(const std::filesystem::path& configFolder);
    // Replaces the file; throws if it cannot be written
    void writeAccess(const std::filesystem::path& file, const Access& access);
    std::optional<Access> readAccess(const std::filesystem::path& file);
}

#endif
