#include "HitResult.hpp"

#include <chrono>
#include <mutex>
#include <cmath>
#include <sstream>
#include <vector>
#include <stdexcept>

#include <components/fallback/fallback.hpp>
#include <components/lua/storage.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/rng.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/vfs/pathutil.hpp>
#include <components/sceneutil/positionattitudetransform.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwlua/luamanagerimp.hpp"
#include "../mwlua/object.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/inventorystore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/scene.hpp"

#include "CellController.hpp"
#include "CombatSync.hpp"
#include "CoopChannel.hpp"
#include "DedicatedPlayer.hpp"
#include "LuaCoop.hpp"
#include "LocalPlayer.hpp"
#include "Main.hpp"
#include "ActorSync.hpp"
#include "NetId.hpp"
#include "PlayerRegistry.hpp"

namespace
{
    // Hits predicted by the local player ("Health Damage" already played), waiting for their hit result
    struct Prediction
    {
        MWWorld::Ptr mVictim;
        std::chrono::steady_clock::time_point mAt;
    };
    std::vector<Prediction> sPredictions;

    // Hit results encoded by the Lua update (worker thread), sent by the main thread (HitResult::flush)
    std::mutex sOutboxMutex;
    std::vector<std::pair<std::string, bool>> sOutbox;
    constexpr std::chrono::seconds sPredictionTimeout{ 3 };
    // Margin kept inside the shield angle limits (positions of a copy lag a little)
    constexpr float sAngleMarginDegrees = 15.f;

    // Same early returns as MWMechanics::blockMeleeAttack (combat.cpp), only those this client sees reliably on a copy
    bool blockImpossible(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim, MWMechanics::DamageSourceType sourceType)
    {
        if (sourceType != MWMechanics::DamageSourceType::Melee)
            return true;
        if (!victim.getClass().hasInventoryStore(victim))
            return true;
        const MWMechanics::CreatureStats& stats = victim.getClass().getCreatureStats(victim);
        if (stats.getKnockedDown() || stats.isParalyzed())
            return true;
        MWWorld::InventoryStore& inv = victim.getClass().getInventoryStore(victim);
        const MWWorld::ContainerStoreIterator shield = inv.getSlot(MWWorld::InventoryStore::Slot_CarriedLeft);
        if (shield == inv.end() || shield->getType() != ESM::Armor::sRecordId)
            return true;
        if (!victim.getRefData().getBaseNode())
            return false;
        const osg::Vec3f toAttacker
            = attacker.getRefData().getPosition().asVec3() - victim.getRefData().getPosition().asVec3();
        const osg::Vec3f facing = victim.getRefData().getBaseNode()->getAttitude() * osg::Vec3f(0, 1, 0);
        const osg::Vec3f up(0, 0, 1);
        const float angle = osg::RadiansToDegrees(std::atan2(up * (toAttacker ^ facing), toAttacker * facing));
        const auto& gmst = MWBase::Environment::get().getESMStore()->get<ESM::GameSetting>();
        const float left = gmst.find("fCombatBlockLeftAngle")->mValue.getFloat();
        const float right = gmst.find("fCombatBlockRightAngle")->mValue.getFloat();
        return angle < left - sAngleMarginDegrees || angle > right + sAngleMarginDegrees;
    }

    // Takes the prediction made for this victim, if any (expired ones dropped)
    bool takePrediction(const MWWorld::Ptr& victim)
    {
        const auto now = std::chrono::steady_clock::now();
        bool found = false;
        for (auto it = sPredictions.begin(); it != sPredictions.end();)
        {
            if (now - it->mAt > sPredictionTimeout)
                it = sPredictions.erase(it);
            else if (!found && it->mVictim == victim)
            {
                it = sPredictions.erase(it);
                found = true;
            }
            else
                ++it;
        }
        return found;
    }

    MWWorld::Ptr ptrOf(const sol::object& object)
    {
        if (object.is<MWLua::LObject>())
            return object.as<MWLua::LObject>().ptr();
        if (object.is<MWLua::GObject>())
            return object.as<MWLua::GObject>().ptr();
        throw std::runtime_error("openmw.coop._sendHitResult: a game object is expected");
    }

    // The connection of a player, the same for every client: their character's name may differ from their account's
    std::string playerId(const RakNet::RakNetGUID& guid)
    {
        return std::to_string(guid.g);
    }

    // The victim key sent with the result: "" for the local player (identified by the result's "player"), the key of
    // DispositionSync::keyOf for an actor simulated here ("<mpRefNum>-<mpNum> <refId>"); false for a copy
    bool ownerKey(const MWWorld::Ptr& actor, std::string& key)
    {
        if (actor == MWMechanics::getPlayer())
        {
            key.clear();
            return true;
        }
        if (!mwmp::Main::get().getCellController()->isLocalActor(actor))
            return false;
        const MWWorld::CellRef& ref = actor.getCellRef();
        key = std::to_string(ref.getMpRefNum()) + "-" + std::to_string(ref.getMpNum()) + " "
            + mwmp::netId(ref.getRefId());
        return true;
    }

    MWWorld::Ptr findVictim(const std::string& victimPlayer, const std::string& key)
    {
        if (key.empty())
        {
            for (const auto& [guid, player] : mwmp::PlayerRegistry::getPlayers())
                if (player != nullptr && playerId(player->guid) == victimPlayer)
                    return player->getPtr();
            return {};
        }
        unsigned int refNum = 0;
        unsigned int mpNum = 0;
        char dash = 0;
        std::istringstream stream(key);
        if (!(stream >> refNum >> dash >> mpNum) || dash != '-')
            return {};
        std::string refId;
        std::getline(stream >> std::ws, refId);
        if (refId.empty())
            return {};
        for (MWWorld::CellStore* cellStore : MWBase::Environment::get().getWorldScene()->getActiveCells())
        {
            const MWWorld::Ptr ptr = cellStore->searchExact(refNum, mpNum, ESM::RefId::stringRefId(refId), true);
            if (!ptr.isEmpty())
                return ptr;
        }
        return {};
    }

    // The player's setting of the client that replays (solo rule of local.lua: no blood on a player unless enabled)
    bool bloodOnPlayers(MWLua::LuaManager& manager, sol::state_view lua)
    {
        try
        {
            sol::userdata section = manager.coopGlobalStorage().getReadOnlySection(lua.lua_state(), "SettingsOMWCombat");
            sol::protected_function get = section["get"];
            sol::protected_function_result value = get(section, "spawnBloodEffectsOnPlayer");
            return value.valid() && value.get_type() == sol::type::boolean && value.get<bool>();
        }
        catch (const std::exception&)
        {
            return false;
        }
    }

    void playSound(const MWWorld::Ptr& victim, const char* sound)
    {
        MWBase::Environment::get().getSoundManager()->playSound3D(victim, ESM::RefId::stringRefId(sound), 1.f, 1.f);
    }

    // Same rules as scripts/omw/coop/hitfeedback.lua, for a remote player (no local scripts)
    std::string applyInCpp(MWLua::LuaManager& manager, sol::state_view lua, const MWWorld::Ptr& victim,
        const sol::table& result)
    {
        const bool muted = result.get_or("muted", false);
        const bool predicted = result.get_or("predicted", false);
        if (!result.get_or("successful", false))
        {
            if (result.get_or("missSound", false))
                playSound(victim, "miss");
            return "miss";
        }
        const std::string armor = result.get_or<std::string>("armorSkill", "");
        if (!armor.empty() && !muted)
            playSound(victim,
                armor == "lightarmor" ? "Light Armor Hit"
                    : armor == "mediumarmor" ? "Medium Armor Hit"
                    : armor == "heavyarmor" ? "Heavy Armor Hit"
                    : "Hand To Hand Hit");
        const double damage = result.get_or("damage", 0.0);
        std::string blood = "none";
        if (damage > 0)
        {
            if (!muted && !predicted)
                playSound(victim, "Health Damage");
            const sol::optional<sol::table> hitPos = result["hitPos"];
            if (hitPos && bloodOnPlayers(manager, lua))
            {
                const osg::Vec3f position(hitPos->get_or(1, 0.f), hitPos->get_or(2, 0.f), hitPos->get_or(3, 0.f));
                const int bloodType = victim.get<ESM::NPC>()->mBase->mBloodType;
                std::string texture{ Fallback::Map::getString("Blood_Texture_" + std::to_string(bloodType)) };
                if (texture.empty())
                    texture = Fallback::Map::getString("Blood_Texture_0");
                const std::string model{ Fallback::Map::getString(
                    "Blood_Model_" + std::to_string(Misc::Rng::rollDice(3))) };
                if (!model.empty())
                {
                    MWBase::Environment::get().getWorld()->spawnEffect(
                        Misc::ResourceHelpers::correctMeshPath(VFS::Path::Normalized(model)), texture, position, 1.f,
                        false, false);
                    blood = model;
                }
            }
            else if (hitPos)
                blood = "off (spawnBloodEffectsOnPlayer)";
        }
        std::string recovery = "no";
        MWMechanics::CreatureStats& stats = victim.getClass().getCreatureStats(victim);
        if (result.get_or("staggered", false) && !result.get_or("knockdown", false) && !stats.getKnockedDown())
        {
            stats.setHitRecovery(true);
            recovery = "set";
        }
        return std::string(predicted ? "predicted, " : "") + "damage " + std::to_string(damage) + ", armor " + (armor.empty() ? std::string("none") : armor)
            + ", blood " + blood + ", recovery " + recovery;
    }
}

void mwmp::HitResult::addToApi(sol::table& api, MWLua::LuaManager* manager)
{
    api["_sendHitResult"] = [manager](const sol::object& actorObject, sol::table result, const sol::object& attackerObject) {
        std::string key;
        if (!ownerKey(ptrOf(actorObject), key))
            return false;
        result["victim"] = key;
        if (key.empty())
            result["player"] = playerId(mwmp::Main::get().getLocalPlayer()->guid);
        // a player attacker: its client predicted the hit sound
        if (attackerObject.valid() && attackerObject != sol::lua_nil)
        {
            const MWWorld::Ptr attacker = ptrOf(attackerObject);
            if (attacker == MWMechanics::getPlayer())
                result["attacker"] = playerId(mwmp::Main::get().getLocalPlayer()->guid);
            else if (mwmp::DedicatedPlayer* player = mwmp::PlayerRegistry::getPlayer(attacker))
                result["attacker"] = playerId(player->guid);
        }
        const bool successful = result.get_or("successful", false);
        std::string wire = LuaCoop::encode(result);
        // Sent by the main thread right after this Lua update (flush), Lua may run in the worker thread
        std::lock_guard<std::mutex> lock(sOutboxMutex);
        sOutbox.emplace_back(std::move(wire), successful);
        return true;
    };
}

void mwmp::HitResult::flush()
{
    std::vector<std::pair<std::string, bool>> outbox;
    {
        std::lock_guard<std::mutex> lock(sOutboxMutex);
        outbox.swap(sOutbox);
    }
    for (const auto& [wire, successful] : outbox)
        if (CoopChannel::send(Channel, wire))
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[HITRESULT] sent %s", successful ? "hit" : "miss");
}

void mwmp::HitResult::predict(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim, bool successful, float damage,
    bool isHealth, MWMechanics::DamageSourceType sourceType)
{
    if (attacker != MWMechanics::getPlayer() || !successful || damage <= 0.f || !isHealth)
        return;
    if (CombatSync::isPvpBlocked(attacker, victim))
    {
        LOG_APPEND(TimedLog::LOG_INFO, "- [HITRESULT] not predicted (PvP not allowed)");
        return;
    }
    if (!blockImpossible(attacker, victim, sourceType))
    {
        LOG_APPEND(TimedLog::LOG_INFO, "- [HITRESULT] not predicted (block possible)");
        return;
    }
    playSound(victim, "Health Damage");
    sPredictions.push_back({ victim, std::chrono::steady_clock::now() });
    LOG_APPEND(TimedLog::LOG_INFO, "- [HITRESULT] predicted (Health Damage played)");
}

void mwmp::HitResult::apply(
    MWLua::LuaManager& manager, sol::state_view lua, const std::string& sender, const sol::object& payload)
{
    if (payload.get_type() != sol::type::table)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "[HITRESULT] received from %s: not a table, ignored", sender.c_str());
        return;
    }
    const sol::table result = payload.as<sol::table>();
    const std::string key = result.get_or<std::string>("victim", "");
    const char* kind = result.get_or("successful", false) ? "hit" : "miss";
    const MWWorld::Ptr victim = findVictim(result.get_or<std::string>("player", ""), key);
    const bool remotePlayer = !victim.isEmpty() && PlayerRegistry::isDedicatedPlayer(victim);
    if (victim.isEmpty() || (!remotePlayer && !::mwmp::ActorSync::isCopy(victim)))
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[HITRESULT] received %s from %s for '%s': no copy here, ignored",
            kind, sender.c_str(), key.c_str());
        return;
    }
    // Only the result of the local player's own hit consumes its prediction
    sol::table mutableResult = result;
    if (result.get_or<std::string>("attacker", "") == playerId(mwmp::Main::get().getLocalPlayer()->guid)
        && takePrediction(victim))
    {
        mutableResult["predicted"] = true;
        if (!result.get_or("successful", false) || result.get_or("damage", 0.0) <= 0)
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "[HITRESULT] predicted hit was a %s at the victim's owner", kind);
    }
    if (!remotePlayer)
    {
        manager.sendLocalEvent(victim, "CoopHitResult", result);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[HITRESULT] received %s from %s for %s, applied by Lua%s", kind,
            sender.c_str(), key.c_str(), mutableResult.get_or("predicted", false) ? " (predicted)" : "");
        return;
    }
    const std::string done = applyInCpp(manager, lua, victim, result);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[HITRESULT] received %s from %s for the player, applied by C++ (%s)",
        kind, sender.c_str(), done.c_str());
}
