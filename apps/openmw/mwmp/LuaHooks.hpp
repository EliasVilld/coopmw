#ifndef OPENMW_MWMP_LUAHOOKS_HPP
#define OPENMW_MWMP_LUAHOOKS_HPP

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <components/esm/refid.hpp>

#include "../mwworld/ptr.hpp"

namespace ESM
{
    struct Spell;
}

namespace MWWorld
{
    class CellStore;
}

namespace mwmp
{
    struct BaseObject;

    // World writes made by OpenMW Lua mods, turned into TES3MP 0.8.1 request packets (origin
    // CLIENT_SCRIPT_GLOBAL), like the mwscript hooks. Called from one-line hooks in apps/openmw/mwlua, after the local
    // operation (or right before it, for a removal).
    //
    // Arbitration, by origin of the running code:
    // - LocalPlayer: always sent (whatever the cell authority);
    // - RemotePlayer: never sent (the other player's client sends it); a new object waits for the echo;
    // - Autonomous: sent only by the client with authority over the cell; elsewhere a new object waits for the echo,
    //   other writes stay local (the authority sends the same change).
    namespace LuaHooks
    {
        // Who triggered the Lua code that is running, carried by global/local events and by delayed
        // actions. LocalPlayer: the local player's scripts, the console, activations/uses by the local player.
        // RemotePlayer: activations/uses by another player, replayed on this client (that player's client shares
        // the result). Autonomous: everything else (onUpdate, timers, onActorActive...), run by every client.
        enum Origin : unsigned char
        {
            Autonomous = 0,
            LocalPlayer = 1,
            RemotePlayer = 2,
        };

        Origin currentOrigin();

        // A crime committed while handling what another player did on this client (its Open spell replayed
        // here, with OpenMW's "vanilla compatible crime" falling back on the nearby player) is not the local
        // player's: the caster's own client commits it. True when the crime must be dropped (logged).
        bool refusesCrime(const MWWorld::Ptr& player);

        // The scene object of a remote player (DedicatedPlayer, NPC or disguise creature). Such objects are
        // registered in the Lua world model (they get a RefNum, so Lua objects can name them as attacker or caster)
        // but have no local scripts, no onActive, and are not listed in nearby
        bool isRemotePlayerObject(const MWWorld::Ptr& ptr);

        // In multiplayer, an object placed, sent and deleted in the same frame awaits the server's echo and
        // never becomes active. False in single player (OpenMW unchanged)
        bool isAwaitingServerEcho(const MWWorld::Ptr& ptr);

        // World time and simulation speed are set by the server in multiplayer. True when connected, with
        // one warning per function (a mod calling every frame does not flood the log)
        bool isTimeChangeBlocked(const char* what);

        // Whether this client runs the autonomous logic of this cell (openmw.coop isAuthority).
        // Offline: true. Online: the cell is active here and this client holds its authority
        bool hasAuthority(const MWWorld::CellStore* cell);
        // Origin of a handler call made on behalf of this actor (activation, item use, drop, placement)
        Origin originOfActor(const MWWorld::Ptr& actor);
        // Origin of the handlers of the local scripts attached to this object
        Origin originOfScripts(const MWWorld::Ptr& owner);

        // Origin of the handlers receiving the magic effects of a spell: on an object (Lock, Open), the caster's,
        // so that the caster's client alone shares the result; on an actor, unchanged
        Origin originOfSpell(const MWWorld::Ptr& caster, const MWWorld::Ptr& target);

        // Sets the current origin for its lifetime
        class OriginScope
        {
        public:
            explicit OriginScope(unsigned char origin);
            ~OriginScope();
            OriginScope(const OriginScope&) = delete;
            OriginScope& operator=(const OriginScope&) = delete;

        private:
            Origin mPrevious;
        };

        // Wraps a delayed action so that it runs with the origin current when it was queued
        std::function<void()> bindOrigin(std::function<void()> action);

        // Object teleported by Lua (after teleportNotPlayer). A local-only object (made by createObject, split off a
        // stack, taken out of a container) is sent as a placement or spawn (by the client that shares the write), and
        // kept until the server's echo, which it adopts (the mod's handle stays valid). A known object: a move
        // within its cell is sent; a move to another cell is sent as a deletion in the former cell and a
        // placement in the new one, as no 0.8.1 packet moves a placed object between cells (actors: see
        // objectTeleporting).
        void objectTeleported(const MWWorld::Ptr& ptr, const MWWorld::CellStore* sourceCell);

        // Enable/disable about to be made by Lua. True: apply it (offline, local player, or this client shares
        // the write). False: another client shares it (autonomous logic without the cell authority, or another
        // player's action replayed here): nothing applied until the server's echo, as for locks
        bool objectStateChanging(const MWWorld::Ptr& ptr, bool enabled);

        // Object enabled or disabled by Lua (after the local operation)
        void objectStateChanged(const MWWorld::Ptr& ptr, bool enabled);

        // Scale about to be set, or move within the object's own cell about to be made, by Lua. False: another
        // client shares the write, nothing applied here until the server's echo (same rule as objectStateChanging)
        bool objectScaleChanging(const MWWorld::Ptr& ptr);
        // A known actor moved to another cell is shared by the authority of the cell it leaves (its LocalActor
        // sends the cell change) or, when nobody holds that cell here, by the client that moves it into an active
        // cell (objectTeleported sends ID_ACTOR_CELL_CHANGE). False: nothing applied here until the server relays it
        bool objectTeleporting(const MWWorld::Ptr& ptr, const MWWorld::CellStore* destCell);

        // Scale changed by Lua (after the local operation)
        void objectScaled(const MWWorld::Ptr& ptr, float scale);

        // Lock level (0: unlock) about to be set by Lua (before the local operation); sent by the client that
        // shares the write. False: another client shares it, nothing is applied here until the server's echo (a
        // replayed spell rolls its own magnitude, a late autonomous write would differ from the authority's)
        bool objectLockChanging(const MWWorld::Ptr& ptr, int level);

        // World object removed by Lua (before the local removal)
        void objectDeleted(const MWWorld::Ptr& ptr);

        // Stack lying in a cell whose count Lua lowered without removing it (remove(n) with n < count, split).
        // Noted, then shared once per frame by update() as a deletion and a placement of what is left (no 0.8.1
        // packet changes the count of a placed object), so that several removals in one frame make one stack
        void objectCountReduced(const MWWorld::Ptr& ptr);

        // Item added to a container by Lua (after the local addition); removed from one (before the local removal)
        void containerItemAdded(const MWWorld::Ptr& container, const MWWorld::Ptr& item, int count);
        void containerItemRemoved(const MWWorld::Ptr& item, int count);

        // Echo of a placement or spawn. The object created by Lua on this client that waits for an echo (same
        // cell and record, the closest within a radius) takes its network number and position, instead of a second
        // object being created. True if adopted
        bool adoptEcho(MWWorld::CellStore* cell, const BaseObject& baseObject);
        // Every frame; removes the objects created by Lua whose echo did not come in time (placement refused by
        // the server, or made differently on this client than by the one that shared it). Also shares the stacks
        // reduced since the last frame
        void update();

        // Forgets the objects awaiting an echo of the previous server (back to the server browser)
        void reset();

        // mwscript global written by Lua (before the write). Sent as ID_CLIENT_SCRIPT_GLOBAL when its value
        // changes (a float: when its integer part changes) and the server synchronizes it (clientVariableScopes), as
        // the mwscript hooks do. Origin: LocalPlayer and Autonomous send (every client writes the same value, as a
        // global mwscript does; an unchanged value sends nothing), RemotePlayer waits for the other client's packet
        void globalVariableSetting(std::string_view name, float value);

        // Around a Lua write of the mwscript local variables of a placed object: the values that changed are sent
        // as ID_CLIENT_SCRIPT_LOCAL when the server synchronizes this script (synchronizedClientScriptIds), the client
        // that shares the write chosen as for any other world write (origin, cell authority)
        class LocalVariablesScope
        {
        public:
            LocalVariablesScope(const MWWorld::Ptr& ptr, const ESM::RefId& script);
            ~LocalVariablesScope();
            LocalVariablesScope(const LocalVariablesScope&) = delete;
            LocalVariablesScope& operator=(const LocalVariablesScope&) = delete;

        private:
            MWWorld::Ptr mPtr;
            bool mActive = false;
            std::vector<int> mShorts;
            std::vector<int> mLongs;
            std::vector<float> mFloats;
        };

        // Progress of the local player written by Lua, sent as the matching mwscript instruction sends it. It
        // belongs to the local player, whatever the code that writes it (no arbitration by cell); writes on another
        // player stay local. Network packets never go through the Lua bindings, so nothing is sent twice.
        // Quest stage set (after the write)
        void journalIndexSet(const ESM::RefId& quest, int index);
        // Quest flagged finished or not: no 0.8.1 packet, kept local (warning)
        void questFinishedSet();
        // Topic added (before the addition): sent if new
        void topicAdding(const ESM::RefId& topic);

        // Around a journal entry added by Lua: sent if the entry is new and valid (addEntry did not throw)
        class JournalEntryScope
        {
        public:
            JournalEntryScope(const ESM::RefId& quest, int index, const MWWorld::Ptr& actor);
            ~JournalEntryScope();
            JournalEntryScope(const JournalEntryScope&) = delete;
            JournalEntryScope& operator=(const JournalEntryScope&) = delete;

        private:
            ESM::RefId mQuest;
            int mIndex;
            MWWorld::Ptr mActor;
            bool mActive = false;
        };

        // Around a Lua write of a faction of the local player (rank, joining, reputation, expulsion): what
        // changed is sent (ID_PLAYER_FACTION). Leaving a faction stays local: 0.8.1 has no packet for it (rank -1
        // would leave a broken membership on reception and on the next login)
        class FactionScope
        {
        public:
            FactionScope(const MWWorld::Ptr& ptr, const ESM::RefId& faction);
            ~FactionScope();
            FactionScope(const FactionScope&) = delete;
            FactionScope& operator=(const FactionScope&) = delete;

        private:
            ESM::RefId mFaction;
            bool mActive = false;
            int mRank = -1;
            bool mExpelled = false;
            int mReputation = 0;
        };

        // Around a Lua write of the spells of the local player (add, remove, clear): each spell gained or lost
        // is sent (ID_PLAYER_SPELLBOOK)
        // Source of the changes of the character or of the world sent for Lua (CHANGE_SOURCE): the server rules
        // them per category. A Lua write of an attribute, a skill or the level of the local player is noted here
        // (applied by OpenMW at the next frame); the packet that sends the new value takes the source.
        enum class StatKind
        {
            Attributes,
            Skills,
            Level,
        };
        // False when the rule of its category refuses this write (not applied)
        bool statWritten(const MWWorld::Ptr& actor, StatKind kind);
        // Source of the packet sending this kind of stat now: a Lua write noted in the last seconds, else the game
        uint8_t takeStatSource(StatKind kind);
        // Source of the Lua write being made: the script running it (LuaUtil::activeScript, or the script that
        // queued the delayed action) is looked up among the scripts of the content files of this client. A script
        // of a content file: requiredMod or otherMod; the Lua console, or no script: unknown; another script
        // (OpenMW's own, builtin): the game
        uint8_t luaChangeSource();
        // Test hook: the source given to the next Lua changes (-1: none). A forced source is never ruled here
        void setChangeSourceForTest(int source);

        // Lua scripts of the content files (.omwscripts) of this client, read at the connection: script path (VFS,
        // lower case) -> its content file, and whether the server requires it
        struct LuaModScript
        {
            std::string file;
            bool required = false;
        };
        void setModScripts(std::map<std::string, LuaModScript> scripts);
        // Rules per category of action sent by the server (config.gameSettings "coop rule <category>"; "allowed"
        // when absent). They are applied here to the writes of identified mods, before anything is sent; the server
        // rules the other ones (custom/cooprules.lua)
        inline constexpr std::string_view ACTION_RULE_PREFIX = "coop rule ";
        void setActionRules(const std::map<std::string, std::string>& gameSettings);
        // True when the rule of this category refuses the Lua write being made: it is not applied; logged, and the
        // player told once per mod and category
        bool luaWriteRefused(const char* category);
        // Same for a spell added or removed by Lua (nullptr: all removed): a race or birthsign ability removed is
        // ruled by "innateRemoval", any other change by "acquired"
        bool spellWriteRefused(const MWWorld::Ptr& actor, const ESM::Spell* spell, bool removed);

        class SpellbookScope
        {
        public:
            explicit SpellbookScope(const MWWorld::Ptr& ptr);
            ~SpellbookScope();
            SpellbookScope(const SpellbookScope&) = delete;
            SpellbookScope& operator=(const SpellbookScope&) = delete;

        private:
            bool mActive = false;
            std::vector<ESM::RefId> mSpells;
        };

        // The first ID_PLAYER_JOURNAL after logging in is the whole journal of the character, loaded by the
        // server (FinishLogin, EndCharGen; sent even when empty). Its entries do not call onQuestUpdate: they are not
        // progress, and mods would replay their quest logic for every quest. Later packets (live progress, entries of
        // another player with a shared journal) still call it. Placed around the processing of every journal packet
        class InitialJournalScope
        {
        public:
            InitialJournalScope();
            ~InitialJournalScope();
            InitialJournalScope(const InitialJournalScope&) = delete;
            InitialJournalScope& operator=(const InitialJournalScope&) = delete;
        };
        // Whether onQuestUpdate is muted (initial journal being loaded)
        bool questUpdatesMuted();

        // One rule for the packets that Lua writes send. On the main thread (delayed actions, no Lua worker) the
        // send runs at once; on the Lua worker thread it waits in a common queue, emptied by flushLuaThreadSends on
        // the main thread right after the worker finished its update (no concurrent use of the networking state)
        void sendFromLua(std::function<void()> send);
        void flushLuaThreadSends();
    }
}

#endif // OPENMW_MWMP_LUAHOOKS_HPP
