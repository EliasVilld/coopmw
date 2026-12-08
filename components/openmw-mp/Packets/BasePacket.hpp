#ifndef OPENMW_BASEPACKET_HPP
#define OPENMW_BASEPACKET_HPP

#include <cmath>
#include <string>
#include <type_traits>
#include <RakNetTypes.h>
#include <BitStream.h>
#include <PacketPriority.h>
#include <components/esm/path.hpp>
#include <components/esm/position.hpp>
#include <components/esm/refid.hpp>


namespace mwmp
{
    class BasePacket
    {
    public:
        // Latency: a client may send a packet at once (IMMEDIATE_PRIORITY) instead of at the next RakNet update
        void setPriority(PacketPriority value) { priority = value; }
        // Latency: timestamped "[NET] send" log line for each packet sent (enabled by the test tools)
        static bool trace;

        explicit BasePacket(RakNet::RakPeerInterface *peer);

        virtual ~BasePacket() = default;

        virtual void Packet(RakNet::BitStream *newBitstream, bool send);
        virtual uint32_t Send(bool toOtherPlayers = true);
        virtual uint32_t Send(RakNet::AddressOrGUID destination);
        virtual void Read();

        void setGUID(RakNet::RakNetGUID newGuid);
        RakNet::RakNetGUID getGUID();

        void SetReadStream(RakNet::BitStream *bitStream);
        void SetSendStream(RakNet::BitStream *bitStream);
        void SetStreams(RakNet::BitStream *inStream, RakNet::BitStream *outStream);
        virtual uint32_t RequestData(RakNet::RakNetGUID targetGuid);

        static inline uint32_t headerSize()
        {
            return static_cast<uint32_t>(1 + RakNet::RakNetGUID::size()); // packetID + RakNetGUID (uint64_t)
        }

        uint8_t GetPacketID() const
        {
            return packetID;
        }

        bool isPacketValid() const
        {
            return packetValid;
        }

    protected:
        // Since protocol 12: a read past the end of the packet marks it invalid; processors drop invalid packets
        // Source of a change (CHANGE_SOURCE of BaseStructs.hpp, protocol 17): a value out of range marks the packet
        // invalid and is read as 0
        void RWChangeSource(uint8_t &source, bool send)
        {
            RW(source, send);
            if (!send && source > 3)
            {
                packetValid = false;
                source = 0;
            }
        }

        bool checkRead(bool result)
        {
            if (!result)
                packetValid = false;
            return result;
        }

        // An element count read from the network can not exceed the bytes left in the packet (each element
        // takes at least one byte); a larger count marks the packet invalid and is read as 0, so that no oversized
        // vector is allocated
        template<class CountType>
        CountType boundCount(CountType &count)
        {
            if (count < 0 || static_cast<uint64_t>(count) > BITS_TO_BYTES(bs->GetNumberOfUnreadBits()))
            {
                packetValid = false;
                count = 0;
            }
            return count;
        }

        // A position that is not a number would spread to the physics and to the files of the world
        template<class templateType>
        static bool isFinite(const templateType &data)
        {
            if constexpr (std::is_same_v<templateType, ESM::Position>)
                return isFinite(data.pos) && isFinite(data.rot);
            else if constexpr (std::is_array_v<templateType>)
            {
                for (const auto &value : data)
                    if (!isFinite(value))
                        return false;
            }
            else if constexpr (std::is_floating_point_v<templateType>)
                return std::isfinite(data);
            return true;
        }

        template<class templateType>
        bool RW(templateType &data, uint32_t size, bool write)
        {
            if (write)
                bs->Write(data, size);
            else
                return checkRead(bs->Read(data, size));
            return true;
        }

        template<class templateType>
        bool RW(templateType &data, bool write, bool compress = 0)
        {
            // Byte copy: a RefId (or an array of RefId) would send memory, and the 0.8.1 format mostly expects an
            // integer index instead (see PacketRecordDynamic::RWAsIndex)
            static_assert(!std::is_same_v<std::remove_cv_t<std::remove_all_extents_t<templateType>>, ESM::RefId>,
                "RefId: use RW(ESM::RefId&) for a string, or an integer index as in 0.8.1");
            if (write)
            {
                if (compress)
                    bs->WriteCompressed(data);
                else
                    bs->Write(data);
                return true;
            }
            else
            {
                return checkRead((compress ? bs->ReadCompressed(data) : bs->Read(data)) && isFinite(data));
            }
        }

        bool RW(bool &data, bool write)
        {
            if (write)
                bs->Write(data);
            else
                return checkRead(bs->Read(data));
            return true;
        }

        const static uint32_t maxStrSize = 64 * 1024; // 64 KiB
        const static uint32_t maxRefIdSize = 256; // each id received is kept until the program ends

        bool RW(std::string &str, bool write, bool compress = false, std::string::size_type maxSize = maxStrSize)
        {
            bool res = true;
            if (write)
            {
                if (compress)
                    RakNet::RakString::SerializeCompressed(str.substr(0, maxSize).c_str(), bs); // todo: remove extra copy of string
                else
                {
                    RakNet::RakString rstr;
                    rstr.AppendBytes(str.c_str(), str.size() > maxSize ? maxSize : str.size());
                    bs->Write(rstr);
                }
            }
            else
            {
                RakNet::RakString rstr;
                if (compress)
                    res = rstr.DeserializeCompressed(bs);
                else
                    res = bs->Read(rstr);

                if (res)
                {
                    rstr.Truncate(rstr.GetLength() > maxSize ? maxSize : rstr.GetLength());
                    str = rstr.C_String();
                }
                else
                    str = std::string();
            }
            return checkRead(res);
        }

        bool RW(ESM::RefId &refId, bool write, bool compress = false)
        {
            if (write)
            {
                // tes3mp change (coop 0.52): records created on this client (enchantments, spells, potions...) have
                // generated ids ("Generated:0x..."), which getRefIdString() refuses with an exception.
                // TES3MP 0.8.1 sent its own "$dynamic" ids as plain text: do the same with the text form,
                // which the server only uses to link an item to the enchantment sent just before it.
                std::string str = refId.is<ESM::StringRefId>() || refId.empty() ? refId.getRefIdString()
                                                                                : refId.serializeText();
                return RW(str, write, compress);
            }
            else
            {
                std::string str;
                bool res = RW(str, write, compress, maxRefIdSize);
                if (res)
                    refId = ESM::RefId::stringRefId(str);
                return res;
            }
        }

        bool RW(ESM::Path& path, bool write, bool compress = false)
        {
            if (write)
            {
                std::string value = path.getOriginal();
                return RW(value, write, compress);
            }

            std::string value;
            const bool result = RW(value, write, compress);
            if (result)
                path = std::move(value);
            return result;
        }

    protected:
        uint8_t packetID;
        PacketReliability reliability;
        PacketPriority priority;
        int8_t orderChannel;
        RakNet::BitStream *bsRead, *bsSend, *bs;
        RakNet::RakPeerInterface *peer;
        RakNet::RakNetGUID guid;
        bool packetValid;
    };
}

#endif //OPENMW_BASEPACKET_HPP
