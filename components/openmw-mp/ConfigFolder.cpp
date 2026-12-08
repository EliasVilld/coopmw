#include "ConfigFolder.hpp"

#include <array>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <system_error>

#include <components/debug/debuglog.hpp>
#include <components/files/conversion.hpp>
#include <components/files/fixedpath.hpp>

namespace
{
    std::filesystem::path::string_type comparable(const std::filesystem::path& path)
    {
        std::filesystem::path normal = path.lexically_normal();
        auto text = normal.native();
        while (text.size() > 1 && (text.back() == '/' || text.back() == '\\'))
            text.pop_back();
#ifdef _WIN32
        for (auto& c : text)
        {
            if (c == L'/')
                c = L'\\';
            else if (c >= L'A' && c <= L'Z')
                c = static_cast<wchar_t>(c - L'A' + L'a');
        }
#endif
        return text;
    }

    std::string trimmed(const std::string& text)
    {
        const size_t first = text.find_first_not_of(" \t\r");
        if (first == std::string::npos)
            return {};
        return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
    }

    // A path of an openmw.cfg as a full path, read and written as ConfigurationManager does
    std::string fullPath(const std::string& value, const std::filesystem::path& folder)
    {
        std::string text = value;
        if (!value.empty() && value.front() == '"')
            std::istringstream(value) >> std::quoted(text, '"', '&');

        std::filesystem::path path;
        for (const std::string_view token : { "?userconfig?", "?userdata?" })
            if (text.starts_with(token))
                path = folder / Files::pathFromUnicodeString(std::string_view(text).substr(token.size()));
        if (path.empty())
        {
            path = Files::pathFromUnicodeString(std::string_view(text));
            if (text.starts_with('?') || path.is_absolute())
                return value;
            path = folder / path;
        }
        std::ostringstream stream;
        stream << std::quoted(Files::pathToUnicodeString(path.lexically_normal().make_preferred()), '"', '&');
        return stream.str();
    }

    bool copyConfigFile(
        const std::filesystem::path& source, const std::filesystem::path& target, const std::filesystem::path& folder)
    {
        std::ifstream in(source, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::ofstream out(target, std::ios::binary);
        out << mwmp::ownConfigText(text, folder);
        return out.good();
    }
}

std::string mwmp::ownConfigText(const std::string& text, const std::filesystem::path& openmwDefault)
{
    std::istringstream in(text);
    std::string kept;
    std::string localData; // data-local comes after every data folder
    for (std::string line; std::getline(in, line);)
    {
        const size_t equal = line.find('=');
        const std::string key = trimmed(line.substr(0, equal));
        if (equal == std::string::npos || key.starts_with('#'))
        {
            kept += line + "\n";
            continue;
        }
        if (key == "config" || key == "user-data" || key == "resources" || key == "replace")
            continue;
        if (key == "data")
            kept += "data=" + fullPath(trimmed(line.substr(equal + 1)), openmwDefault) + "\n";
        else if (key == "data-local")
            localData = "data=" + fullPath(trimmed(line.substr(equal + 1)), openmwDefault) + "\n";
        else
            kept += line + "\n";
    }
    return kept + localData;
}

bool mwmp::isSameFolder(const std::filesystem::path& a, const std::filesystem::path& b)
{
    if (a.empty() || b.empty())
        return a.empty() && b.empty();
    if (comparable(a) == comparable(b))
        return true;
    std::error_code error;
    return std::filesystem::equivalent(a, b, error);
}

std::filesystem::path mwmp::chooseConfigFolder(const std::filesystem::path& userConfigPath,
    const std::filesystem::path& openmwDefault, const std::filesystem::path& ownDefault)
{
    return isSameFolder(userConfigPath, openmwDefault) ? ownDefault : userConfigPath;
}

std::filesystem::path mwmp::documentsFolder(const std::filesystem::path& systemDocuments)
{
#ifdef _WIN32
    const wchar_t* documents = _wgetenv(L"TES3MP_DOCUMENTS_DIR");
#else
    const char* documents = std::getenv("TES3MP_DOCUMENTS_DIR");
#endif
    if (documents != nullptr && *documents != 0)
        return std::filesystem::path(documents);
    return systemDocuments;
}

std::vector<std::filesystem::path> mwmp::seedConfigFolder(const std::filesystem::path& folder,
    const std::filesystem::path& ownDefault, const std::filesystem::path& openmwDefault)
{
    std::vector<std::filesystem::path> copied;
    std::error_code error;
    if (!isSameFolder(folder, ownDefault) || isSameFolder(ownDefault, openmwDefault)
        || std::filesystem::exists(ownDefault / "settings.cfg", error)
        || !std::filesystem::is_directory(openmwDefault, error))
        return copied;

    std::filesystem::create_directories(ownDefault, error);
    constexpr std::array<const char*, 4> files = { "settings.cfg", "openmw.cfg", "launcher.cfg", "input_v3.xml" };
    for (const char* name : files)
    {
        const std::filesystem::path source = openmwDefault / name;
        const std::filesystem::path target = ownDefault / name;
        if (!std::filesystem::is_regular_file(source, error) || std::filesystem::exists(target, error))
            continue;
        const bool done = source.filename() == "openmw.cfg" ? copyConfigFile(source, target, openmwDefault)
                                                            : std::filesystem::copy_file(source, target, error) && !error;
        if (done)
            copied.push_back(target);
    }
    return copied;
}

void mwmp::seedConfigFolder(const std::filesystem::path& folder, const std::filesystem::path& ownDefault, bool quiet)
{
    const auto openmwDefault = Files::FixedPath<>(sOpenMWFolderName).getUserConfigPath();
    for (const auto& file : seedConfigFolder(folder, ownDefault, openmwDefault))
    {
        if (!quiet)
            Log(Debug::Info) << "Copied " << file << " from " << openmwDefault;
    }
}

bool mwmp::readConfigDirsWithoutRoot(bool hasConfigDirs, std::vector<std::filesystem::path>& activeConfigPaths,
    const std::filesystem::path& localPath)
{
    if (!hasConfigDirs)
        return false;
    if (activeConfigPaths.empty())
        activeConfigPaths.push_back(localPath);
    return true;
}
