#ifndef OPENMW_COMPONENTS_OPENMWMP_DATAFILESCOMPARISON_HPP
#define OPENMW_COMPONENTS_OPENMWMP_DATAFILESCOMPARISON_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "RequiredMods.hpp"

namespace mwmp
{
    // The files of a player against the server's lists, line by line: the data files (.esm, .esp...) in the server's
    // load order, then the required files out of that order (Lua mods): what the player has to load, and where. Files
    // are named as OpenMW loads them (case ignored); each comes with the CRC32 values accepted (server: none means any
    // version) or the player's own CRC32 first
    struct DataFileLine
    {
        enum class State : uint8_t
        {
            Loaded,    // same file, accepted version, in the server's order
            Missing,   // in the server's list, not loaded by the player
            Different, // loaded by both, a version the server does not accept
            Misplaced, // same file and version, loaded in another order than the server's
            Extra      // loaded by the player, not in the server's list
        };
        State state;
        std::string file;            // as the server names it (the player's name for an extra file)
        std::size_t serverPlace = 0; // 1-based place in the server's list, 0: not in it
        std::size_t ownPlace = 0;    // 1-based place in the player's list, 0: not loaded or no place (Lua mod)
        std::size_t mod = SIZE_MAX;  // index of the required mod that names this file, SIZE_MAX: none
    };

    using DataFileHashes = std::vector<std::pair<std::string, std::vector<uint32_t>>>;

    // The places (in another list) whose longest increasing run, in the given order, stays where it is: true for
    // these; the others are the fewest to move. Equal runs: the one ending last wins
    std::vector<bool> longestIncreasing(const std::vector<std::size_t>& places);

    // The server's files first, in its order, then the player's extra files in the player's order, then the files of
    // the required mods in neither list, in the order of the mods. The files to move are the fewest that put the others
    // in the server's order (an extra or missing file moves nothing else)
    std::vector<DataFileLine> compareDataFiles(const DataFileHashes& own, const DataFileHashes& server,
        const RequiredModList& requiredMods = {}, const std::vector<LoadedFile>& ownLuaFiles = {});

    // True when the player loads exactly the server's files, in its order, and the required Lua mods
    bool dataFilesMatch(const std::vector<DataFileLine>& lines);
}

#endif
