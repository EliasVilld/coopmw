#ifndef OPENMW_VERSIONCHECK_HPP
#define OPENMW_VERSIONCHECK_HPP

#include <cstdint>
#include <cstdlib>
#include <string>

#include <BitStream.h>
#include <RakNetTypes.h>
#include <RakString.h>

#include "Version.hpp"

// Version check, since protocol 12. The client sends ID_MWNET_VERSION right after the connection is accepted,
// before ID_GAME_PREINIT. The server answers only a mismatch, with its own version, then closes the connection; both
// sides log a message giving the two versions.
//
// FROZEN FORMAT, the same in every version of ours, so that any two versions can still read each other's version:
// ID_MWNET_VERSION (255), RakString version, uint32_t protocol, RakString build hash
namespace mwmp
{
    namespace VersionCheck
    {
        constexpr unsigned char ID_MWNET_VERSION = 255;
        // The server tells why it refuses or closes a connection (wrong password...), then closes it.
        // FROZEN FORMAT too: ID_MWNET_REFUSED (254), RakString reason (English, shown to the player)
        constexpr unsigned char ID_MWNET_REFUSED = 254;

        struct Info
        {
            std::string version;
            uint32_t protocol = 0;
            std::string build;
        };

        // The test bench may claim another version (TES3MP_TEST_VERSION="<version>|<protocol>|<build>")
        inline Info own()
        {
            Info info{ TES3MP_VERSION, TES3MP_PROTO_VERSION, TES3MP_PROTOCOL_HASH };
            const char *test = std::getenv("TES3MP_TEST_VERSION");
            if (test != nullptr && *test != 0)
            {
                const std::string value = test;
                const std::size_t first = value.find('|');
                const std::size_t second = first == std::string::npos ? first : value.find('|', first + 1);
                if (second != std::string::npos)
                {
                    info.version = value.substr(0, first);
                    info.protocol = static_cast<uint32_t>(std::strtoul(value.c_str() + first + 1, nullptr, 10));
                    info.build = value.substr(second + 1);
                }
            }
            return info;
        }

        inline void write(RakNet::BitStream &bs, const Info &info)
        {
            bs.Write(ID_MWNET_VERSION);
            bs.Write(RakNet::RakString(info.version.c_str()));
            bs.Write(info.protocol);
            bs.Write(RakNet::RakString(info.build.c_str()));
        }

        inline bool read(const RakNet::Packet &packet, Info &info)
        {
            if (packet.length < 1 || packet.data[0] != ID_MWNET_VERSION)
                return false;
            RakNet::BitStream bs(packet.data + 1, packet.length - 1, false);
            RakNet::RakString version, build;
            if (!bs.Read(version) || !bs.Read(info.protocol) || !bs.Read(build))
                return false;
            info.version = version.C_String();
            info.build = build.C_String();
            return true;
        }

        // refusal text of a wrong server password; the client asks the password again when it reads it
        constexpr const char *REFUSAL_WRONG_PASSWORD = "Connection refused: wrong server password.";

        // why a player in the game is disconnected
        constexpr const char *REFUSAL_KICKED = "You have been kicked from this server.";
        constexpr const char *REFUSAL_BANNED = "You have been banned from this server.";
        constexpr const char *REFUSAL_STOPPING = "The server is stopping or restarting.";

        inline void writeRefusal(RakNet::BitStream &bs, const std::string &reason)
        {
            bs.Write(ID_MWNET_REFUSED);
            bs.Write(RakNet::RakString(reason.c_str()));
        }

        inline bool readRefusal(const RakNet::Packet &packet, std::string &reason)
        {
            if (packet.length < 1 || packet.data[0] != ID_MWNET_REFUSED)
                return false;
            RakNet::BitStream bs(packet.data + 1, packet.length - 1, false);
            RakNet::RakString text;
            if (!bs.Read(text))
                return false;
            reason = text.C_String();
            return true;
        }

        inline bool matches(const Info &a, const Info &b)
        {
            return a.version == b.version && a.protocol == b.protocol && a.build == b.build;
        }

        inline std::string describe(const Info &info)
        {
            return COOPMW_NAME " " + info.version + " (protocol " + std::to_string(info.protocol) + ", build " + info.build + ")";
        }
    }
}

#endif //OPENMW_VERSIONCHECK_HPP
