#ifndef OPENMW_COMPONENTS_OPENMWMP_REQUIREDMODS_HPP
#define OPENMW_COMPONENTS_OPENMWMP_REQUIREDMODS_HPP

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace mwmp
{
    // A content file of a required mod, as OpenMW loads it (a content= name, case ignored). No hash: any version is
    // accepted; else the CRC32 of the player's file must be one of them
    struct RequiredModFile
    {
        std::string name;
        std::vector<uint32_t> hashes;
    };

    // A mod every player of the server must load: a readable name, the link shown to a player who lacks it, and
    // its content files
    struct RequiredMod
    {
        std::string name;
        std::string link;
        std::vector<RequiredModFile> files;
    };

    using RequiredModList = std::vector<RequiredMod>;

    // A content file loaded by a player and its CRC32 (an .omwscripts: the file and the scripts it declares)
    using LoadedFile = std::pair<std::string, uint32_t>;

    struct RequiredModProblem
    {
        enum Kind : uint8_t
        {
            Missing = 0,
            DifferentVersion = 1,
        };
        std::size_t mod; // index in the list
        std::string file;
        Kind kind;
    };

    // What a player lacks among the required mods, in the order of the list
    std::vector<RequiredModProblem> checkRequiredMods(
        const RequiredModList& required, const std::vector<LoadedFile>& loaded);

    // True when this content file belongs to a required mod (case ignored)
    bool isRequiredModFile(const RequiredModList& required, const std::string& file);

    // One line per problem: "<mod name>: <file> missing" or "<mod name>: different version of <file>"
    std::string describeRequiredModProblems(
        const RequiredModList& required, const std::vector<RequiredModProblem>& problems);

    // Bounds of the lists exchanged before the sign-in
    namespace RequiredModLimits
    {
        constexpr uint32_t maxMods = 200;
        constexpr uint32_t maxFilesPerMod = 32;
        constexpr uint32_t maxHashesPerFile = 50;
        constexpr uint32_t maxNameLength = 256;
        constexpr uint32_t maxLinkLength = 512;
        constexpr uint32_t maxLoadedFiles = 1000;
    }
}

#endif
