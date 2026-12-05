#include "RequiredMods.hpp"

#include <algorithm>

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
}
