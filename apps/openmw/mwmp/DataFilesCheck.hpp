#ifndef OPENMW_MWMP_DATAFILESCHECK_HPP
#define OPENMW_MWMP_DATAFILESCHECK_HPP

#include <filesystem>
#include <string>
#include <vector>

#include <components/openmw-mp/Packets/PacketPreInit.hpp>

// Why the server refused the data files (.esm, .esp...) of this client: another language of Morrowind, or other files
namespace mwmp
{
    struct DataFileProblem
    {
        enum class Kind
        {
            Missing, // required by the server, not loaded here
            Extra, // loaded here, unknown to the server
            Different, // loaded by both, with another checksum
            Order // the same files, loaded in another order (no name)
        };
        Kind kind;
        std::string file;
    };

    struct DataFilesRefusal
    {
        std::vector<DataFileProblem> problems;
        // ISO 639-1 codes of the languages of Morrowind, both set only when the languages differ
        std::string serverLanguage;
        std::string clientLanguage;

        bool isLanguage() const { return !serverLanguage.empty() && !clientLanguage.empty(); }
    };

    namespace DataFilesCheck
    {
        constexpr const char* MASTER_FILE = "Morrowind.esm";
        // Rule given by a server in its details: the language of its Morrowind (ISO 639-1 code)
        constexpr const char* LANGUAGE_RULE = "gameLanguage";

        std::vector<DataFileProblem> compare(
            const PacketPreInit::PluginContainer& client, const PacketPreInit::PluginContainer& server);

        // Languages are only told when they are certain, empty otherwise: a modified file is not another language.
        // A code this client knows, in lower case
        std::string knownLanguage(const std::string& code);
        // The language of a Morrowind.esm, read from its own texts (a modified file keeps its language)
        std::string languageOfFile(const std::filesystem::path& masterFile);
        // The language of the Morrowind.esm files accepted by a server: all official and of one language
        std::string languageOfChecksums(const PacketPreInit::HashList& checksums);
        // The l10n key and the English name of a known language
        std::string languageKey(const std::string& code);
        std::string languageName(const std::string& code);
    }
}

#endif
