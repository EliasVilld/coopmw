#ifndef OPENMW_VERSION_HPP
#define OPENMW_VERSION_HPP

// Name of the project, as players see it. Folders, executables, the network and the Lua API keep TES3MP's names
#define COOPMW_NAME "CoopMW"

// Our own protocol, no longer compatible with TES3MP 0.8.1 (protocol 10; 11 was used by an earlier branch).
// A client and a server join only when version, protocol and build hash all match (VersionCheck.hpp).
#define TES3MP_VERSION "0.9.0"
#define TES3MP_PROTO_VERSION 19 // 13: ID_COOP_CHANNEL; 14: the server keeps the timestamp of active spell instances;
                               // 15: name and intent in the handshake, ID_SYSTEM_SIGN_IN;
                               // 16: Lua content files and required mods in ID_GAME_PREINIT;
                               // 17: source of a change (game, Lua, required or other mod) in the spellbook,
                               //     attribute, skill, level and client global packets;
                               // 18: version of a required mod in ID_GAME_PREINIT, required mods in the details
                               // 19: equipment flag and slot of an active spell in ID_PLAYER_SPELLS_ACTIVE
#define TES3MP_PROTOCOL_HASH "mwnet-coop-p19"

// RakNet connection password: fixed for every version of ours, never to change. It only keeps out TES3MP 0.8.1 and
// other programs; our versions are told apart by the version packet (VersionCheck.hpp), which gives a clear message
#define TES3MP_CONNECTION_PASSWORD "MWNet-Coop"

// The server answers unconnected pings with "TES3MP|<version>|<protocol>" (server browser)
#define TES3MP_STRINGIFY_VALUE(x) #x
#define TES3MP_STRINGIFY(x) TES3MP_STRINGIFY_VALUE(x)
#define TES3MP_PING_RESPONSE "TES3MP|" TES3MP_VERSION "|" TES3MP_STRINGIFY(TES3MP_PROTO_VERSION)

#define TES3MP_DEFAULT_PASSW "blankpassword"
#define TES3MP_MASTERSERVER_PASSW "12345"


#endif //OPENMW_VERSION_HPP
