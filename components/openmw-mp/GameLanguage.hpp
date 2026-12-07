#ifndef OPENMW_GAMELANGUAGE_HPP
#define OPENMW_GAMELANGUAGE_HPP

#include <cstdint>
#include <string>
#include <vector>

// The language of the Morrowind a server requires, told by the checksums of the Morrowind.esm it accepts
namespace mwmp::GameLanguage
{
    constexpr const char* MASTER_FILE = "Morrowind.esm";
    // Rule given by a server in its details: the language of its Morrowind (ISO 639-1 code)
    constexpr const char* RULE = "gameLanguage";

    struct OfficialChecksum
    {
        uint32_t crc;
        const char* code;
    };

    // CRC32 of the official Morrowind.esm (Game of the Year edition)
    constexpr OfficialChecksum OFFICIAL_CHECKSUMS[] = {
        { 0x7B6AF5B9, "en" },
        { 0x67C998DD, "fr" },
    };

    // Empty unless every checksum is official and of the same language: a modified file is not another language
    inline std::string ofChecksums(const std::vector<uint32_t>& checksums)
    {
        std::string code;
        for (const uint32_t checksum : checksums)
        {
            const char* found = nullptr;
            for (const OfficialChecksum& official : OFFICIAL_CHECKSUMS)
                if (official.crc == checksum)
                    found = official.code;
            if (found == nullptr || (!code.empty() && code != found))
                return std::string();
            code = found;
        }
        return code;
    }
}

#endif
