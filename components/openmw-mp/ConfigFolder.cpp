#include "ConfigFolder.hpp"

#include <system_error>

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
