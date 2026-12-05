#ifndef OPENMW_MWMP_ANIMLOG_HPP
#define OPENMW_MWMP_ANIMLOG_HPP

#include <string>
#include <string_view>

namespace MWRender
{
    struct AnimPriority;
}

namespace MWWorld
{
    class Ptr;
}

namespace mwmp
{
    /*
        Animation diagnostics. Every animation group started on a watched actor is written to the
        client log as "[ANIM] play ...". Actors are watched by record id ("imperial guard"), so the same actor is
        followed on every client; "all" watches every actor. Watch list: the test client command "q animlog", or the
        environment variable TES3MP_ANIM_LOG (comma-separated record ids, or "all") for a played test.
    */
    class AnimLog
    {
    public:
        // Called by MWRender::Animation::play
        static void onPlay(const MWWorld::Ptr& ptr, std::string_view group, const MWRender::AnimPriority& priority,
            int blendMask, std::string_view start, std::string_view stop, float startpoint, unsigned int loops);

        // Called by MWMechanics::CharacterController::update: logs each change of movement state (turn, walk...)
        static void onMoveState(const MWWorld::Ptr& ptr, int moveState, float rotation, float effectiveRotation);

        // Test client commands "q animlog <record id>|all on|off" and "q anims <target>"
        static std::string setWatch(const std::string& refId, bool on);
        static std::string describe(const MWWorld::Ptr& ptr);
        static std::string role(const MWWorld::Ptr& ptr);
    };
}

#endif
