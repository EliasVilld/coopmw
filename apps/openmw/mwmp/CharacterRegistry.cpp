#include "CharacterRegistry.hpp"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

#include <components/esm3/loadclas.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/openmw-mp/Master/ServerDetails.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwbase/world.hpp"
#include "apps/openmw/mwmechanics/creaturestats.hpp"
#include "apps/openmw/mwworld/cell.hpp"
#include "apps/openmw/mwworld/cellstore.hpp"
#include "apps/openmw/mwworld/class.hpp"
#include "apps/openmw/mwworld/esmstore.hpp"
#include "apps/openmw/mwworld/livecellref.hpp"

#include "ClientSettings.hpp"
#include "BackgroundTasks.hpp"
#include "MasterQuery.hpp"
#include "SecretStore.hpp"
#include "ServerPasswords.hpp"

namespace mwmp
{
    namespace
    {
        const char* const FILE_NAME = "characters.cfg";
        const char* const OLD_FILE_NAME = "last-character.cfg"; // a single last character, read once
        const size_t MAX_CHARACTERS = 64;
        const size_t FIELDS = 9;

        struct Pending
        {
            std::string address;
            std::string server;
            bool keepPassword = false;
        };
        Pending sPending;

        // Server names answered by the servers (background queries), written into the file by the main thread
        std::mutex sLearnedMutex;
        std::map<std::string, std::string> sLearnedNames;

        // The server's name asked without a connection (as its Details window does), kept once answered
        void learnServerName(const std::string& address)
        {
            const size_t colon = address.rfind(':');
            const int port = colon == std::string::npos ? 0 : std::atoi(address.c_str() + colon + 1);
            if (port <= 0 || port > 65535)
                return;
            const std::string host = address.substr(0, colon);
            BackgroundTasks::run([address, host, port]() {
                ServerDetails details;
                if (!MasterQuery::queryDetails(host, static_cast<unsigned short>(port), details) || details.name.empty())
                    return;
                std::lock_guard<std::mutex> lock(sLearnedMutex);
                sLearnedNames[address] = details.name;
            });
        }

        // Names learned since the last read: true if a line changed
        bool applyLearnedNames(std::vector<KnownCharacter>& characters)
        {
            std::lock_guard<std::mutex> lock(sLearnedMutex);
            bool changed = false;
            for (KnownCharacter& c : characters)
            {
                const auto it = sLearnedNames.find(c.address);
                if (it != sLearnedNames.end() && c.server != it->second)
                {
                    c.server = it->second;
                    changed = true;
                }
            }
            return changed;
        }

        // A field of a line: no separator, no line break
        std::string clean(std::string value)
        {
            value.erase(std::remove_if(value.begin(), value.end(),
                            [](char c) { return c == '|' || c == '\r' || c == '\n'; }),
                value.end());
            return value;
        }

        std::string entropyOf(const std::string& address, const std::string& account)
        {
            return "tes3mp-character|" + address + "|" + account;
        }

        bool sameCharacter(const KnownCharacter& character, const std::string& address, const std::string& account)
        {
            return character.isOn(address) && character.account == account;
        }

        bool parse(const std::string& line, KnownCharacter& character)
        {
            const std::string prefix = "character=";
            if (line.rfind(prefix, 0) != 0)
                return false;
            std::vector<std::string> fields;
            std::stringstream stream(line.substr(prefix.size()));
            std::string field;
            while (std::getline(stream, field, '|'))
                fields.push_back(field);
            if (!line.empty() && line.back() == '|')
                fields.emplace_back();
            if (fields.size() < FIELDS || fields.size() > FIELDS + 1 || fields[0].find(':') == std::string::npos || fields[2].empty())
                return false;
            try
            {
                character.address = fields[0];
                character.server = fields[1];
                character.account = fields[2];
                character.name = fields[3];
                character.level = fields[4].empty() ? 0 : std::stoi(fields[4]);
                character.className = fields[5];
                character.cell = fields[6];
                character.time = fields[7].empty() ? 0 : std::stoll(fields[7]);
                character.keptPassword = fields[8];
                if (fields.size() > FIELDS)
                    character.resolved = fields[FIELDS];
            }
            catch (const std::exception&)
            {
                return false;
            }
            return true;
        }

        std::vector<KnownCharacter> readOldFile()
        {
            std::vector<KnownCharacter> characters;
            std::ifstream file(ClientSettings::folder() / OLD_FILE_NAME);
            KnownCharacter character;
            std::string line;
            while (std::getline(file, line))
            {
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                if (line.rfind("address=", 0) == 0)
                    character.address = clean(line.substr(8));
                else if (line.rfind("name=", 0) == 0)
                    character.account = clean(line.substr(5));
            }
            if (!character.address.empty() && !character.account.empty())
                characters.push_back(character);
            return characters;
        }

        void save(std::vector<KnownCharacter> characters);

        std::vector<KnownCharacter> load()
        {
            std::ifstream file(CharacterRegistry::path());
            if (!file)
                return readOldFile();
            std::vector<KnownCharacter> characters;
            std::string line;
            while (std::getline(file, line))
            {
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                KnownCharacter character;
                if (!parse(line, character))
                {
                    if (!line.empty() && line[0] != '#')
                        LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Characters: a line of %s ignored", FILE_NAME);
                    continue;
                }
                const bool known = std::any_of(characters.begin(), characters.end(),
                    [&](const KnownCharacter& other) { return sameCharacter(other, character.address, character.account); });
                if (!known)
                    characters.push_back(character);
            }
            std::stable_sort(characters.begin(), characters.end(),
                [](const KnownCharacter& a, const KnownCharacter& b) { return a.time > b.time; });
            if (applyLearnedNames(characters))
                save(characters);
            return characters;
        }

        void save(std::vector<KnownCharacter> characters)
        {
            std::stable_sort(characters.begin(), characters.end(),
                [](const KnownCharacter& a, const KnownCharacter& b) { return a.time > b.time; });
            if (characters.size() > MAX_CHARACTERS)
                characters.resize(MAX_CHARACTERS);
            const std::filesystem::path target = CharacterRegistry::path();
            std::filesystem::path temporary = target;
            temporary += ".tmp";
            {
                std::ofstream file(temporary, std::ios::trunc);
                file << "# Characters signed in by this client, newest first. A kept password is protected for this"
                        " Windows account.\n";
                for (const KnownCharacter& c : characters)
                    file << "character=" << clean(c.address) << '|' << clean(c.server) << '|' << clean(c.account)
                         << '|' << clean(c.name) << '|' << c.level << '|' << clean(c.className) << '|'
                         << clean(c.cell) << '|' << c.time << '|' << clean(c.keptPassword)
                         << (c.resolved.empty() ? std::string() : '|' + clean(c.resolved)) << '\n';
                if (!file)
                {
                    LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Characters: %s could not be written",
                        temporary.string().c_str());
                    return;
                }
            }
            std::error_code error;
            std::filesystem::rename(temporary, target, error);
            if (error)
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Characters: %s could not be written: %s",
                    target.string().c_str(), error.message().c_str());
                return;
            }
            std::filesystem::remove(ClientSettings::folder() / OLD_FILE_NAME, error);
        }

        int64_t now()
        {
            return static_cast<int64_t>(std::time(nullptr));
        }
    }

    std::filesystem::path CharacterRegistry::path()
    {
        return ClientSettings::folder() / FILE_NAME;
    }

    std::vector<KnownCharacter> CharacterRegistry::list()
    {
        return load();
    }

    bool CharacterRegistry::last(KnownCharacter& character)
    {
        const std::vector<KnownCharacter> characters = load();
        if (characters.empty())
            return false;
        character = characters.front();
        return true;
    }

    bool CharacterRegistry::find(const std::string& address, const std::string& account, KnownCharacter& character)
    {
        for (const KnownCharacter& known : load())
            if (sameCharacter(known, address, account))
            {
                character = known;
                return true;
            }
        return false;
    }

    void CharacterRegistry::setPending(const std::string& address, const std::string& server, bool keepPassword)
    {
        sPending = Pending{ address, server, keepPassword && canKeepPasswords() };
    }

    bool CharacterRegistry::isPendingKept(const std::string& address)
    {
        return sPending.keepPassword && sPending.address == address;
    }

    void CharacterRegistry::signedIn(
        const std::string& address, const std::string& account, const std::string& passwordHash, const std::string& joined)
    {
        if (address.empty() || account.empty())
            return;
        const std::string asked = joined.empty() ? address : joined;
        const bool chosen = sPending.address == asked;
        const Pending pending = sPending;
        sPending = Pending();

        std::vector<KnownCharacter> characters = load();
        auto it = std::find_if(characters.begin(), characters.end(),
            [&](const KnownCharacter& c) { return sameCharacter(c, asked, account); });
        if (it == characters.end())
            it = std::find_if(characters.begin(), characters.end(),
                [&](const KnownCharacter& c) { return sameCharacter(c, address, account); });
        if (it == characters.end())
        {
            characters.emplace_back();
            it = characters.end() - 1;
            it->address = asked;
            it->account = account;
        }
        else if (asked != address && it->address != asked)
        {
            // known by its IP address, now joined by its name
            const std::string kept = keptPasswordHash(*it);
            it->address = asked;
            it->keptPassword = kept.empty() ? std::string() : SecretStore::protect(kept, entropyOf(asked, account));
        }
        it->resolved = it->address != address ? address : std::string();
        it->time = now();
        if (chosen && !pending.server.empty())
            it->server = pending.server;
        learnServerName(it->address); // the server's own name, also after a join from the command line or an address
        if (chosen)
        {
            const bool had = !it->keptPassword.empty();
            it->keptPassword = pending.keepPassword && !passwordHash.empty()
                ? SecretStore::protect(passwordHash, entropyOf(it->address, account))
                : std::string();
            if (!it->keptPassword.empty())
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Characters: password of %s on %s kept", account.c_str(),
                    address.c_str());
            else if (had)
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Characters: password of %s on %s forgotten",
                    account.c_str(), address.c_str());
            else if (pending.keepPassword)
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Characters: the password of %s could not be kept",
                    account.c_str());
        }
        save(characters);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Characters: %s on %s signed in, kept in %s", account.c_str(),
            address.c_str(), FILE_NAME);
    }

    void CharacterRegistry::dropPassword(const std::string& address, const std::string& account)
    {
        std::vector<KnownCharacter> characters = load();
        for (KnownCharacter& c : characters)
            if (sameCharacter(c, address, account) && !c.keptPassword.empty())
            {
                c.keptPassword.clear();
                save(characters);
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Characters: password of %s on %s refused, forgotten",
                    account.c_str(), address.c_str());
                return;
            }
    }

    void CharacterRegistry::updateFromWorld(const std::string& address, const std::string& account)
    {
        MWBase::World* world = MWBase::Environment::get().getWorld();
        if (world == nullptr || address.empty() || account.empty())
            return;
        std::vector<KnownCharacter> characters = load();
        auto it = std::find_if(characters.begin(), characters.end(),
            [&](const KnownCharacter& c) { return sameCharacter(c, address, account); });
        if (it == characters.end())
            return;
        try
        {
            const MWWorld::Ptr player = world->getPlayerPtr();
            if (player.isEmpty())
                return;
            it->name = player.getClass().getName(player);
            it->level = player.getClass().getCreatureStats(player).getLevel();
            const ESM::NPC* npc = player.get<ESM::NPC>()->mBase;
            const ESM::Class* playerClass
                = world->getStore().get<ESM::Class>().search(npc->mClass);
            it->className = playerClass != nullptr ? playerClass->mName : std::string();
            if (player.isInCell())
                it->cell = std::string(player.getCell()->getCell()->getDisplayName());
        }
        catch (const std::exception& error)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Characters: the player could not be read: %s", error.what());
            return;
        }
        it->time = now();
        save(characters);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Characters: %s on %s left as %s, level %d, in %s",
            account.c_str(), address.c_str(), it->name.c_str(), it->level, it->cell.c_str());
    }

    void CharacterRegistry::forget(const std::string& address, const std::string& account)
    {
        std::vector<KnownCharacter> characters = load();
        const auto end = std::remove_if(characters.begin(), characters.end(),
            [&](const KnownCharacter& c) { return sameCharacter(c, address, account); });
        if (end == characters.end())
            return;
        characters.erase(end, characters.end());
        save(characters);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Characters: %s on %s forgotten", account.c_str(), address.c_str());
    }

    bool CharacterRegistry::forgetPasswords()
    {
        sPending = Pending(); // nothing written by a sign-in in progress
        const auto hasPassword = [](const KnownCharacter& c) { return !c.keptPassword.empty(); };
        std::vector<KnownCharacter> characters = load();
        if (std::any_of(characters.begin(), characters.end(), hasPassword))
        {
            for (KnownCharacter& c : characters)
                c.keptPassword.clear();
            save(characters);
            characters = load(); // as really written
        }
        const bool serversDone = ServerPasswords::forgetAll();
        const bool done = serversDone && std::none_of(characters.begin(), characters.end(), hasPassword);
        LOG_MESSAGE_SIMPLE(done ? TimedLog::LOG_INFO : TimedLog::LOG_WARN, "Characters: all the passwords %s",
            done ? "forgotten" : "could not be forgotten");
        return done;
    }

    bool CharacterRegistry::forgetAll()
    {
        sPending = Pending();
        std::error_code error;
        std::filesystem::remove(path(), error);
        std::error_code oldError;
        std::filesystem::remove(ClientSettings::folder() / OLD_FILE_NAME, oldError);
        const bool serversDone = ServerPasswords::forgetAll();
        const bool done = serversDone && !error && !oldError;
        LOG_MESSAGE_SIMPLE(done ? TimedLog::LOG_INFO : TimedLog::LOG_WARN, "Characters: all the characters and passwords %s",
            done ? "forgotten" : "could not be forgotten");
        return done;
    }

    std::string CharacterRegistry::keptPasswordHash(const KnownCharacter& character)
    {
        if (character.keptPassword.empty())
            return std::string();
        return SecretStore::unprotect(character.keptPassword, entropyOf(character.address, character.account));
    }

    bool CharacterRegistry::canKeepPasswords()
    {
        return SecretStore::available();
    }

    std::string CharacterRegistry::describe()
    {
        const std::vector<KnownCharacter> characters = load();
        std::ostringstream out;
        out << "characters=" << characters.size();
        for (const KnownCharacter& c : characters)
            out << " [" << c.account << "@" << c.address << " name=\"" << c.name << "\" level=" << c.level
                << " class=\"" << c.className << "\" cell=\"" << c.cell << "\" server=\"" << c.server
                << "\" password=" << (c.keptPassword.empty() ? "none" : (keptPasswordHash(c).empty() ? "unreadable" : "kept"))
                << "]";
        return out.str();
    }
}
