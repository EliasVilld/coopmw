#include "DataFilesComparison.hpp"

#include <algorithm>

#include <components/misc/strings/algorithm.hpp>

namespace mwmp
{
    namespace
    {
        // 1-based place of a file in a list, 0: not in it
        std::size_t placeOf(const DataFileHashes& files, const std::string& name)
        {
            for (std::size_t i = 0; i < files.size(); ++i)
                if (Misc::StringUtils::ciEqual(files[i].first, name))
                    return i + 1;
            return 0;
        }

        std::size_t modOf(const RequiredModList& mods, const std::string& name)
        {
            for (std::size_t i = 0; i < mods.size(); ++i)
                for (const RequiredModFile& file : mods[i].files)
                    if (Misc::StringUtils::ciEqual(file.name, name))
                        return i;
            return SIZE_MAX;
        }

        DataFileLine::State requiredFileState(const RequiredModFile& file, const std::vector<LoadedFile>& loaded)
        {
            const std::vector<RequiredModProblem> problems = checkRequiredMods({ { "", "", { file }, "" } }, loaded);
            if (problems.empty())
                return DataFileLine::State::Loaded;
            return problems[0].kind == RequiredModProblem::Missing ? DataFileLine::State::Missing
                                                                   : DataFileLine::State::Different;
        }
    }

    std::vector<bool> longestIncreasing(const std::vector<std::size_t>& places)
    {
        const std::size_t count = places.size();
        std::vector<std::size_t> tails; // index of the last line of the best run of each length
        std::vector<std::size_t> previous(count, SIZE_MAX);
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto it = std::lower_bound(tails.begin(), tails.end(), places[i],
                [&places](std::size_t line, std::size_t place) { return places[line] < place; });
            if (it != tails.begin())
                previous[i] = *(it - 1);
            if (it == tails.end())
                tails.push_back(i);
            else
                *it = i;
        }
        std::vector<bool> kept(count, false);
        for (std::size_t i = tails.empty() ? SIZE_MAX : tails.back(); i != SIZE_MAX; i = previous[i])
            kept[i] = true;
        return kept;
    }

    std::vector<DataFileLine> compareDataFiles(const DataFileHashes& own, const DataFileHashes& server,
        const RequiredModList& requiredMods, const std::vector<LoadedFile>& ownLuaFiles)
    {
        std::vector<DataFileLine> lines;
        std::vector<std::size_t> present; // lines loaded by both, in the server's order
        std::vector<std::size_t> presentPlaces;
        for (std::size_t i = 0; i < server.size(); ++i)
        {
            const auto& [name, accepted] = server[i];
            DataFileLine line{ DataFileLine::State::Loaded, name, i + 1, placeOf(own, name), modOf(requiredMods, name) };
            if (line.ownPlace == 0)
                line.state = DataFileLine::State::Missing;
            else
            {
                const std::vector<uint32_t>& hashes = own[line.ownPlace - 1].second;
                if (!accepted.empty() && !hashes.empty()
                    && std::find(accepted.begin(), accepted.end(), hashes[0]) == accepted.end())
                    line.state = DataFileLine::State::Different;
                present.push_back(lines.size());
                presentPlaces.push_back(line.ownPlace);
            }
            lines.push_back(std::move(line));
        }
        const std::vector<bool> kept = longestIncreasing(presentPlaces);
        for (std::size_t i = 0; i < present.size(); ++i)
            if (!kept[i] && lines[present[i]].state == DataFileLine::State::Loaded)
                lines[present[i]].state = DataFileLine::State::Misplaced;
        for (std::size_t i = 0; i < own.size(); ++i)
            if (placeOf(server, own[i].first) == 0)
                lines.push_back({ DataFileLine::State::Extra, own[i].first, 0, i + 1, modOf(requiredMods, own[i].first) });
        for (std::size_t i = 0; i < requiredMods.size(); ++i)
            for (const RequiredModFile& file : requiredMods[i].files)
                if (placeOf(server, file.name) == 0 && placeOf(own, file.name) == 0)
                    lines.push_back({ requiredFileState(file, ownLuaFiles), file.name, 0, 0, i });
        return lines;
    }

    bool dataFilesMatch(const std::vector<DataFileLine>& lines)
    {
        return std::all_of(lines.begin(), lines.end(), [](const DataFileLine& line) {
            return line.state == DataFileLine::State::Loaded && line.serverPlace == line.ownPlace;
        });
    }
}
