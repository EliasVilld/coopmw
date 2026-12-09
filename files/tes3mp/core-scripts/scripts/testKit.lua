-- /testkit: brings a player's character to a state in which everything can be tested, for a server run to test the game
-- (config.testKit, off by default).
--
-- The attributes and skills are set high, their damage is healed, health, magicka and fatigue are full, the gold is
-- brought up to an amount, and the items and spells of the kit that the character lacks are added. Nothing is taken
-- away: the items and spells of a quest stay, and the command can be typed again after spending the kit.

local testKit = {}

testKit.level = 30
testKit.attribute = 100
testKit.skill = 100
testKit.health = 400
testKit.magicka = 400
testKit.fatigue = 600
testKit.gold = 20000

-- refId, count: the count is the least the character is given
testKit.items = {
    { "daedric longsword", 1 }, { "daedric dagger", 1 }, { "daedric battle axe", 1 }, { "daedric mace", 1 },
    { "daedric spear", 1 }, { "daedric long bow", 1 }, { "daedric arrow", 100 },
    { "glass_helm", 1 }, { "glass_cuirass", 1 }, { "glass_pauldron_left", 1 }, { "glass_pauldron_right", 1 },
    { "glass_bracer_left", 1 }, { "glass_bracer_right", 1 }, { "glass_greaves", 1 }, { "glass_boots", 1 },
    { "glass_shield", 1 },
    { "p_restore_health_e", 10 }, { "p_restore_magicka_e", 10 }, { "p_restore_fatigue_e", 10 },
    { "p_cure_common_s", 5 }, { "p_cure_blight_s", 5 },
    { "pick_master", 5 }, { "probe_master", 5 }, { "repair_master_01", 5 }, { "misc_soulgem_grand", 5 }
}

testKit.spells = {
    "mark", "recall", "almsivi intervention", "divine intervention", "levitate", "water walking", "open",
    "telekinesis", "night-eye", "chameleon", "hearth heal", "cure common disease", "cure blight disease",
    "restore strength", "fireball", "frostball", "shockball", "soul trap", "summon storm atronach"
}

if config.testKit == nil then config.testKit = false end -- config.lua of an earlier version

local function countItem(inventory, refId)
    local count = 0

    for _, item in pairs(inventory) do
        if item.refId ~= nil and string.lower(item.refId) == refId and item.count ~= nil then
            count = count + item.count
        end
    end

    return count
end

local function setItemCount(inventory, refId, wanted)
    local count = countItem(inventory, refId)

    if count < wanted then inventoryHelper.addItem(inventory, refId, wanted - count, -1, -1, "") end
end

function testKit.Give(pid)
    local player = Players[pid]
    local data = player.data

    for name in pairs(data.attributes) do
        data.attributes[name] = { base = testKit.attribute, damage = 0, skillIncrease = 0 }
    end

    for name in pairs(data.skills) do
        data.skills[name] = { base = testKit.skill, damage = 0, progress = 0 }
    end

    if (data.stats.level or 1) < testKit.level then
        data.stats.level = testKit.level
        data.stats.levelProgress = 0
    end

    data.stats.healthBase = math.max(data.stats.healthBase or 1, testKit.health)
    data.stats.magickaBase = math.max(data.stats.magickaBase or 0, testKit.magicka)
    data.stats.fatigueBase = math.max(data.stats.fatigueBase or 0, testKit.fatigue)
    data.stats.healthCurrent = data.stats.healthBase
    data.stats.magickaCurrent = data.stats.magickaBase
    data.stats.fatigueCurrent = data.stats.fatigueBase

    if data.inventory == nil then data.inventory = {} end
    setItemCount(data.inventory, "gold_001", testKit.gold)
    for _, item in ipairs(testKit.items) do setItemCount(data.inventory, item[1], item[2]) end

    -- The ids of the game are kept with their case (Mark, Recall), and compared without it
    if data.spellbook == nil then data.spellbook = {} end
    local known = {}
    for _, spellId in pairs(data.spellbook) do
        if type(spellId) == "table" then spellId = spellId.spellId end
        if spellId ~= nil then known[string.lower(spellId)] = true end
    end
    for _, spellId in ipairs(testKit.spells) do
        if not known[spellId] then table.insert(data.spellbook, spellId) end
    end

    player:LoadAttributes()
    player:LoadSkills()
    player:LoadLevel()
    player:LoadStatsDynamic()
    player:LoadInventory()
    player:LoadEquipment()
    player:LoadSpellbook()
    player:QuicksaveToDrive()
end

serverSettings.Register({ key = "testKit", group = "players", type = "bool", live = true,
    help = "The players may use /testkit to test the game",
    get = function() return config.testKit end,
    set = function(value) config.testKit = value end
})

customCommandHooks.registerCommand("testkit", function(pid, cmd)
    if not config.testKit then
        tes3mp.SendMessage(pid, color.Red .. "This server doesn't give the test kit.\n" .. color.Default, false)
        return
    end

    testKit.Give(pid)
    tes3mp.LogMessage(enumerations.log.INFO, "[testKit] " .. Players[pid].accountName .. " took the test kit")
    tes3mp.SendMessage(pid, color.Green .. "Your character got the test kit: stats, gold, equipment and spells.\n" ..
        color.Default, false)
end)

-- [coop] On a test server, each player is told once per connection, once in the game (after the sign-in of a known
-- character, or at the end of a new character's generation), that /testkit equips the character.
local invited = {}

customEventHooks.registerHandler("OnPlayerAuthentified", function(eventStatus, pid)
    if not config.testKit or invited[pid] then return end

    invited[pid] = true
    tes3mp.SendMessage(pid, color.Gold .. "Test server: type /testkit to equip your character for testing.\n" ..
        color.Default, false)
end)

customEventHooks.registerHandler("OnPlayerDisconnect", function(eventStatus, pid)
    invited[pid] = nil
end)

return testKit
