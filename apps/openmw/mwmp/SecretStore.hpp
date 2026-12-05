#ifndef OPENMW_MWMP_SECRETSTORE_HPP
#define OPENMW_MWMP_SECRETSTORE_HPP

#include <string>

namespace mwmp
{
    // Values kept on disk only in a form that the user's own Windows account can read back (DPAPI, user scope),
    // never in clear. Not available elsewhere: nothing is kept then.
    class SecretStore
    {
    public:
        static bool available();
        // The value protected, as Base64; empty on failure. entropy: what the value belongs to (it must be given
        // again to read it back)
        static std::string protect(const std::string& value, const std::string& entropy);
        // The value read back; empty when it cannot be (another Windows account, altered, other entropy)
        static std::string unprotect(const std::string& stored, const std::string& entropy);
    };
}

#endif
