#include "ServerPasswords.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <system_error>
#include <vector>

#include <components/openmw-mp/TimedLog.hpp>

#include "ClientSettings.hpp"
#include "SecretStore.hpp"

namespace mwmp
{
    namespace
    {
        const char* const FILE_NAME = "server-passwords.cfg";
        const std::string PREFIX = "server=";

        struct KeptPassword
        {
            std::string address;  // host:port, as joined
            std::string resolved; // host:port, as connected
            std::string value;    // protected
        };

        std::string sPendingAddress;
        std::string sPendingPassword;
        bool sPendingKeep = false;
        std::vector<KeptPassword> sUnwritten; // accepted but not to be kept, value as typed: until the client closes

        std::string entropyOf(const std::string& address)
        {
            return "tes3mp-server|" + address;
        }

        bool isServer(const KeptPassword& kept, const std::string& address)
        {
            return kept.address == address || kept.resolved == address;
        }

        bool eraseServer(std::vector<KeptPassword>& passwords, const std::string& address, const std::string& resolved)
        {
            return std::erase_if(passwords, [&](const KeptPassword& kept) {
                return isServer(kept, address) || isServer(kept, resolved);
            }) != 0;
        }

        std::vector<KeptPassword> load()
        {
            std::vector<KeptPassword> passwords;
            std::ifstream file(ServerPasswords::path());
            std::string line;
            while (std::getline(file, line))
            {
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                if (line.rfind(PREFIX, 0) != 0)
                    continue;
                std::stringstream stream(line.substr(PREFIX.size()));
                KeptPassword kept;
                if (std::getline(stream, kept.address, '|') && std::getline(stream, kept.resolved, '|')
                    && std::getline(stream, kept.value, '|') && !kept.value.empty())
                    passwords.push_back(kept);
            }
            return passwords;
        }

        bool save(const std::vector<KeptPassword>& passwords)
        {
            const std::filesystem::path target = ServerPasswords::path();
            std::error_code error;
            if (passwords.empty())
            {
                std::filesystem::remove(target, error);
                return !error;
            }
            std::filesystem::path temporary = target;
            temporary += ".tmp";
            {
                std::ofstream file(temporary, std::ios::trunc);
                file << "# Passwords of the servers joined by this client, protected for this user account.\n";
                for (const KeptPassword& kept : passwords)
                    file << PREFIX << kept.address << '|' << kept.resolved << '|' << kept.value << '\n';
                file.close();
                if (!file)
                    error = std::make_error_code(std::errc::io_error);
            }
            if (!error)
                std::filesystem::rename(temporary, target, error);
            if (error)
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Server passwords: %s could not be written", FILE_NAME);
            return !error;
        }

        // Base64 may be cut in lines: one line in the file
        std::string oneLine(std::string value)
        {
            value.erase(std::remove_if(value.begin(), value.end(), [](char c) { return c == '\r' || c == '\n'; }),
                value.end());
            return value;
        }
    }

    std::filesystem::path ServerPasswords::path()
    {
        return ClientSettings::folder() / FILE_NAME;
    }

    void ServerPasswords::setPending(const std::string& address, const std::string& password, bool keep)
    {
        sPendingAddress = address;
        sPendingPassword = password;
        sPendingKeep = keep && canKeep();
    }

    bool ServerPasswords::isPending(const std::string& address, bool toKeep)
    {
        return !sPendingPassword.empty() && sPendingAddress == address && (sPendingKeep || !toKeep);
    }

    void ServerPasswords::accepted(const std::string& resolvedAddress)
    {
        const std::string address = sPendingAddress;
        const std::string password = sPendingPassword;
        const bool keep = sPendingKeep;
        setPending("", "", false);
        if (password.empty() || address.empty())
            return;
        eraseServer(sUnwritten, address, resolvedAddress);
        if (!keep)
        {
            forget(address);
            forget(resolvedAddress);
            sUnwritten.push_back({ address, resolvedAddress, password });
            return;
        }
        if (address.find('|') != std::string::npos)
            return;
        const std::string value = oneLine(SecretStore::protect(password, entropyOf(address)));
        if (value.empty())
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Server passwords: the one of %s could not be kept", address.c_str());
            return;
        }
        std::vector<KeptPassword> passwords = load();
        eraseServer(passwords, address, resolvedAddress);
        passwords.push_back({ address, resolvedAddress, value });
        if (save(passwords))
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server passwords: the one of %s kept", address.c_str());
    }

    bool ServerPasswords::canKeep()
    {
        return SecretStore::available();
    }

    bool ServerPasswords::isKept(const std::string& address)
    {
        for (const KeptPassword& kept : load())
            if (isServer(kept, address))
                return !SecretStore::unprotect(kept.value, entropyOf(kept.address)).empty();
        return false;
    }

    std::string ServerPasswords::find(const std::string& address)
    {
        for (const KeptPassword& unwritten : sUnwritten)
            if (isServer(unwritten, address))
                return unwritten.value;
        for (const KeptPassword& kept : load())
            if (isServer(kept, address))
                return SecretStore::unprotect(kept.value, entropyOf(kept.address));
        return std::string();
    }

    bool ServerPasswords::forget(const std::string& address)
    {
        const bool unwritten = eraseServer(sUnwritten, address, address);
        std::vector<KeptPassword> passwords = load();
        const bool written = eraseServer(passwords, address, address);
        if (!unwritten && !written)
            return false;
        if (written)
            save(passwords);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server passwords: the one of %s forgotten", address.c_str());
        return true;
    }

    bool ServerPasswords::forgetAll()
    {
        setPending("", "", false);
        sUnwritten.clear();
        std::error_code error;
        std::filesystem::remove(path(), error);
        return !error;
    }

    std::string ServerPasswords::describe()
    {
        const std::vector<KeptPassword> passwords = load();
        std::ostringstream out;
        out << "serverpasswords=" << passwords.size();
        for (const KeptPassword& kept : passwords)
            out << " [" << kept.address << " " << (isKept(kept.address) ? "kept" : "unreadable") << "]";
        out << " unwritten=" << sUnwritten.size();
        return out.str();
    }
}
