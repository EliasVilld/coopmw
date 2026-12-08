#include "MapSync.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include <osg/Image>

#include <Base64.h>

#include <components/esm/refid.hpp>
#include <components/esm3/loadcell.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/statemanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwgui/hud.hpp"
#include "../mwgui/mapwindow.hpp"
#include "../mwrender/localmap.hpp"
#include "../mwworld/cell.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/scene.hpp"

#include "CoopChannel.hpp"

namespace
{
    using Clock = std::chrono::steady_clock;
    using Entries = std::map<std::string, std::string>;

    constexpr std::chrono::seconds sPeriod(5);

    // Bounds of playerMaps.lua: keep them equal
    constexpr std::size_t sMaxKey = 300;
    constexpr std::size_t sMaxValue = 12000;
    // Bytes of a value before base64
    constexpr std::size_t sMaxData = sMaxValue / 4 * 3;
    // Several entries go in the same message, up to this size (a message holds at most 16 KB)
    constexpr std::size_t sMaxMessage = 15000;

    constexpr char sFogVersion = 1;
    constexpr int sFogSize = 32; // LocalMap::sFogOfWarResolution
    constexpr int sTexels = sFogSize * sFogSize;

    Entries sKept; // what the server keeps
    std::set<std::pair<int, int>> sPlaces;
    bool sReady = false; // sKept is complete and shown: what is explored can be sent
    Clock::time_point sNextTime;

    bool startsWith(const std::string& text, const std::string& prefix)
    {
        return text.compare(0, prefix.size(), prefix) == 0;
    }

    // ---- Values

    template <class T>
    void append(std::string& out, T value)
    {
        out.append(reinterpret_cast<const char*>(&value), sizeof(T));
    }

    template <class T>
    bool take(const std::string& in, std::size_t& pos, T& value)
    {
        if (in.size() - pos < sizeof(T))
            return false;
        std::memcpy(&value, in.data() + pos, sizeof(T));
        pos += sizeof(T);
        return true;
    }

    std::string encodeBase64(const std::string& data)
    {
        // Base64::Encode overruns on less than 2 bytes
        return data.size() < 2 ? std::string() : Base64::Base64::Encode(data);
    }

    std::string decodeBase64(const std::string& text)
    {
        std::string data;
        if (text.empty() || !Base64::Base64::Decode(text, data).empty())
            return {};
        return data;
    }

    // ---- Keys

    bool isPlain(char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
            || (c != '\0' && std::strchr(" ,.'()_:-", c) != nullptr);
    }

    std::string escape(const std::string& text)
    {
        constexpr char digits[] = "0123456789ABCDEF";
        std::string out;
        for (const char c : text)
        {
            if (isPlain(c))
                out += c;
            else
            {
                out += '%';
                out += digits[static_cast<unsigned char>(c) >> 4];
                out += digits[static_cast<unsigned char>(c) & 15];
            }
        }
        return out;
    }

    std::string unescape(const std::string& text)
    {
        const auto digit = [](char c) { return (c >= 'A' ? c - 'A' + 10 : c - '0') & 15; };
        std::string out;
        for (std::size_t i = 0; i < text.size(); ++i)
        {
            if (text[i] == '%' && i + 2 < text.size())
            {
                out += static_cast<char>((digit(text[i + 1]) << 4) | digit(text[i + 2]));
                i += 2;
            }
            else
                out += text[i];
        }
        return out;
    }

    std::string keyPrefix(char kind, const ESM::RefId& cell)
    {
        return std::string(1, kind) + ":" + escape(cell.serializeText()) + "#";
    }

    // ---- Local maps

    // One map texture: how dark each texel is, 0 (explored) to 15
    using Fog = std::array<std::uint8_t, sTexels>;

    bool isUsable(const osg::Image* image)
    {
        return image != nullptr && image->data() != nullptr && image->s() == sFogSize && image->t() == sFogSize
            && image->getPixelSizeInBits() == 32;
    }

    // Runs of texels of the same level: the length less one, then the level, 4 bits each. False when nothing is explored
    bool encodeFog(const osg::Image& image, std::string& out)
    {
        bool explored = false;
        int level = -1;
        int length = 0;
        const auto flush = [&] {
            if (length > 0)
                out += static_cast<char>(((length - 1) << 4) | level);
            length = 0;
        };
        for (int t = 0; t < sFogSize; ++t)
        {
            for (int s = 0; s < sFogSize; ++s)
            {
                const int current = (image.data(s, t)[3] + 8) / 17;
                explored = explored || current < 15;
                if (current != level || length == 16)
                    flush();
                level = current;
                ++length;
            }
        }
        flush();
        return explored;
    }

    bool decodeFog(const std::string& in, std::size_t& pos, Fog& fog)
    {
        int count = 0;
        while (count < sTexels)
        {
            std::uint8_t run = 0;
            if (!take(in, pos, run))
                return false;
            const int length = (run >> 4) + 1;
            if (length > sTexels - count)
                return false;
            std::fill_n(fog.begin() + count, length, static_cast<std::uint8_t>(run & 15));
            count += length;
        }
        return true;
    }

    struct FogGroup
    {
        // Where the map of an interior is, as in ESM::FogState; it may be elsewhere the next time
        float mAngle = 0;
        float mMinX = 0;
        float mMinY = 0;
        float mCenterX = 0;
        float mCenterY = 0;
        std::map<std::pair<int, int>, Fog> mTextures;
    };

    std::string encodeHeader(const FogGroup& group)
    {
        std::string out(1, sFogVersion);
        for (const float value : { group.mAngle, group.mMinX, group.mMinY, group.mCenterX, group.mCenterY })
            append(out, value);
        return out;
    }

    bool decodeGroup(const std::string& text, FogGroup& group)
    {
        const std::string data = decodeBase64(text);
        std::size_t pos = 0;
        char version = 0;
        if (!take(data, pos, version) || version != sFogVersion)
            return false;
        for (float* value : { &group.mAngle, &group.mMinX, &group.mMinY, &group.mCenterX, &group.mCenterY })
            if (!take(data, pos, *value) || !std::isfinite(*value) || std::abs(*value) > 1e8f)
                return false;
        while (pos < data.size())
        {
            std::int16_t x = 0;
            std::int16_t y = 0;
            Fog fog;
            if (!take(data, pos, x) || !take(data, pos, y) || !decodeFog(data, pos, fog))
                return false;
            group.mTextures[{ x, y }] = fog;
        }
        return true;
    }

    // As LocalMap::rotatePoint
    osg::Vec2f rotate(const osg::Vec2f& point, float centerX, float centerY, float angle)
    {
        const float x = point.x() - centerX;
        const float y = point.y() - centerY;
        return osg::Vec2f(
            std::cos(angle) * x - std::sin(angle) * y + centerX, std::sin(angle) * x + std::cos(angle) * y + centerY);
    }

    // Clears the texels that are darker than the given level. True when something changed
    template <class Function>
    bool explore(osg::Image& image, Function level)
    {
        bool changed = false;
        for (int t = 0; t < sFogSize; ++t)
        {
            for (int s = 0; s < sFogSize; ++s)
            {
                unsigned char& alpha = image.data(s, t)[3];
                const int kept = level(s, t) * 17;
                if (kept < alpha)
                {
                    alpha = static_cast<unsigned char>(kept);
                    changed = true;
                }
            }
        }
        if (changed)
            image.dirty();
        return changed;
    }

    // The local maps of exterior cells only tell their coordinates apart
    bool hasLocalMap(const MWWorld::CellStore& cell)
    {
        return !cell.isExterior() || cell.getCell()->getWorldSpace() == ESM::Cell::sDefaultWorldspaceId;
    }

    // ---- Places

    std::string encodePlaces()
    {
        std::string out;
        for (const auto& [x, y] : sPlaces)
        {
            const std::string place = std::to_string(x) + "," + std::to_string(y) + ";";
            if (out.size() + place.size() > sMaxValue)
                break;
            out += place;
        }
        return out;
    }

    void showPlaces(const std::string& text)
    {
        std::istringstream in(text);
        int x = 0;
        int y = 0;
        char comma = 0;
        char semicolon = 0;
        while (in >> x >> comma >> y >> semicolon)
        {
            const ESM::Cell* cell = MWBase::Environment::get().getESMStore()->get<ESM::Cell>().search(x, y);
            if (cell == nullptr || cell->mName.empty())
                continue;
            sPlaces.emplace(x, y);
            MWBase::Environment::get().getWindowManager()->addVisitedLocation(cell->mName, x, y);
        }
    }

    // ---- Messages

    // Sends the entries that differ from what the server keeps
    void sendChanges(const Entries& entries)
    {
        std::string message;
        std::vector<std::pair<std::string, std::string>> sent;
        const auto flush = [&] {
            if (!sent.empty() && mwmp::CoopChannel::send(mwmp::MapSync::Channel, message))
            {
                for (auto& [key, value] : sent)
                {
                    if (value.empty())
                        sKept.erase(key);
                    else
                        sKept[key] = std::move(value);
                }
            }
            sent.clear();
            message.clear();
        };
        for (const auto& [key, value] : entries)
        {
            const auto kept = sKept.find(key);
            if (key.size() > sMaxKey || value.size() > sMaxValue
                || (kept == sKept.end() ? value.empty() : kept->second == value))
                continue;
            if (message.size() + key.size() + value.size() + 2 > sMaxMessage)
                flush();
            if (message.empty())
                message = "put";
            message += "\n" + key + "\t" + value;
            sent.emplace_back(key, value);
        }
        flush();
    }

    bool isInGame()
    {
        return MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_Running
            && MWBase::Environment::get().getWindowManager()->getHud() != nullptr;
    }
}

const bool mwmp::MapSync::sRegistered = [] {
    CoopChannel::addListener(Channel, &MapSync::onReceived);
    return true;
}();

void mwmp::MapSync::update()
{
    if (!CoopChannel::isOpen() || !isInGame())
        return;
    const Clock::time_point now = Clock::now();
    if (now < sNextTime)
        return;
    sNextTime = now + sPeriod;
    if (sReady)
        capture();
    else
    {
        sKept.clear();
        CoopChannel::send(Channel, "get");
    }
}

void mwmp::MapSync::finalCapture()
{
    if (sReady && CoopChannel::isOpen() && isInGame())
        capture();
}

void mwmp::MapSync::reset()
{
    sKept.clear();
    sPlaces.clear();
    sReady = false;
    sNextTime = Clock::time_point();
}

void mwmp::MapSync::onReceived(const std::string& sender, const std::string& payload)
{
    if (!sender.empty() || sReady) // only the server answers, once
        return;
    std::istringstream lines(payload);
    std::string line;
    std::getline(lines, line);
    if (line == "data")
    {
        while (std::getline(lines, line))
        {
            const std::size_t tab = line.find('\t');
            if (tab != std::string::npos)
                sKept[line.substr(0, tab)] = line.substr(tab + 1);
        }
    }
    else if (line == "end" && isInGame())
        restore();
}

void mwmp::MapSync::restore()
{
    sReady = true;
    restoreNotes();
    const auto places = sKept.find("p:");
    if (places != sKept.end())
        showPlaces(places->second);
    // The maps made before the answer; the next ones are explored as they are made
    MWRender::LocalMap& map = *MWBase::Environment::get().getWindowManager()->getHud()->mLocalMapRender;
    for (const MWWorld::CellStore* cell : MWBase::Environment::get().getWorldScene()->getActiveCells())
        onMapRequested(map, *cell);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "[MAP] %zu entries of the player's maps received", sKept.size());
}

void mwmp::MapSync::capture()
{
    Entries entries;
    const MWRender::LocalMap& map = *MWBase::Environment::get().getWindowManager()->getHud()->mLocalMapRender;
    for (const MWWorld::CellStore* cell : MWBase::Environment::get().getWorldScene()->getActiveCells())
        captureFog(map, *cell, entries);
    captureNotes(entries);
    if (!sPlaces.empty())
        entries["p:"] = encodePlaces();
    sendChanges(entries);
}

void mwmp::MapSync::onCellRemoved(const MWRender::LocalMap& map, const MWWorld::CellStore& cell)
{
    if (!sReady || !CoopChannel::isOpen())
        return;
    Entries entries;
    captureFog(map, cell, entries);
    sendChanges(entries);
}

void mwmp::MapSync::captureFog(const MWRender::LocalMap& map, const MWWorld::CellStore& cell, Entries& entries)
{
    const bool exterior = cell.isExterior();
    if (!hasLocalMap(cell) || exterior == map.mInterior)
        return;

    FogGroup where;
    if (!exterior)
    {
        where.mAngle = map.mAngle;
        where.mMinX = map.mBounds.xMin();
        where.mMinY = map.mBounds.yMin();
        where.mCenterX = map.mCenter.x();
        where.mCenterY = map.mCenter.y();
    }

    const std::string prefix = keyPrefix('f', cell.getCell()->getId());
    const std::string header = encodeHeader(where);
    std::string data;
    int index = 0;
    const auto flush = [&] {
        if (!data.empty())
            entries[prefix + std::to_string(index++)] = encodeBase64(header + data);
        data.clear();
    };
    const auto add = [&](int x, int y, const osg::Image* image) {
        std::string texture;
        append(texture, static_cast<std::int16_t>(x));
        append(texture, static_cast<std::int16_t>(y));
        if (!isUsable(image) || !encodeFog(*image, texture))
            return;
        if (header.size() + data.size() + texture.size() > sMaxData)
            flush();
        data += texture;
    };

    if (exterior)
    {
        const auto segment = map.mExteriorSegments.find({ cell.getCell()->getGridX(), cell.getCell()->getGridY() });
        if (segment != map.mExteriorSegments.end())
            add(0, 0, segment->second.mFogOfWarImage.get());
    }
    else
    {
        for (const auto& [position, segment] : map.mInteriorSegments)
            add(position.first, position.second, segment.mFogOfWarImage.get());
    }
    flush();
}

void mwmp::MapSync::onMapRequested(MWRender::LocalMap& map, const MWWorld::CellStore& cell)
{
    const bool exterior = cell.isExterior();
    if (!sReady || !hasLocalMap(cell) || exterior == map.mInterior)
        return;

    const std::string prefix = keyPrefix('f', cell.getCell()->getId());
    for (auto it = sKept.lower_bound(prefix); it != sKept.end() && startsWith(it->first, prefix); ++it)
    {
        FogGroup group;
        if (!decodeGroup(it->second, group))
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "[MAP] damaged entry ignored: %s", it->first.c_str());
            continue;
        }
        if (exterior)
        {
            const auto segment = map.mExteriorSegments.find({ cell.getCell()->getGridX(), cell.getCell()->getGridY() });
            const auto fog = group.mTextures.find({ 0, 0 });
            if (segment == map.mExteriorSegments.end() || fog == group.mTextures.end()
                || !isUsable(segment->second.mFogOfWarImage.get()))
                continue;
            const Fog& texels = fog->second;
            if (explore(*segment->second.mFogOfWarImage,
                    [&](int s, int t) -> int { return texels[t * sFogSize + s]; }))
                segment->second.mHasFogState = true;
            continue;
        }
        // The map may not start where it did (it covers the objects of the cell): each texel is looked up by its place
        const float size = static_cast<float>(map.mMapWorldSize);
        for (auto& entry : map.mInteriorSegments)
        {
            const std::pair<int, int> position = entry.first;
            MWRender::LocalMap::MapSegment& segment = entry.second;
            if (!isUsable(segment.mFogOfWarImage.get()))
                continue;
            const auto level = [&](int s, int t) -> int {
                // Slightly inside the texture: its edges are also those of the next one
                const float nX = std::clamp(s / float(sFogSize - 1), 0.001f, 0.999f);
                const float nY = std::clamp(t / float(sFogSize - 1), 0.001f, 0.999f);
                const osg::Vec2f world = map.interiorMapToWorldPosition(nX, nY, position.first, position.second);
                const osg::Vec2f place = rotate(world, group.mCenterX, group.mCenterY, group.mAngle);
                const float keptX = (place.x() - group.mMinX) / size;
                const float keptY = (place.y() - group.mMinY) / size;
                if (std::abs(keptX) > 30000.f || std::abs(keptY) > 30000.f)
                    return 15;
                const int column = static_cast<int>(std::floor(keptX));
                const int row = static_cast<int>(std::floor(keptY));
                const auto fog = group.mTextures.find({ column, row });
                if (fog == group.mTextures.end())
                    return 15;
                const int u = std::clamp(static_cast<int>(std::lround((keptX - column) * (sFogSize - 1))), 0, sFogSize - 1);
                const int v
                    = std::clamp(static_cast<int>(std::lround((1.f - (keptY - row)) * (sFogSize - 1))), 0, sFogSize - 1);
                return fog->second[v * sFogSize + u];
            };
            if (explore(*segment.mFogOfWarImage, level))
                segment.mHasFogState = true;
        }
    }
}

void mwmp::MapSync::captureNotes(Entries& entries)
{
    std::string data;
    std::string prefix;
    int index = 0;
    const auto flush = [&] {
        if (!data.empty())
            entries[prefix + std::to_string(index++)] = encodeBase64(data);
        data.clear();
    };
    // Removed, unless found below
    for (auto it = sKept.lower_bound("n:"); it != sKept.end() && startsWith(it->first, "n:"); ++it)
        entries[it->first].clear();
    for (const auto& [cell, marker] : MWBase::Environment::get().getWindowManager()->getHud()->mCustomMarkers)
    {
        std::string note;
        append(note, marker.mWorldX);
        append(note, marker.mWorldY);
        append(note, static_cast<std::uint32_t>(marker.mNote.size()));
        note += marker.mNote;
        if (note.size() > sMaxData)
            continue;
        const std::string cellPrefix = keyPrefix('n', cell);
        if (cellPrefix != prefix)
        {
            flush();
            prefix = cellPrefix;
            index = 0;
        }
        else if (data.size() + note.size() > sMaxData)
            flush();
        data += note;
    }
    flush();
}

void mwmp::MapSync::restoreNotes()
{
    MWGui::CustomMarkerCollection& markers = MWBase::Environment::get().getWindowManager()->getHud()->mCustomMarkers;
    for (auto it = sKept.lower_bound("n:"); it != sKept.end() && startsWith(it->first, "n:"); ++it)
    {
        const std::size_t end = it->first.rfind('#');
        if (end == std::string::npos)
            continue;
        ESM::CustomMarker marker;
        try
        {
            marker.mCell = ESM::RefId::deserializeText(unescape(it->first.substr(2, end - 2)));
        }
        catch (const std::exception&)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "[MAP] damaged entry ignored: %s", it->first.c_str());
            continue;
        }
        const std::string data = decodeBase64(it->second);
        std::size_t pos = 0;
        std::uint32_t size = 0;
        while (take(data, pos, marker.mWorldX) && take(data, pos, marker.mWorldY) && take(data, pos, size)
            && size <= data.size() - pos && std::isfinite(marker.mWorldX) && std::isfinite(marker.mWorldY))
        {
            marker.mNote = data.substr(pos, size);
            pos += size;
            const auto range = markers.getMarkers(marker.mCell);
            const bool known = std::any_of(
                range.first, range.second, [&](const auto& other) { return other.second == marker; });
            if (!known)
                markers.addMarker(marker);
        }
    }
}

void mwmp::MapSync::onPlaceShown(int cellX, int cellY)
{
    if (CoopChannel::isOpen())
        sPlaces.emplace(cellX, cellY);
}
