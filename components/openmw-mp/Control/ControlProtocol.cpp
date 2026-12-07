#include "ControlProtocol.hpp"

#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>

#include <algorithm>
#include <fstream>
#include <random>
#include <sstream>
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>

#include <sddl.h>
#endif

namespace mwmp::control
{
    namespace
    {
        // One object, without objects or arrays in it
        bool isFlatObject(const std::string& line)
        {
            int objects = 0;
            bool inText = false;
            for (std::size_t i = 0; i < line.size(); ++i)
            {
                if (inText && line[i] == '\\')
                    ++i;
                else if (line[i] == '"')
                    inText = !inText;
                else if (!inText && line[i] == '{')
                    ++objects;
                else if (!inText && line[i] == '[')
                    return false;
            }
            return objects == 1;
        }

        std::optional<boost::property_tree::ptree> parse(const std::string& line)
        {
            // The parser is recursive, and no message has nested values
            if (line.size() > maxLineLength || !isFlatObject(line))
                return std::nullopt;
            try
            {
                std::istringstream stream(line);
                boost::property_tree::ptree tree;
                boost::property_tree::read_json(stream, tree);
                return tree;
            }
            catch (const std::exception&)
            {
                return std::nullopt;
            }
        }

        // Creates the empty file, readable by its owner only
        void createPrivateFile(const std::filesystem::path& file)
        {
#ifdef _WIN32
            PSECURITY_DESCRIPTOR descriptor = nullptr;
            // Full access for the owner and the system, nothing inherited from the folder
            if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
                    L"D:P(A;;FA;;;OW)(A;;FA;;;SY)", SDDL_REVISION_1, &descriptor, nullptr))
                throw std::runtime_error("cannot restrict the access to the control file");
            SECURITY_ATTRIBUTES attributes{ sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE };
            const HANDLE handle = CreateFileW(
                file.c_str(), GENERIC_WRITE, 0, &attributes, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            LocalFree(descriptor);
            if (handle == INVALID_HANDLE_VALUE)
                throw std::runtime_error("cannot create the control file");
            CloseHandle(handle);
#else
            if (!std::ofstream(file))
                throw std::runtime_error("cannot create the control file");
            std::filesystem::permissions(
                file, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
#endif
        }
    }

    std::string makeToken()
    {
        static constexpr char digits[] = "0123456789abcdef";
        std::random_device random;
        std::string token;
        for (int i = 0; i < 64; ++i)
            token += digits[random() % 16];
        return token;
    }

    bool sameToken(std::string_view left, std::string_view right)
    {
        if (left.size() != right.size() || left.empty())
            return false;
        unsigned char difference = 0;
        for (std::size_t i = 0; i < left.size(); ++i)
            difference |= static_cast<unsigned char>(left[i] ^ right[i]);
        return difference == 0;
    }

    std::optional<std::string> parseToken(const std::string& line)
    {
        if (const auto tree = parse(line))
            if (const auto token = tree->get_optional<std::string>("token"))
                return *token;
        return std::nullopt;
    }

    std::optional<Request> parseRequest(const std::string& line)
    {
        const auto tree = parse(line);
        if (!tree)
            return std::nullopt;
        const auto id = tree->get_optional<std::int64_t>("id");
        const auto command = tree->get_optional<std::string>("cmd");
        if (!id || !command || command->empty())
            return std::nullopt;
        Request request{ *id, *command, {} };
        for (const auto& [name, value] : *tree)
            if (name != "id" && name != "cmd")
                request.arguments[name] = value.data();
        return request;
    }

    std::string quote(std::string_view text)
    {
        static constexpr char digits[] = "0123456789abcdef";
        std::string result = "\"";
        for (const char c : text)
        {
            const unsigned char byte = static_cast<unsigned char>(c);
            if (c == '"' || c == '\\')
                result += { '\\', c };
            else if (byte < 0x20)
            {
                result += "\\u00";
                result += digits[byte >> 4];
                result += digits[byte & 15];
            }
            else
                result += c;
        }
        return result + '"';
    }

    std::string makeObject(const Arguments& values)
    {
        std::string result = "{";
        for (const auto& [name, value] : values)
            result += (result.size() > 1 ? ", " : "") + quote(name) + ": " + quote(value);
        return result + "}";
    }

    std::string makeRequest(const Request& request)
    {
        std::string result = "{\"id\": " + std::to_string(request.id) + ", \"cmd\": " + quote(request.command);
        for (const auto& [name, value] : request.arguments)
            result += ", " + quote(name) + ": " + quote(value);
        return result + "}";
    }

    std::string makeTokenLine(std::string_view token)
    {
        return "{\"token\": " + quote(token) + "}";
    }

    std::string makeGreeting()
    {
        return "{\"ok\": true, \"protocol\": " + std::to_string(protocolVersion) + "}";
    }

    std::string makeResult(std::int64_t id, std::string_view result)
    {
        return "{\"id\": " + std::to_string(id) + ", \"ok\": true, \"result\": " + std::string(result) + "}";
    }

    std::string makeError(std::int64_t id, std::string_view error)
    {
        return "{\"id\": " + std::to_string(id) + ", \"ok\": false, \"error\": " + quote(error) + "}";
    }

    std::string makeEvent(std::string_view name)
    {
        return "{\"event\": " + quote(name) + "}";
    }

    std::uint16_t getDefaultPort(std::uint16_t gamePort)
    {
        return static_cast<std::uint16_t>(gamePort > 64535 ? gamePort - 1000 : gamePort + 1000);
    }

    std::filesystem::path getAccessFile(const std::filesystem::path& configFolder)
    {
        return configFolder / "control.token";
    }

    void writeAccess(const std::filesystem::path& file, const Access& access)
    {
        std::filesystem::remove(file);
        createPrivateFile(file);
        std::ofstream stream(file);
        stream << access.port << '\n' << access.token << '\n';
        stream.close();
        if (!stream)
            throw std::runtime_error("cannot write the control file");
    }

    std::optional<Access> readAccess(const std::filesystem::path& file)
    {
        std::ifstream stream(file);
        Access access;
        if (!(stream >> access.port >> access.token) || access.port == 0)
            return std::nullopt;
        return access;
    }
}
