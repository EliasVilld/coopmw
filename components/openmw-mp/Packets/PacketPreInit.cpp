#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include "PacketPreInit.hpp"

mwmp::PacketPreInit::PacketPreInit(RakNet::RakPeerInterface *peer) : BasePacket(peer)
{
    packetID = ID_GAME_PREINIT;
}

void mwmp::PacketPreInit::Packet(RakNet::BitStream *newBitstream, bool send)
{
    BasePacket::Packet(newBitstream, send);

    const RakNet::BitSize_t packetSize = bs->GetNumberOfBytesUsed();
    uint32_t expectedPacketSize = BasePacket::headerSize() + sizeof(uint32_t);
    if (!send && expectedPacketSize > packetSize)
    {
        LOG_MESSAGE(TimedLog::LOG_ERROR, "Wrong packet size %d when expected %d", packetSize, expectedPacketSize);
        packetValid = false;
        return;
    }

    uint32_t numberOfChecksums = checksums->size();
    RW(numberOfChecksums, send);

    if (numberOfChecksums > maxPlugins)
    {
        LOG_MESSAGE(TimedLog::LOG_ERROR, "Wrong number of checksums %d when maximum is %d", numberOfChecksums, maxPlugins);
        packetValid = false;
        return;
    }

    struct NAS
    {
        uint32_t hashN;
        uint32_t strSize;
    };

    std::vector<NAS> NumberOfHashesAndStrSizes(numberOfChecksums);

    PluginContainer::const_iterator checksumIt = checksums->begin();

    for (auto &&nas : NumberOfHashesAndStrSizes)
    {
        if (send)
        {
            nas.strSize = checksumIt->first.size();
            nas.hashN = checksumIt++->second.size();
        }
        RW(nas, send);

        expectedPacketSize += nas.strSize + nas.hashN;

        if (nas.strSize > pluginNameMaxLength)
            LOG_MESSAGE(TimedLog::LOG_ERROR, "Wrong string length %d when maximum length is %d",
                        nas.strSize,
                        pluginNameMaxLength);
        else if (nas.hashN > maxHashes)
            LOG_MESSAGE(TimedLog::LOG_ERROR, "Wrong  number of hashes %d when maximum is %d", nas.hashN, maxHashes);
        else
            continue;
        packetValid = false;
        return;
    }

    if (!send && expectedPacketSize > packetSize)
    {
        LOG_MESSAGE(TimedLog::LOG_ERROR, "Wrong packet size %d when expected %d", packetSize, expectedPacketSize);
        packetValid = false;
        return;
    }

    checksums->resize(numberOfChecksums);

    auto numberOfHashesIt = NumberOfHashesAndStrSizes.cbegin();

    for (auto &&checksum : *checksums)
    {
        RW(checksum.first, send, false, numberOfHashesIt->strSize);

        checksum.second.resize(numberOfHashesIt->hashN);
        for (auto &&hash : checksum.second)
            RW(hash, send);
        ++numberOfHashesIt;
    }

    readWriteLuaFiles(send);
    if (packetValid)
        readWriteRequiredMods(send);
}

void mwmp::PacketPreInit::readWriteLuaFiles(bool send)
{
    std::vector<LoadedFile> none;
    std::vector<LoadedFile> &files = luaFiles ? *luaFiles : none;
    uint32_t count = static_cast<uint32_t>(files.size());
    if (!RW(count, send))
        return;
    if (!send && (count > RequiredModLimits::maxLoadedFiles || boundCount(count) != count))
    {
        packetValid = false;
        return;
    }
    if (!send)
        files.resize(count);
    for (LoadedFile &file : files)
    {
        if (!RW(file.first, send, false, RequiredModLimits::maxNameLength) || !RW(file.second, send))
            return;
    }
}

void mwmp::PacketPreInit::readWriteRequiredMods(bool send)
{
    RequiredModList none;
    RequiredModList &mods = requiredMods ? *requiredMods : none;
    uint32_t modCount = static_cast<uint32_t>(mods.size());
    if (!RW(modCount, send))
        return;
    if (!send && (modCount > RequiredModLimits::maxMods || boundCount(modCount) != modCount))
    {
        packetValid = false;
        return;
    }
    if (!send)
        mods.resize(modCount);
    for (RequiredMod &mod : mods)
    {
        if (!RW(mod.name, send, false, RequiredModLimits::maxNameLength)
            || !RW(mod.link, send, false, RequiredModLimits::maxLinkLength)
            || !RW(mod.version, send, false, RequiredModLimits::maxVersionLength))
            return;
        uint32_t fileCount = static_cast<uint32_t>(mod.files.size());
        if (!RW(fileCount, send))
            return;
        if (!send && (fileCount > RequiredModLimits::maxFilesPerMod || boundCount(fileCount) != fileCount))
        {
            packetValid = false;
            return;
        }
        if (!send)
            mod.files.resize(fileCount);
        for (RequiredModFile &file : mod.files)
        {
            if (!RW(file.name, send, false, RequiredModLimits::maxNameLength))
                return;
            uint32_t hashCount = static_cast<uint32_t>(file.hashes.size());
            if (!RW(hashCount, send))
                return;
            if (!send && (hashCount > RequiredModLimits::maxHashesPerFile || boundCount(hashCount) != hashCount))
            {
                packetValid = false;
                return;
            }
            if (!send)
                file.hashes.resize(hashCount);
            for (uint32_t &hash : file.hashes)
                if (!RW(hash, send))
                    return;
        }
    }
}

void mwmp::PacketPreInit::setChecksums(mwmp::PacketPreInit::PluginContainer *newChecksums)
{
    checksums = newChecksums;
}

void mwmp::PacketPreInit::setLuaFiles(std::vector<LoadedFile> *newLuaFiles)
{
    luaFiles = newLuaFiles;
}

void mwmp::PacketPreInit::setRequiredMods(RequiredModList *newRequiredMods)
{
    requiredMods = newRequiredMods;
}
