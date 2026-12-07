#include "DataFilesCheck.hpp"

#include <algorithm>

#include <components/esm3/esmreader.hpp>
#include <components/esm3/loadgmst.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/openmw-mp/TimedLog.hpp>

namespace mwmp::DataFilesCheck
{
    namespace
    {
        struct Language
        {
            const char* code;
            const char* name;
            const char* key;
            // Values of the game settings sYes and sNo, in the encoding of that Morrowind
            const char* yes;
            const char* no;
        };

        constexpr Language LANGUAGES[] = {
            { "en", "English", "LanguageEnglish", "Yes", "No" },
            { "fr", "French", "LanguageFrench", "Oui", "Non" },
            { "de", "German", "LanguageGerman", "Ja", "Nein" },
            { "es", "Spanish", "LanguageSpanish", "S\xED", "No" },
            { "it", "Italian", "LanguageItalian", "S\xEC", "No" },
            { "pl", "Polish", "LanguagePolish", "Tak", "Nie" },
            { "ru", "Russian", "LanguageRussian", "\xC4\xE0", "\xCD\xE5\xF2" },
        };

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

        const Language* findLanguage(const std::string& code)
        {
            for (const Language& language : LANGUAGES)
                if (Misc::StringUtils::ciEqual(code, language.code))
                    return &language;
            return nullptr;
        }

        const PacketPreInit::PluginPair* findFile(const PacketPreInit::PluginContainer& files, const std::string& name)
        {
            for (const PacketPreInit::PluginPair& file : files)
                if (Misc::StringUtils::ciEqual(file.first, name))
                    return &file;
            return nullptr;
        }
    }

    std::vector<DataFileProblem> compare(
        const PacketPreInit::PluginContainer& client, const PacketPreInit::PluginContainer& server)
    {
        std::vector<DataFileProblem> problems;
        for (const auto& [name, checksums] : server)
        {
            const PacketPreInit::PluginPair* own = findFile(client, name);
            if (own == nullptr)
                problems.push_back({ DataFileProblem::Kind::Missing, name });
            else if (!checksums.empty() && !own->second.empty()
                && std::find(checksums.begin(), checksums.end(), own->second[0]) == checksums.end())
                problems.push_back({ DataFileProblem::Kind::Different, name });
        }
        for (const auto& [name, checksums] : client)
            if (findFile(server, name) == nullptr)
                problems.push_back({ DataFileProblem::Kind::Extra, name });
        if (problems.empty())
            problems.push_back({ DataFileProblem::Kind::Order, std::string() });
        return problems;
    }

    std::string knownLanguage(const std::string& code)
    {
        const Language* language = findLanguage(code);
        return language == nullptr ? std::string() : language->code;
    }

    std::string languageOfFile(const std::filesystem::path& masterFile)
    {
        std::string yes;
        std::string no;
        try
        {
            const ESM::RefId yesId = ESM::RefId::stringRefId("sYes");
            const ESM::RefId noId = ESM::RefId::stringRefId("sNo");
            ESM::ESMReader reader; // no encoder: the texts stay in the encoding of the file
            reader.open(masterFile);
            while (reader.hasMoreRecs() && (yes.empty() || no.empty()))
            {
                const ESM::NAME record = reader.getRecName();
                reader.getRecHeader();
                if (record.toInt() != ESM::REC_GMST)
                {
                    reader.skipRecord();
                    continue;
                }
                ESM::GameSetting setting;
                bool deleted = false;
                setting.load(reader, deleted);
                if (setting.mValue.getType() != ESM::VT_String)
                    continue;
                if (setting.mId == yesId)
                    yes = setting.mValue.getString();
                else if (setting.mId == noId)
                    no = setting.mValue.getString();
            }
        }
        catch (const std::exception& e)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Game language not read: %s", e.what());
            return std::string();
        }
        for (const Language& language : LANGUAGES)
            if (Misc::StringUtils::ciEqual(yes, language.yes) && Misc::StringUtils::ciEqual(no, language.no))
                return language.code;
        return std::string();
    }

    std::string languageOfChecksums(const PacketPreInit::HashList& checksums)
    {
        std::string code;
        for (const uint32_t checksum : checksums)
        {
            const auto official = std::find_if(std::begin(OFFICIAL_CHECKSUMS), std::end(OFFICIAL_CHECKSUMS),
                [checksum](const OfficialChecksum& known) { return known.crc == checksum; });
            if (official == std::end(OFFICIAL_CHECKSUMS) || (!code.empty() && code != official->code))
                return std::string();
            code = official->code;
        }
        return code;
    }

    std::string languageKey(const std::string& code)
    {
        const Language* language = findLanguage(code);
        return language == nullptr ? std::string() : language->key;
    }

    std::string languageName(const std::string& code)
    {
        const Language* language = findLanguage(code);
        return language == nullptr ? code : language->name;
    }
}
