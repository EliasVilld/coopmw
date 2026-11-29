#include "summoning.hpp"

#include <components/debug/debuglog.hpp>
#include <components/esm/refid.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadstat.hpp>
#include <components/misc/resourcehelpers.hpp>

/*
    Start of tes3mp addition

    Include additional headers for multiplayer purposes
*/
#include <components/openmw-mp/TimedLog.hpp>
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmp/Main.hpp"
#include "../mwmp/Networking.hpp"
#include "../mwmp/CellController.hpp"
#include "../mwmp/ObjectList.hpp"
/* End of tes3mp addition */

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/world.hpp"

#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/manualref.hpp"
#include "../mwworld/worldmodel.hpp"

#include "../mwrender/animation.hpp"

#include "actorutil.hpp"
#include "aifollow.hpp"
#include "creaturestats.hpp"

namespace MWMechanics
{

    bool isSummoningEffect(ESM::RefId effectId)
    {
        if (effectId.empty())
            return false;
        static const std::array<ESM::RefId, 22> summonEffects{
            ESM::MagicEffect::SummonAncestralGhost,
            ESM::MagicEffect::SummonBonelord,
            ESM::MagicEffect::SummonBonewalker,
            ESM::MagicEffect::SummonCenturionSphere,
            ESM::MagicEffect::SummonClannfear,
            ESM::MagicEffect::SummonDaedroth,
            ESM::MagicEffect::SummonDremora,
            ESM::MagicEffect::SummonFabricant,
            ESM::MagicEffect::SummonFlameAtronach,
            ESM::MagicEffect::SummonFrostAtronach,
            ESM::MagicEffect::SummonGoldenSaint,
            ESM::MagicEffect::SummonGreaterBonewalker,
            ESM::MagicEffect::SummonHunger,
            ESM::MagicEffect::SummonScamp,
            ESM::MagicEffect::SummonSkeletalMinion,
            ESM::MagicEffect::SummonStormAtronach,
            ESM::MagicEffect::SummonWingedTwilight,
            ESM::MagicEffect::SummonWolf,
            ESM::MagicEffect::SummonBear,
            ESM::MagicEffect::SummonBonewolf,
            ESM::MagicEffect::SummonCreature04,
            ESM::MagicEffect::SummonCreature05,
        };
        return (std::find(summonEffects.begin(), summonEffects.end(), effectId) != summonEffects.end());
    }

    static const std::map<ESM::RefId, ESM::RefId>& getSummonMap()
    {
        static std::map<ESM::RefId, ESM::RefId> summonMap;

        if (summonMap.size() > 0)
            return summonMap;

        const std::map<ESM::RefId, std::string_view> summonMapToGameSetting{
            { ESM::MagicEffect::SummonAncestralGhost, "sMagicAncestralGhostID" },
            { ESM::MagicEffect::SummonBonelord, "sMagicBonelordID" },
            { ESM::MagicEffect::SummonBonewalker, "sMagicLeastBonewalkerID" },
            { ESM::MagicEffect::SummonCenturionSphere, "sMagicCenturionSphereID" },
            { ESM::MagicEffect::SummonClannfear, "sMagicClannfearID" },
            { ESM::MagicEffect::SummonDaedroth, "sMagicDaedrothID" },
            { ESM::MagicEffect::SummonDremora, "sMagicDremoraID" },
            { ESM::MagicEffect::SummonFabricant, "sMagicFabricantID" },
            { ESM::MagicEffect::SummonFlameAtronach, "sMagicFlameAtronachID" },
            { ESM::MagicEffect::SummonFrostAtronach, "sMagicFrostAtronachID" },
            { ESM::MagicEffect::SummonGoldenSaint, "sMagicGoldenSaintID" },
            { ESM::MagicEffect::SummonGreaterBonewalker, "sMagicGreaterBonewalkerID" },
            { ESM::MagicEffect::SummonHunger, "sMagicHungerID" },
            { ESM::MagicEffect::SummonScamp, "sMagicScampID" },
            { ESM::MagicEffect::SummonSkeletalMinion, "sMagicSkeletalMinionID" },
            { ESM::MagicEffect::SummonStormAtronach, "sMagicStormAtronachID" },
            { ESM::MagicEffect::SummonWingedTwilight, "sMagicWingedTwilightID" },
            { ESM::MagicEffect::SummonWolf, "sMagicCreature01ID" },
            { ESM::MagicEffect::SummonBear, "sMagicCreature02ID" },
            { ESM::MagicEffect::SummonBonewolf, "sMagicCreature03ID" },
            { ESM::MagicEffect::SummonCreature04, "sMagicCreature04ID" },
            { ESM::MagicEffect::SummonCreature05, "sMagicCreature05ID" },
        };

        for (const auto& it : summonMapToGameSetting)
        {
            const MWWorld::ESMStore& store = *MWBase::Environment::get().getESMStore();
            const ESM::GameSetting* gmst = store.get<ESM::GameSetting>().search(it.second);
            if (gmst)
                summonMap[it.first] = ESM::RefId::stringRefId(gmst->mValue.getString());
            else
                Log(Debug::Error) << "Could not find summoned creature ID for effect " << it.first;
        }
        return summonMap;
    }

    ESM::RefId getSummonedCreature(ESM::RefId effectId)
    {
        const auto& summonMap = getSummonMap();
        auto it = summonMap.find(effectId);
        if (it != summonMap.end())
        {
            return it->second;
        }
        return ESM::RefId();
    }

    ESM::RefNum summonCreature(ESM::RefId effectId, const MWWorld::Ptr& summoner, const ESM::RefId& sourceSpellId,
        float duration)
    {
        const ESM::RefId& creatureID = getSummonedCreature(effectId);
        ESM::RefNum creature;
        if (!creatureID.empty())
        {
            /*
                Start of tes3mp change (major)

                (coop 0.52, d'apres 0.8.1) The creature is created by the server for everyone:
                - summoner controlled by another client (dedicated player or actor) : nothing here, the
                  creature arrives with an ID_OBJECT_SPAWN packet;
                - summoner controlled here (local player or local actor) : place the creature to get its
                  position, send it with an ID_OBJECT_SPAWN packet, then delete it. The server's copy is
                  linked to this summon effect when it arrives (ObjectList::spawnObjects)
            */
            auto* cellController = mwmp::Main::get().getCellController();
            const bool summonerIsPlayer = summoner == MWMechanics::getPlayer();
            if (!summonerIsPlayer && !cellController->isLocalActor(summoner))
                return creature;

            try
            {
                auto world = MWBase::Environment::get().getWorld();
                MWWorld::ManualRef ref(world->getStore(), creatureID, 1);
                MWWorld::Ptr placed = world->safePlaceObject(ref.getPtr(), summoner, summoner.getCell(), 0, 120.f);

                mwmp::ObjectList* objectList = mwmp::Main::get().getNetworking()->getObjectList();
                objectList->reset();
                objectList->packetOrigin = mwmp::CLIENT_GAMEPLAY;
                const std::string spellId = sourceSpellId.is<ESM::StringRefId>() || sourceSpellId.empty()
                    ? sourceSpellId.getRefIdString()
                    : sourceSpellId.serializeText();
                objectList->addObjectSpawn(
                    placed, summoner, spellId, ESM::MagicEffect::refIdToIndex(effectId), duration);
                objectList->sendObjectSpawn();

                world->deleteObject(placed);
            }
            catch (std::exception& e)
            {
                Log(Debug::Error) << "Failed to send summoned creature: " << e.what();
            }

            // Keep the effect without creature until the server's copy arrives
            summoner.getClass().getCreatureStats(summoner).getSummonedCreatureMap().emplace(effectId, creature);
            return creature;
            /* End of tes3mp change (major) */

        }
        return creature;
    }

    void updateSummons(const MWWorld::Ptr& summoner, bool cleanup)
    {
        MWMechanics::CreatureStats& creatureStats = summoner.getClass().getCreatureStats(summoner);
        auto& creatureMap = creatureStats.getSummonedCreatureMap();

        if (!cleanup)
            return;

        for (auto it = creatureMap.begin(); it != creatureMap.end();)
        {
            if (!it->second.isSet())
            {
                // Keep the spell effect active if we failed to spawn anything
                it++;
                continue;
            }
            MWWorld::Ptr ptr = MWBase::Environment::get().getWorldModel()->getPtr(it->second);
            if (!ptr.isEmpty() && ptr.getClass().getCreatureStats(ptr).isDead()
                && ptr.getClass().getCreatureStats(ptr).isDeathAnimationFinished())
            {
                // Purge the magic effect so a new creature can be summoned if desired
                auto summon = *it;
                creatureMap.erase(it++);
                purgeSummonEffect(summoner, summon);
            }
            else
                ++it;
        }
    }

    void purgeSummonEffect(const MWWorld::Ptr& summoner, const std::pair<ESM::RefId, ESM::RefNum>& summon)
    {
        auto& creatureStats = summoner.getClass().getCreatureStats(summoner);
        creatureStats.getActiveSpells().purge(
            [summon](const auto& spell, const auto& effect) {
                return effect.mEffectId == summon.first && effect.getActor() == summon.second;
            },
            summoner);

        MWBase::Environment::get().getMechanicsManager()->cleanupSummonedCreature(summon.second);
    }
}
