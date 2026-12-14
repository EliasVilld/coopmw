#include "RequiredMods.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>

#include <components/misc/strings/algorithm.hpp>

namespace mwmp
{
    namespace
    {
        const LoadedFile* findLoaded(const std::vector<LoadedFile>& loaded, const std::string& name)
        {
            for (const LoadedFile& file : loaded)
                if (Misc::StringUtils::ciEqual(file.first, name))
                    return &file;
            return nullptr;
        }
    }

    std::vector<RequiredModProblem> checkRequiredMods(
        const RequiredModList& required, const std::vector<LoadedFile>& loaded)
    {
        std::vector<RequiredModProblem> problems;
        for (std::size_t i = 0; i < required.size(); ++i)
        {
            for (const RequiredModFile& file : required[i].files)
            {
                const LoadedFile* found = findLoaded(loaded, file.name);
                if (!found)
                    problems.push_back({ i, file.name, RequiredModProblem::Missing });
                else if (!file.hashes.empty()
                    && std::find(file.hashes.begin(), file.hashes.end(), found->second) == file.hashes.end())
                    problems.push_back({ i, file.name, RequiredModProblem::DifferentVersion });
            }
        }
        return problems;
    }

    bool isRequiredModFile(const RequiredModList& required, const std::string& file)
    {
        for (const RequiredMod& mod : required)
            for (const RequiredModFile& f : mod.files)
                if (Misc::StringUtils::ciEqual(f.name, file))
                    return true;
        return false;
    }

    std::string describeRequiredModProblems(
        const RequiredModList& required, const std::vector<RequiredModProblem>& problems)
    {
        std::string text;
        for (const RequiredModProblem& problem : problems)
        {
            const std::string modName = problem.mod < required.size() ? required[problem.mod].name : std::string();
            if (!text.empty())
                text += "\n";
            if (problem.kind == RequiredModProblem::Missing)
                text += modName + ": " + problem.file + " missing";
            else
                text += modName + ": different version of " + problem.file;
        }
        return text;
    }

    std::string contentFileType(const std::string& file)
    {
        const std::size_t dot = file.rfind('.');
        if (dot == std::string::npos)
            return std::string();
        std::string type = file.substr(dot + 1);
        if (Misc::StringUtils::ciEqual(type, "omwscripts"))
            return "Lua";
        std::transform(type.begin(), type.end(), type.begin(), [](unsigned char c) { return std::toupper(c); });
        return type;
    }

    std::string contentFileTypes(const std::vector<std::string>& files)
    {
        std::set<std::string> types; // sorted: the same text whatever the order of the files
        for (const std::string& file : files)
            types.insert(contentFileType(file));
        types.erase(std::string());
        std::string text;
        for (const std::string& type : types)
            text += (text.empty() ? "" : " + ") + type;
        return text;
    }

    std::string requiredModVersion(const RequiredMod& mod)
    {
        if (!mod.version.empty())
            return mod.version;
        std::size_t hashes = 0;
        uint32_t first = 0;
        for (const RequiredModFile& file : mod.files)
            for (uint32_t hash : file.hashes)
                if (hashes++ == 0)
                    first = hash;
        if (hashes == 0)
            return std::string();
        char text[16];
        std::snprintf(text, sizeof(text), "%08X", first);
        return "CRC32 " + std::string(text) + (hashes > 1 ? " +" + std::to_string(hashes - 1) : std::string());
    }
}
