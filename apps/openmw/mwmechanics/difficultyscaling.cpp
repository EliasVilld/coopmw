#include "difficultyscaling.hpp"

#include <algorithm>

#include <components/settings/values.hpp>


    /*
    Start of tes3mp addition

    Include additional headers for multiplayer purposes
*/
#include "../mwmp/Main.hpp"
#include "../mwmp/LocalPlayer.hpp"
/* End of tes3mp addition */
#include "../mwbase/environment.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/ptr.hpp"

#include "actorutil.hpp"

float scaleDamage(float damage, const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim)
{
    const MWWorld::Ptr& player = MWMechanics::getPlayer();

    static const float fDifficultyMult
        = MWBase::Environment::get().getESMStore()->get<ESM::GameSetting>().find("fDifficultyMult")->mValue.getFloat();

    /*
        Start of tes3mp change (major)

        Use difficulty setting received from server instead of basing it on client settings

        (coop 0.52, P60 : bloc 0.8.1 perdu a la fusion ; chaque joueur gardait sa propre difficulte)
    */
    const int difficultySetting = std::clamp(mwmp::Main::get().getLocalPlayer()->difficulty, -500, 500);
    const float difficultyTerm = 0.01f * difficultySetting;
    /* End of tes3mp change (major) */

    float x = 0;
    if (victim == player)
    {
        if (difficultyTerm > 0)
            x = fDifficultyMult * difficultyTerm;
        else
            x = difficultyTerm / fDifficultyMult;
    }
    else if (attacker == player)
    {
        if (difficultyTerm > 0)
            x = -difficultyTerm / fDifficultyMult;
        else
            x = fDifficultyMult * (-difficultyTerm);
    }

    damage *= 1 + x;
    return damage;
}
