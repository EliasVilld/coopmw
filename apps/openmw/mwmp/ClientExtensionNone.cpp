#include "ClientExtension.hpp"

#include <components/openmw-mp/TimedLog.hpp>

// tes3mp addition (coop 0.52): default client extension, used when TES3MP_CLIENT_EXTENSION_DIR is not set

void mwmp::ClientExtension::update(float) {}

bool mwmp::ClientExtension::isActive()
{
    return false;
}

int mwmp::ClientExtension::traceLevel()
{
    return TimedLog::LOG_VERBOSE;
}

void mwmp::ClientExtension::logShotHit(const char*, const MWWorld::Ptr&, const MWWorld::Ptr&, const osg::Vec3f&) {}
