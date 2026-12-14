#ifndef OPENMW_SERVERDETAILS_HPP
#define OPENMW_SERVERDETAILS_HPP

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// Details of a server (players online, whole description, rules, required mods) asked by the server browser without a
// connection. The offline messages of RakNet stay under 400 bytes, so the details are cut into pages:
//   request: "TES3MP_DETAILS?|<page>"
//   answer:  "TES3MP_DETAILS|<generation>|<page>|<pages>|<chunk>"
// Both travel as ID_ADVERTISE_SYSTEM out-of-band messages. The generation is a hash of the whole details: pages
// of different generations are never put together (the details changed between two pages).
// Inside the assembled details every field is written "<length>:<bytes>"; the reader is bounded (lengths, counts,
// pages) and refuses anything malformed.
namespace mwmp
{
    struct ServerDetails
    {
        static constexpr std::size_t SERVER_NAME_MAX = 200;
        static constexpr std::size_t DESCRIPTION_MAX = 4000;
        static constexpr std::size_t VERSION_MAX = 32;
        static constexpr std::size_t GAME_MODE_MAX = 200;
        static constexpr std::size_t PLAYER_NAME_MAX = 64;
        static constexpr std::size_t PLAYERS_MAX = 128;
        static constexpr std::size_t RULE_KEY_MAX = 64;
        static constexpr std::size_t RULE_VALUE_MAX = 256;
        static constexpr std::size_t RULES_MAX = 32;
        static constexpr std::size_t MOD_NAME_MAX = 64;
        static constexpr std::size_t MOD_VERSION_MAX = 32;
        static constexpr std::size_t MOD_LINK_MAX = 256;
        static constexpr std::size_t MOD_TYPE_MAX = 48;
        static constexpr std::size_t MODS_MAX = 32; // all maximums together stay under PAGES_MAX * CHUNK_MAX

        static constexpr std::size_t CHUNK_MAX = 300;
        static constexpr unsigned PAGES_MAX = 128;

        // A mod every player must load (empty version: any)
        struct Mod
        {
            std::string name;
            std::string version;
            std::string link;
            std::string type; // of its files: "ESP + Lua"
            bool operator==(const Mod& other) const
            {
                return name == other.name && version == other.version && link == other.link && type == other.type;
            }
        };

        std::string version;
        int protocol = -1;
        std::string name;
        std::string description;
        std::string gameMode;
        int maxPlayers = 0;
        bool passworded = false;
        std::vector<std::string> players;
        std::vector<std::pair<std::string, std::string>> rules;
        std::vector<Mod> mods; // the required mods

        // whole details (fields cut to their maximum, on a UTF-8 character boundary)
        std::string write() const;
        // false when malformed or longer than a maximum; details left unchanged then
        bool read(const std::string& data);

        static std::string request(unsigned page);
        static bool readRequest(const std::string& message, unsigned& page);

        // answer for one page of the whole details; empty when the page does not exist
        static std::string page(const std::string& data, unsigned page);
        static bool readPage(const std::string& message, unsigned& generation, unsigned& page, unsigned& pages,
            std::string& chunk);

        static unsigned generation(const std::string& data);
        static unsigned pageCount(const std::string& data);
        static std::string cutUtf8(const std::string& text, std::size_t length);
    };
}

#endif // OPENMW_SERVERDETAILS_HPP
