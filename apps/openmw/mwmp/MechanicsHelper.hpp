#ifndef OPENMW_MECHANICSHELPER_HPP
#define OPENMW_MECHANICSHELPER_HPP

#include <components/openmw-mp/Base/BaseStructs.hpp>

#include "../mwworld/containerstore.hpp"
#include "../mwworld/timestamp.hpp"
#include "../mwmechanics/activespells.hpp"
#include "../mwmechanics/damagesourcetype.hpp"

#include <osg/Quat>
#include <osg/Vec3f>


namespace MWRender
{
    class Animation;
}

namespace MWPhysics
{
    class PhysicsSystem;
}

namespace MechanicsHelper
{
    // coop 0.52 (P57) : identifiant d'objet ou d'objet d'inventaire pour un paquet. Un enregistrement cree en jeu
    // (mod Lua : world.createRecord, objets enchantes avant la reponse du serveur) a un identifiant genere, que
    // getRefIdString refuse (exception qui interrompt l'image) : forme texte, comme RW(ESM::RefId&)
    inline std::string netId(const ESM::RefId& id)
    {
        return id.is<ESM::StringRefId>() || id.empty() ? id.getRefIdString() : id.serializeText();
    }

    osg::Vec3f getLinearInterpolation(osg::Vec3f start, osg::Vec3f end, float percent);
    ESM::Position getPositionFromVector(osg::Vec3f vector);

    void spawnLeveledCreatures(MWWorld::CellStore* cellStore);

    bool isUsingRangedWeapon(const MWWorld::Ptr& ptr);

    // coop 0.52 (T55, F11): a copy of an actor whose authority is another client (DedicatedActor)
    bool isCopy(const MWWorld::Ptr& actor);
    // coop 0.52 (P93): a copy teleported to another cell records it on its DedicatedActor (cell change approved)
    void onCopyCellChange(const MWWorld::Ptr& actor, MWWorld::CellStore* cell);

    mwmp::Attack *getLocalAttack(const MWWorld::Ptr& ptr);
    mwmp::Attack *getDedicatedAttack(const MWWorld::Ptr& ptr);

    // P120 : what scripts and the character controller should read as "AI enabled". In multiplayer the global
    // AI flag stays off (0.8.1 legacy) while local actors run their AI, so this is true; offline, the real flag.
    bool isAIEnabled();

    // P145: true when this client runs the AI of the actor: offline, or an actor we have authority over. The global
    // AI flag stays off online, which must not turn off collision avoidance for our own actors.
    bool isAIRunHere(const MWWorld::Ptr& ptr);

    // P145, D3 (user decision): "tai" and debug.toggleAI would turn the AI of every copied actor back on, against
    // the cell authority. True (logged) when the toggle is refused because we are online.
    bool isAIToggleBlocked();

    // P138: a local actor entering combat on its own (engageCombat, hit, crime) tells the other players; their copy
    // only goes into combat on ID_ACTOR_AI (combat music, AI.getTargets of the copy)
    void sendStartCombat(const MWWorld::Ptr& actor, const MWWorld::Ptr& target);

    // P117, P118: a quick key on an item or a magic item, used at once as in single player (OpenMW 0.52)
    void useQuickKeyItem(const MWWorld::Ptr& item, bool magic);

    // P118 (user decision of 03/12: every use feels instant): the local player uses an item at once, as in single
    // player (mods see the same pipeline); InventoryWindow::useItem then tells the server with the 0.8.1
    // ID_PLAYER_ITEM_USE packet, so the server scripts see the use. A server validator cannot undo it.
    void notifyItemUse(const MWWorld::Ptr& item);
    // P118: echo of ID_PLAYER_ITEM_USE for a use already made here (by refId: the item count it carries is the one
    // before the use): true, the echo is ignored (no second use)
    bool isEchoOfToldItemUse(const std::string& refId);
    // P118: an echo nobody asked for (a server script that makes the player use an item), applied as in 0.8.1
    void onItemUseEcho(const MWWorld::Ptr& item, bool magic, char drawState);

    // P81 : record the melee attack type chosen by the character controller of the local player or a local actor,
    // so the copies on other clients play the same one
    void recordLocalAttackType(const MWWorld::Ptr& ptr, const std::string& attackType);

    // P86 : send a local actor's attack packet at once (the release, like the press, so the copies hold it as long)
    void sendLocalAttackNow(const MWWorld::Ptr& actor, mwmp::Attack& attack);

    // P86 : tell a copied actor (DedicatedActor) that its character controller started winding up an attack, so it
    // releases the received press after as long as the authority held it (instant: animation without wind up)
    void notifyDedicatedWindUp(const MWWorld::Ptr& ptr, bool instant);

    // P89 : attack group of a non-bipedal creature (attack1/2/3, swimattack1/2/3) chosen from the melee attack type
    // (chop, slash, thrust: the one sent by the authority, or received by a copy), so both clients play the same
    // one; randomGroup (the engine's random choice) is kept when there is no type or no such group
    std::string chooseCreatureAttackGroup(const MWWorld::Ptr& ptr, std::string_view attackType,
        const std::string& randomGroup, const MWRender::Animation& animation);

    mwmp::Cast *getLocalCast(const MWWorld::Ptr& ptr);
    mwmp::Cast *getDedicatedCast(const MWWorld::Ptr& ptr);

    // coop 0.52 (P102): a scripted spell skips the success roll, and the release with it; send it anyway (always a
    // success, with its target) so that the copy casts the spell, as for a regular one
    void prepareScriptedCastRelease(const MWWorld::Ptr& caster, const MWWorld::Ptr& target);

    MWWorld::Ptr getPlayerPtr(const mwmp::Target& target);
    MWWorld::Ptr getTargetActorPtr(const mwmp::Target& target); // coop 0.52 (P101)

    mwmp::Item getItem(const MWWorld::Ptr& itemPtr, int count);

    // coop 0.52 : usure d'un outil (marteau, crochet, sonde) du joueur local, signalee au serveur.
    // Remplace setCharge(usesLeft) : envoie ADD de l'outil use puis REMOVE de l'ancien (seulement REMOVE
    // s'il est epuise ; l'appelant doit alors retirer l'outil avec avoidSendingInventoryPackets).
    void wearTool(const MWWorld::Ptr& tool, int usesLeft, bool sendToServer);

    // coop 0.52 : tueur d'un joueur ou acteur local (s'il n'est pas deja connu, ex. coup d'arme)
    void recordKiller(const MWWorld::Ptr& victim, const MWWorld::Ptr& killer);
    // coop 0.52 : envoie la mort du joueur local ou d'un acteur local avec l'animation choisie
    void sendLocalDeath(const MWWorld::Ptr& ptr, int deathState);
    // coop 0.52 (P109) : son d'action du joueur local (ramassage, recolte...) envoye aux autres
    void sendActionSound(const MWWorld::Ptr& actor, const ESM::RefId& soundId);
    // coop 0.52 : fin d'un sort actif du joueur local ou d'un acteur local, envoyee au serveur
    void sendSpellsActiveRemoval(const MWWorld::Ptr& ptr, const ESM::RefId& spellId, const ESM::RefId& activeSpellId);
    // P132 (T70): ActiveSpells::clear (load, death, rebuild of the player) sends nothing. The server is
    // the source on loading (its SET restores the spells: removals sent here erased them), and every client clears
    // its copy of a dying actor itself.
    struct SpellsActiveRemovalMute
    {
        SpellsActiveRemovalMute();
        ~SpellsActiveRemovalMute();
        bool mPrevious;
    };
    // coop 0.52 : identite reseau d'une instance de sort actif. Le format 0.8.1 n'a que l'horodatage de l'ajout : il
    // est unique par instance chez l'emetteur, renvoye tel quel au retrait, et sert d'identifiant chez le recepteur
    MWWorld::TimeStamp stampActiveSpellAddition(const ESM::RefId& activeSpellId);
    MWWorld::TimeStamp takeActiveSpellStamp(const ESM::RefId& activeSpellId);
    ESM::RefId findLocalActiveSpellByStamp(int day, double hour);
    ESM::RefId networkActiveSpellId(const std::string& spellId, int day, double hour);
    // coop 0.52 : animation de mort recue pour un joueur ou acteur distant (false s'il n'y en a pas)
    bool getRemoteDeathState(const MWWorld::Ptr& ptr, int& deathState);
    // coop 0.52 (P96): death start point, 1 (end of the animation) for a networked actor whose death animation
    // is already finished, as in 0.8.1, so a corpse lies down instead of replaying its fall
    float getDeathStartPoint(const MWWorld::Ptr& ptr, float startpoint);
    // coop 0.52 : debut et fin d'attaque du joueur local (arme degainee) prepares pour l'envoi, comme en 0.8.1
    void updatePlayerAttack(const MWWorld::Ptr& player, bool attackingOrSpell);
    // coop 0.52 : parade decidee par le client de l'attaquant (son jet, envoye dans le paquet d'attaque) ; pour un
    // attaquant distant, son resultat recu remplace le jet local, pour que les deux clients voient la meme parade
    bool resolveBlock(const MWWorld::Ptr& attacker, bool rolledBlock);
    // coop 0.52 : intention de deplacement (position, rotation) du joueur local ou d'un acteur local, lue par
    // updatePosition pour savoir s'il faut envoyer la position ; comme en 0.8.1 (perdu a la fusion)
    void updateLocalDirection(const MWWorld::Ptr& ptr, const float position[3], const float rotation[3]);
    // coop 0.52 : tir d'arc, d'arbalete ou d'arme de jet au lacher (comme en 0.8.1, perdu a la fusion). Tireur local :
    // arme, munition, puissance et origine du projectile preparees pour l'envoi. Tireur distant : puissance et origine
    // remplacees par celles recues. ammo est vide pour une arme de jet
    void updateRangedAttack(const MWWorld::Ptr& actor, const MWWorld::Ptr& weapon, const MWWorld::Ptr& ammo,
        float& attackStrength, osg::Vec3f& launchPos, osg::Quat& orient);
    // coop 0.52 : coup reussi sur un joueur distant (sans scripts Lua, donc sans onHit local) prepare pour l'envoi ;
    // le client de la victime applique les degats a reception
    // Actor moved to another cell by a script (PositionCell): ID_ACTOR_CELL_CHANGE, as in 0.8.1
    // targetCell/targetPos : the cell and position requested by the script. On a client without authority the
    // local move of a DedicatedActor is denied (World::moveObject), so the request itself is sent, as in 0.8.1
    void sendActorCellChangeIfMoved(const MWWorld::Ptr& actor, const ESM::Cell& originalCell, const ESM::Cell& targetCell,
        const ESM::Position& targetPos);

    // Collision of an item placed in the world when the server asks for it (ID_WORLD_COLLISION_OVERRIDE : all placed
    // objects, or some refIds), as the item classes did in 0.8.1 (their insertObject no longer exists in 0.52)
    // Collision of a remote player (or of any other actor) disabled by the server (ID_WORLD_COLLISION_OVERRIDE)
    bool isActorCollisionDisabled(const MWWorld::Ptr& ptr);

    void addPlacedObjectCollision(const MWWorld::Ptr& ptr, const std::string& mesh, const osg::Quat& rotation,
        MWPhysics::PhysicsSystem& physics);

    // Destination of a teleport door, replaced if the server sent an override for it (ID_WORLD_DESTINATION_OVERRIDE),
    // as Door::activate did in 0.8.1
    ESM::RefId getDoorDestinationCell(const ESM::RefId& destCell);

    // P5/P6 batch 2 (CADRAGE-P5.md, option A): a hit on an actor simulated by another client (remote player, or NPC
    // or creature whose cell authority is elsewhere) is not handled by its local copy. If the attacker is local, the
    // raw hit (before armor) is sent to the victim's client, whose Lua combat scripts apply armor, difficulty,
    // stagger and the mods' handlers (processAttack). A missed melee strike is already sent by Npc/Creature::hit.
    // Returns true if the hit belongs to another client (LuaManager::onHit then sends no local Hit event)
    // T80: isHealth (health or fatigue damage) for the local prediction of the hit sound (HitResult::predict)
    bool redirectHitToVictimOwner(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim, float damage,
        const osg::Vec3f& hitPosition, bool successful, MWMechanics::DamageSourceType sourceType, bool isHealth = true);
    mwmp::Target getTarget(const MWWorld::Ptr& ptr);
    void clearTarget(mwmp::Target& target);
    bool isEmptyTarget(const mwmp::Target& target);

    void assignAttackTarget(mwmp::Attack* attack, const MWWorld::Ptr& target);
    void resetAttack(mwmp::Attack* attack);
    void resetCast(mwmp::Cast* cast);

    // See whether playerChecked belongs to playerWithTeam's team
    // Note: This is not supposed to also check if playerWithTeam is on playerChecked's
    //       team, because it should technically be possible to be allied to someone
    //       who isn't mutually allied to you
    bool isTeamMember(const MWWorld::Ptr& playerChecked, const MWWorld::Ptr& playerWithTeam);

    // coop 0.52 : reglages propres a la coop, envoyes par le serveur dans config.gameSettings (ID_GAME_SETTINGS) et
    // jamais recopies dans les reglages d'OpenMW du joueur
    inline constexpr const char* SETTING_ALLOW_PVP = "allow pvp";
    inline constexpr const char* SETTING_ALLOW_PVP_IN_TEAM = "allow pvp in team";
    bool isCoopSetting(const std::string& name);
    // Valeur booleenne d'un reglage de la coop ("false"/"0" = faux), ou defaultValue si le serveur ne l'envoie pas
    bool getCoopSetting(const std::string& name, bool defaultValue);
    // P68: OpenMW [Game] setting enforced by the server (config.gameSettings). In 0.52 the engine reads typed values
    // cached at startup (Settings::game()): writing the string alone would have no effect.
    // P70: only the cached value changes, the player's settings.cfg keeps their own values
    void applyServerGameSetting(const std::string& name, const std::string& value);
    // P70: gives the player back their own values for the settings enforced by the server (new settings packet,
    // connection to another server, disconnection)
    void restorePlayerGameSettings();

    // T77 (P133): static coop state cleared at the return to the server browser
    void resetCoopState();
    // P8 : attaque ou sort nuisible d'un joueur sur un autre interdit par les reglages du serveur (PvP, PvP entre
    // allies). Reglages absents : permis, comme en TES3MP 0.8.1
    bool isPvpBlocked(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim);
    // P8 : retire d'un sort qui arrive sur la cible les effets nuisibles d'un lanceur joueur quand le PvP est bloque
    // (tous les chemins : contact, projectile, zone, mods Lua). Faux s'il ne reste aucun effet
    bool removePvpBlockedEffects(const MWWorld::Ptr& target, MWMechanics::ActiveSpells::ActiveSpellParams& params);

    // P22 : fin de combat d'un acteur par script (StopCombat), envoyee comme ID_ACTOR_AI "COMBAT sans cible" : le
    // serveur 0.8.1 le relaie tel quel, un client 0.8.1 l'ignore, le notre arrete le combat (DedicatedActor::setAi).
    // Pas "CANCEL" : il viderait toute l'IA de l'acteur (un compagnon cesserait de suivre)
    // wasInCombat : etat local avant l'arret. Un acteur dont un autre joueur a l'autorite n'a pas de combat dans
    // son IA locale (elle tourne chez l'autorite) : l'arret est alors envoye sans condition, au plus 1 fois par
    // seconde et par acteur (un script peut appeler StopCombat a chaque image)
    void sendStopCombat(const MWWorld::Ptr& actor, bool wasInCombat);

    // P26 : deplacement ou rotation d'un objet (non acteur) par script, envoye aux autres joueurs au plus toutes les
    // 0,25 s par objet, toujours avec la derniere valeur (un mod qui anime un objet a chaque image n'inonde pas le
    // reseau, et l'etat final arrive toujours). updateScriptedTransforms est appele a chaque image
    void queueScriptedTransform(const MWWorld::Ptr& ptr, bool moved, bool rotated);
    void updateScriptedTransforms(float dt);

    bool getSpellSuccess(std::string spellId, const MWWorld::Ptr& caster);

    void processAttack(mwmp::Attack attack, const MWWorld::Ptr& attacker);
    void processCast(mwmp::Cast cast, const MWWorld::Ptr& caster);


    bool isStackingSpell(const std::string& id);
    bool doesEffectListContainEffect(const ESM::EffectList& effectList, short effectId, short attributeId = -1, short skillId = -1);
    void unequipItemsByEffect(const MWWorld::Ptr& ptr, short enchantmentType, short effectId, short attributeId = -1, short skillId = -1);
    void unequipItemsByEffect(const MWWorld::Ptr& ptr, short enchantmentType, const ESM::RefId& effectId, short attributeId = -1, short skillId = -1); // ESM::RefId overload for Qt6/master API

    MWWorld::Ptr getItemPtrFromStore(const mwmp::Item& item, MWWorld::ContainerStore& store);
}


#endif //OPENMW_MECHANICSHELPER_HPP
