#ifndef OPENMW_MWMP_ENEMYHEALTHSYNC_HPP
#define OPENMW_MWMP_ENEMYHEALTHSYNC_HPP

namespace MWWorld
{
    class Ptr;
}

namespace mwmp
{
    class Attack;

    // The health bar of the HUD also shows an enemy that another player hits nearby, if the server has it on
    // (config.shareEnemyHealth). It never replaces the bar of another enemy that is still shown, so the one this player
    // fights stays.
    class EnemyHealthSync
    {
    public:
        // Another player's attack is received
        static void onAttack(const Attack& attack);
        // A spell changes the health of an actor
        static void onSpell(const MWWorld::Ptr& caster, const MWWorld::Ptr& victim);

    private:
        static bool isEnabled();
        static void show(const MWWorld::Ptr& victim);
    };
}

#endif // OPENMW_MWMP_ENEMYHEALTHSYNC_HPP
