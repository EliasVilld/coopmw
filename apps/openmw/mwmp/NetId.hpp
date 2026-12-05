#ifndef OPENMW_MWMP_NETID_HPP
#define OPENMW_MWMP_NETID_HPP

#include <string>

#include <components/esm/refid.hpp>

namespace mwmp
{
    // Id of an object or inventory item for a packet. A record created in game (Lua mod: world.createRecord,
    // items enchanted before the server's answer) has a generated id, which getRefIdString refuses (an exception
    // that interrupts the frame): text form, as RW(ESM::RefId&)
    inline std::string netId(const ESM::RefId& id)
    {
        return id.is<ESM::StringRefId>() || id.empty() ? id.getRefIdString() : id.serializeText();
    }
}

#endif // OPENMW_MWMP_NETID_HPP
