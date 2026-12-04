#ifndef OPENMW_MWMP_CLIENTEXTENSION_HPP
#define OPENMW_MWMP_CLIENTEXTENSION_HPP

#include <osg/Vec3f>

#include "../mwworld/ptr.hpp"

namespace mwmp
{
    /*
        tes3mp addition (coop 0.52): optional client extension point. The default implementation
        (ClientExtensionNone.cpp) does nothing; a build configured with TES3MP_CLIENT_EXTENSION_DIR compiles the
        sources of that directory instead (for example local diagnostic or automation tools).
    */
    class ClientExtension
    {
    public:
        // Called every frame, also while the server browser is shown
        static void update(float dt);
        // True when an extension is driving this client
        static bool isActive();
        // Log level of diagnostic traces a player does not need (VERBOSE without an extension)
        static int traceLevel();
        // Called for every projectile or magic bolt impact; kind: arrow, bolt, touch
        static void logShotHit(
            const char* kind, const MWWorld::Ptr& caster, const MWWorld::Ptr& target, const osg::Vec3f& position);
    };
}

#endif
