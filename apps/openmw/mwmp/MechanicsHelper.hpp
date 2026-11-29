#ifndef OPENMW_MECHANICSHELPER_HPP
#define OPENMW_MECHANICSHELPER_HPP

#include <components/openmw-mp/Base/BaseStructs.hpp>

#include "../mwworld/containerstore.hpp"
#include "../mwworld/timestamp.hpp"

#include <osg/Quat>
#include <osg/Vec3f>


namespace MWPhysics
{
    class PhysicsSystem;
}

namespace MechanicsHelper
{
    osg::Vec3f getLinearInterpolation(osg::Vec3f start, osg::Vec3f end, float percent);
    ESM::Position getPositionFromVector(osg::Vec3f vector);

    void spawnLeveledCreatures(MWWorld::CellStore* cellStore);

    bool isUsingRangedWeapon(const MWWorld::Ptr& ptr);

    mwmp::Attack *getLocalAttack(const MWWorld::Ptr& ptr);
    mwmp::Attack *getDedicatedAttack(const MWWorld::Ptr& ptr);

    mwmp::Cast *getLocalCast(const MWWorld::Ptr& ptr);
    mwmp::Cast *getDedicatedCast(const MWWorld::Ptr& ptr);

    MWWorld::Ptr getPlayerPtr(const mwmp::Target& target);
    unsigned int getActorId(const mwmp::Target& target);

    mwmp::Item getItem(const MWWorld::Ptr& itemPtr, int count);

    // coop 0.52 : usure d'un outil (marteau, crochet, sonde) du joueur local, signalee au serveur.
    // Remplace setCharge(usesLeft) : envoie ADD de l'outil use puis REMOVE de l'ancien (seulement REMOVE
    // s'il est epuise ; l'appelant doit alors retirer l'outil avec avoidSendingInventoryPackets).
    void wearTool(const MWWorld::Ptr& tool, int usesLeft, bool sendToServer);

    // coop 0.52 : tueur d'un joueur ou acteur local (s'il n'est pas deja connu, ex. coup d'arme)
    void recordKiller(const MWWorld::Ptr& victim, const MWWorld::Ptr& killer);
    // coop 0.52 : envoie la mort du joueur local ou d'un acteur local avec l'animation choisie
    void sendLocalDeath(const MWWorld::Ptr& ptr, int deathState);
    // coop 0.52 : fin d'un sort actif du joueur local ou d'un acteur local, envoyee au serveur
    void sendSpellsActiveRemoval(const MWWorld::Ptr& ptr, const ESM::RefId& spellId, const ESM::RefId& activeSpellId);
    // coop 0.52 : identite reseau d'une instance de sort actif. Le format 0.8.1 n'a que l'horodatage de l'ajout : il
    // est unique par instance chez l'emetteur, renvoye tel quel au retrait, et sert d'identifiant chez le recepteur
    MWWorld::TimeStamp stampActiveSpellAddition(const ESM::RefId& activeSpellId);
    MWWorld::TimeStamp takeActiveSpellStamp(const ESM::RefId& activeSpellId);
    ESM::RefId findLocalActiveSpellByStamp(int day, double hour);
    ESM::RefId networkActiveSpellId(const std::string& spellId, int day, double hour);
    // coop 0.52 : animation de mort recue pour un joueur ou acteur distant (false s'il n'y en a pas)
    bool getRemoteDeathState(const MWWorld::Ptr& ptr, int& deathState);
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
    void addPlacedObjectCollision(const MWWorld::Ptr& ptr, const std::string& mesh, const osg::Quat& rotation,
        MWPhysics::PhysicsSystem& physics);

    // Destination of a teleport door, replaced if the server sent an override for it (ID_WORLD_DESTINATION_OVERRIDE),
    // as Door::activate did in 0.8.1
    ESM::RefId getDoorDestinationCell(const ESM::RefId& destCell);

    void sendHitOnRemotePlayer(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim, float damage,
        const osg::Vec3f& hitPosition);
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
