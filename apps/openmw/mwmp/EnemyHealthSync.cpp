#include "EnemyHealthSync.hpp"

#include <MyGUI_ProgressBar.h>

#include <components/openmw-mp/Base/BaseStructs.hpp>
#include <components/settings/values.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/windowmanager.hpp"

#include "../mwgui/hud.hpp"

#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"

#include "../mwworld/class.hpp"
#include "../mwworld/worldmodel.hpp"

#include "CellController.hpp"
#include "DedicatedActor.hpp"
#include "GameSettingsSync.hpp"
#include "LocalActor.hpp"
#include "Main.hpp"
#include "PlayerRegistry.hpp"

bool mwmp::EnemyHealthSync::isEnabled()
{
    return GameSettingsSync::getCoopSetting(GameSettingsSync::SETTING_SHARE_ENEMY_HEALTH, false);
}

void mwmp::EnemyHealthSync::onAttack(const Attack& attack)
{
    if (!attack.isHit || attack.target.isPlayer || !isEnabled())
        return;

    CellController* controller = Main::get().getCellController();
    if (controller->isLocalActor(attack.target.refNum, attack.target.mpNum))
        show(controller->getLocalActor(attack.target.refNum, attack.target.mpNum)->getPtr());
    else if (controller->isDedicatedActor(attack.target.refNum, attack.target.mpNum))
        show(controller->getDedicatedActor(attack.target.refNum, attack.target.mpNum)->getPtr());
}

void mwmp::EnemyHealthSync::onSpell(const MWWorld::Ptr& caster, const MWWorld::Ptr& victim)
{
    if (!caster.isEmpty() && PlayerRegistry::isDedicatedPlayer(caster) && isEnabled())
        show(victim);
}

void mwmp::EnemyHealthSync::show(const MWWorld::Ptr& victim)
{
    const MWWorld::Ptr player = MWMechanics::getPlayer();
    if (victim.isEmpty() || victim == player || PlayerRegistry::isDedicatedPlayer(victim)
        || victim.getClass().getCreatureStats(victim).isDead())
        return;

    const float range = static_cast<float>(Settings::game().mActorsProcessingRange);
    const osg::Vec3f distance = victim.getRefData().getPosition().asVec3() - player.getRefData().getPosition().asVec3();
    if (distance.length2() > range * range)
        return;

    MWBase::WindowManager* windowManager = MWBase::Environment::get().getWindowManager();
    MWGui::HUD* hud = windowManager->getHud();
    if (hud == nullptr)
        return;

    if (hud->mEnemyHealth->getVisible() && hud->mEnemyActor != victim.getCellRef().getRefNum())
    {
        const MWWorld::Ptr shown = MWBase::Environment::get().getWorldModel()->getPtr(hud->mEnemyActor);
        if (!shown.isEmpty() && !shown.getClass().getCreatureStats(shown).isDead())
            return;
    }

    windowManager->setEnemy(victim);
}
