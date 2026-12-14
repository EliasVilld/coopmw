#include "ServerDetails.hpp"

#include <algorithm>

namespace mwmp
{
    namespace
    {
        const std::string REQUEST_HEAD = "TES3MP_DETAILS?|";
        const std::string ANSWER_HEAD = "TES3MP_DETAILS|";
        const std::size_t NUMBER_DIGITS_MAX = 10;

        void writeField(std::string& out, const std::string& value)
        {
            out += std::to_string(value.size());
            out += ':';
            out += value;
        }

        // decimal number at pos, ended by the separator; pos moved past the separator
        bool readNumber(const std::string& text, std::size_t& pos, char separator, unsigned long& value)
        {
            std::size_t digits = 0;
            value = 0;
            while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9')
            {
                if (++digits > NUMBER_DIGITS_MAX)
                    return false;
                value = value * 10 + static_cast<unsigned long>(text[pos] - '0');
                ++pos;
            }
            if (digits == 0 || pos >= text.size() || text[pos] != separator)
                return false;
            ++pos;
            return true;
        }

        class FieldReader
        {
        public:
            explicit FieldReader(const std::string& data)
                : mData(data)
            {
            }

            bool field(std::string& value, std::size_t max)
            {
                unsigned long length = 0;
                if (!readNumber(mData, mPos, ':', length) || length > max || length > mData.size() - mPos)
                    return false;
                value = mData.substr(mPos, length);
                mPos += length;
                return true;
            }

            bool number(unsigned long& value, unsigned long max)
            {
                std::string text;
                if (!field(text, NUMBER_DIGITS_MAX) || text.empty())
                    return false;
                std::size_t pos = 0;
                text += ';';
                return readNumber(text, pos, ';', value) && pos == text.size() && value <= max;
            }

            bool atEnd() const { return mPos == mData.size(); }

        private:
            const std::string& mData;
            std::size_t mPos = 0;
        };
    }

    std::string ServerDetails::cutUtf8(const std::string& text, std::size_t length)
    {
        if (text.size() <= length)
            return text;
        while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80)
            --length;
        return text.substr(0, length);
    }

    std::string ServerDetails::write() const
    {
        std::string out;
        writeField(out, cutUtf8(version, VERSION_MAX));
        writeField(out, std::to_string(protocol < 0 ? 0 : protocol));
        writeField(out, cutUtf8(name, SERVER_NAME_MAX));
        writeField(out, cutUtf8(description, DESCRIPTION_MAX));
        writeField(out, cutUtf8(gameMode, GAME_MODE_MAX));
        writeField(out, std::to_string(maxPlayers < 0 ? 0 : maxPlayers));
        writeField(out, passworded ? "1" : "0");
        const std::size_t playerCount = std::min(players.size(), PLAYERS_MAX);
        writeField(out, std::to_string(playerCount));
        for (std::size_t i = 0; i < playerCount; ++i)
            writeField(out, cutUtf8(players[i], PLAYER_NAME_MAX));
        const std::size_t ruleCount = std::min(rules.size(), RULES_MAX);
        writeField(out, std::to_string(ruleCount));
        for (std::size_t i = 0; i < ruleCount; ++i)
        {
            writeField(out, cutUtf8(rules[i].first, RULE_KEY_MAX));
            writeField(out, cutUtf8(rules[i].second, RULE_VALUE_MAX));
        }
        const std::size_t modCount = std::min(mods.size(), MODS_MAX);
        writeField(out, std::to_string(modCount));
        for (std::size_t i = 0; i < modCount; ++i)
        {
            writeField(out, cutUtf8(mods[i].name, MOD_NAME_MAX));
            writeField(out, cutUtf8(mods[i].version, MOD_VERSION_MAX));
            writeField(out, cutUtf8(mods[i].link, MOD_LINK_MAX));
            writeField(out, cutUtf8(mods[i].type, MOD_TYPE_MAX));
        }
        return out;
    }

    bool ServerDetails::read(const std::string& data)
    {
        if (data.size() > static_cast<std::size_t>(PAGES_MAX) * CHUNK_MAX)
            return false;
        FieldReader reader(data);
        ServerDetails details;
        unsigned long protocolValue = 0;
        unsigned long maxPlayersValue = 0;
        unsigned long passwordedValue = 0;
        unsigned long playerCount = 0;
        if (!reader.field(details.version, VERSION_MAX) || !reader.number(protocolValue, 0xFFFF)
            || !reader.field(details.name, SERVER_NAME_MAX) || !reader.field(details.description, DESCRIPTION_MAX)
            || !reader.field(details.gameMode, GAME_MODE_MAX) || !reader.number(maxPlayersValue, 0xFFFF)
            || !reader.number(passwordedValue, 1) || !reader.number(playerCount, PLAYERS_MAX))
            return false;
        for (unsigned long i = 0; i < playerCount; ++i)
        {
            std::string player;
            if (!reader.field(player, PLAYER_NAME_MAX))
                return false;
            details.players.push_back(player);
        }
        unsigned long ruleCount = 0;
        if (!reader.number(ruleCount, RULES_MAX))
            return false;
        for (unsigned long i = 0; i < ruleCount; ++i)
        {
            std::pair<std::string, std::string> rule;
            if (!reader.field(rule.first, RULE_KEY_MAX) || !reader.field(rule.second, RULE_VALUE_MAX))
                return false;
            details.rules.push_back(rule);
        }
        unsigned long modCount = 0;
        if (!reader.number(modCount, MODS_MAX))
            return false;
        for (unsigned long i = 0; i < modCount; ++i)
        {
            Mod mod;
            if (!reader.field(mod.name, MOD_NAME_MAX) || !reader.field(mod.version, MOD_VERSION_MAX)
                || !reader.field(mod.link, MOD_LINK_MAX) || !reader.field(mod.type, MOD_TYPE_MAX))
                return false;
            details.mods.push_back(mod);
        }
        if (!reader.atEnd())
            return false;
        details.protocol = static_cast<int>(protocolValue);
        details.maxPlayers = static_cast<int>(maxPlayersValue);
        details.passworded = passwordedValue != 0;
        *this = std::move(details);
        return true;
    }

    std::string ServerDetails::request(unsigned page)
    {
        return REQUEST_HEAD + std::to_string(page);
    }

    bool ServerDetails::readRequest(const std::string& message, unsigned& page)
    {
        if (message.compare(0, REQUEST_HEAD.size(), REQUEST_HEAD) != 0)
            return false;
        std::string text = message.substr(REQUEST_HEAD.size());
        // the request may be padded with zeros by the sender: only the digits count
        const std::size_t end = text.find('\0');
        if (end != std::string::npos)
            text.resize(end);
        text += '|';
        std::size_t pos = 0;
        unsigned long value = 0;
        if (!readNumber(text, pos, '|', value) || pos != text.size() || value >= PAGES_MAX)
            return false;
        page = static_cast<unsigned>(value);
        return true;
    }

    unsigned ServerDetails::generation(const std::string& data)
    {
        // FNV-1a, 32 bits
        unsigned hash = 2166136261u;
        for (unsigned char c : data)
        {
            hash ^= c;
            hash *= 16777619u;
        }
        return hash;
    }

    unsigned ServerDetails::pageCount(const std::string& data)
    {
        const std::size_t count = data.empty() ? 1 : (data.size() + CHUNK_MAX - 1) / CHUNK_MAX;
        return static_cast<unsigned>(std::min<std::size_t>(count, PAGES_MAX));
    }

    std::string ServerDetails::page(const std::string& data, unsigned page)
    {
        const unsigned pages = pageCount(data);
        if (page >= pages)
            return std::string();
        return ANSWER_HEAD + std::to_string(generation(data)) + "|" + std::to_string(page) + "|"
            + std::to_string(pages) + "|" + data.substr(static_cast<std::size_t>(page) * CHUNK_MAX, CHUNK_MAX);
    }

    bool ServerDetails::readPage(const std::string& message, unsigned& generationValue, unsigned& pageValue,
        unsigned& pagesValue, std::string& chunk)
    {
        if (message.compare(0, ANSWER_HEAD.size(), ANSWER_HEAD) != 0)
            return false;
        std::size_t pos = ANSWER_HEAD.size();
        unsigned long hash = 0;
        unsigned long index = 0;
        unsigned long count = 0;
        if (!readNumber(message, pos, '|', hash) || hash > 0xFFFFFFFFul || !readNumber(message, pos, '|', index)
            || !readNumber(message, pos, '|', count) || count == 0 || count > PAGES_MAX || index >= count)
            return false;
        const std::size_t length = message.size() - pos;
        // every page is full but the last one
        if (length > CHUNK_MAX || (index + 1 < count && length != CHUNK_MAX))
            return false;
        generationValue = static_cast<unsigned>(hash);
        pageValue = static_cast<unsigned>(index);
        pagesValue = static_cast<unsigned>(count);
        chunk = message.substr(pos);
        return true;
    }
}
