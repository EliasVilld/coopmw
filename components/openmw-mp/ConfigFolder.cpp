#include "ConfigFolder.hpp"

#include <array>
#include <cstdlib>
#include <system_error>

#include <components/debug/debuglog.hpp>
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
        if (std::filesystem::copy_file(source, target, error) && !error)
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
