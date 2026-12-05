#ifndef TES3MP_TESTS_PACKETTESTUTIL_H
#define TES3MP_TESTS_PACKETTESTUTIL_H

#include <components/openmw-mp/Packets/BasePacket.hpp>

#include <BitStream.h>

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace TES3MPTests
{
    // Bytes of a packet as sent on the wire, header (packet id and GUID) included
    using Bytes = std::vector<unsigned char>;

    template <class PacketType>
    Bytes writePacket(PacketType& packet)
    {
        RakNet::BitStream stream;
        packet.Packet(&stream, true);
        const unsigned char* data = stream.GetData();
        return Bytes(data, data + stream.GetNumberOfBytesUsed());
    }

    // Reads the packet as the client and server networking loops do: the header is skipped, then the packet reads
    // the rest of the stream
    template <class PacketType>
    void readPacket(PacketType& packet, const Bytes& bytes)
    {
        Bytes copy = bytes;
        RakNet::BitStream stream(copy.data(), static_cast<unsigned int>(copy.size()), false);
        stream.IgnoreBytes(mwmp::BasePacket::headerSize());
        packet.Packet(&stream, false);
    }

    // Writes fields with the packet's own writers but chosen bounds, as a modified client could
    class RawWriter : public mwmp::BasePacket
    {
    public:
        explicit RawWriter(RakNet::BitStream& stream)
            : mwmp::BasePacket(nullptr)
        {
            bs = &stream;
        }

        void writeString(std::string value, std::string::size_type maxSize) { RW(value, true, false, maxSize); }
    };

    inline Bytes toBytes(RakNet::BitStream& stream)
    {
        const unsigned char* data = stream.GetData();
        return Bytes(data, data + stream.GetNumberOfBytesUsed());
    }

    inline Bytes truncated(const Bytes& bytes, std::size_t removed)
    {
        return Bytes(bytes.begin(), bytes.end() - static_cast<std::ptrdiff_t>(removed));
    }
}

#endif
