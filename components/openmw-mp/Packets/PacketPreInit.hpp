#ifndef OPENMW_PACKETPREINIT_HPP
#define OPENMW_PACKETPREINIT_HPP

#include <vector>
#include "BasePacket.hpp"
#include "../RequiredMods.hpp"


namespace mwmp
{
    class PacketPreInit : public BasePacket
    {
    public:
        typedef std::vector<uint32_t> HashList;
        typedef std::pair<std::string, HashList> PluginPair;
        typedef std::vector<PluginPair> PluginContainer;

        PacketPreInit(RakNet::RakPeerInterface *peer);

        virtual void Packet(RakNet::BitStream *newBitstream, bool send);
        void setChecksums(PluginContainer *checksums);
        // After the checksums of the data files (protocol 16): the client sends its other content files (.omwscripts)
        // with their CRC32; the server answers with its required mods, whether it accepts the client or not
        void setLuaFiles(std::vector<LoadedFile> *luaFiles);
        void setRequiredMods(RequiredModList *requiredMods);
    private:
        void readWriteLuaFiles(bool send);
        void readWriteRequiredMods(bool send);

        PluginContainer *checksums;
        std::vector<LoadedFile> *luaFiles = nullptr;
        RequiredModList *requiredMods = nullptr;
        const static uint32_t maxPlugins = 1000;
        const static uint32_t pluginNameMaxLength = 256;
        const static uint32_t maxHashes = 50;
    };
}


#endif //OPENMW_PACKETPREINIT_HPP
