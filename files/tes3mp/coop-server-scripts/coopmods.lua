-- Required mods: every player must load the content files of these mods (content= names of openmw.cfg, case
-- ignored), checked before the sign-in. A player who lacks one, or has another version of a file the host gave
-- hashes for, is refused and shown the mods with their links. List: CoopSettings.requiredMods (custom/coopsettings.lua,
-- loaded before), or the admin command:
--   /requiredmod list
--   /requiredmod add <name> <link> <file> [file...]   (a name with spaces: quoted, "Tamriel Data")
--   /requiredmod version <name> <version>              (shown to players; without it, the first hash or "any")
--   /requiredmod hash <file> <crc32|seen>              (hex 0x... or decimal; seen: the version of the last player who
--                                                       connected with this file; several hashes: several commands)
--   /requiredmod remove <name>
--   /requiredmod clear
-- Changes apply to the next connections only. The CRC32 of a file: "seen", the server log ("Lua file crc"), or a
-- data file listing.

local mods = {}

local function push()
    tes3mp.ClearRequiredMods()
    for _, mod in ipairs(mods) do
        tes3mp.AddRequiredMod(mod.name, mod.link or "")
        if mod.version then tes3mp.SetRequiredModVersion(mod.version) end
        for _, file in ipairs(mod.files) do
            tes3mp.AddRequiredModFile(file)
            for _, hash in ipairs((mod.hashes or {})[file] or {}) do
                tes3mp.AddRequiredModHash(string.format("%.0f", hash))
            end
        end
    end
end

local function describe()
    if #mods == 0 then return "Required mods: none" end
    local lines = {}
    for _, mod in ipairs(mods) do
        local files = {}
        for _, file in ipairs(mod.files) do
            local hashes = (mod.hashes or {})[file]
            local shown = {}
            for _, hash in ipairs(hashes or {}) do table.insert(shown, string.format("%08X", hash)) end
            table.insert(files, file .. (#shown > 0 and " [" .. table.concat(shown, ",") .. "]" or ""))
        end
        table.insert(lines, mod.name .. (mod.version and " " .. mod.version or "") .. " (" ..
            table.concat(files, ", ") .. ") " .. (mod.link or ""))
    end
    return "Required mods: " .. table.concat(lines, "; ")
end

local function findFile(file)
    local wanted = string.lower(file)
    for _, mod in ipairs(mods) do
        for _, f in ipairs(mod.files) do
            if string.lower(f) == wanted then return mod, f end
        end
    end
end

-- Words of a command line, a quoted text being one word
local function words(line)
    local result = {}
    local i = 1
    while i <= #line do
        local c = string.sub(line, i, i)
        if c == '"' then
            local j = string.find(line, '"', i + 1, true) or (#line + 1)
            table.insert(result, string.sub(line, i + 1, j - 1))
            i = j + 1
        elseif c:match("%s") then
            i = i + 1
        else
            local j = string.find(line, "%s", i) or (#line + 1)
            table.insert(result, string.sub(line, i, j - 1))
            i = j
        end
    end
    return result
end

customEventHooks.registerHandler("OnServerPostInit", function(eventStatus)
    for _, mod in ipairs((CoopSettings or {}).requiredMods or {}) do
        if type(mod.name) == "string" and type(mod.files) == "table" and #mod.files > 0 then
            table.insert(mods, { name = mod.name, link = mod.link, version = mod.version, files = mod.files,
                hashes = mod.hashes or {} })
        end
    end
    push()
    tes3mp.LogMessage(enumerations.log.INFO, "[CoopMods] " .. describe())
end)

customCommandHooks.registerCommand("requiredmod", function(pid, cmd)
    if not Players[pid]:IsAdmin() then
        tes3mp.SendMessage(pid, color.Red .. "Admin only.\n", false)
        return
    end
    local args = words(table.concat(cmd, " ", 2))
    local action = args[1]
    if action == "add" and #args >= 4 then
        local mod = { name = args[2], link = args[3], files = {}, hashes = {} }
        for i = 4, #args do table.insert(mod.files, args[i]) end
        for i = #mods, 1, -1 do
            if mods[i].name == mod.name then table.remove(mods, i) end
        end
        table.insert(mods, mod)
    elseif action == "hash" and #args == 3 then
        local mod, file = findFile(args[2])
        local text = string.lower(args[3])
        if text == "seen" then text = tes3mp.GetSeenContentFileCrc(file or "") end
        local hash = text:sub(1, 2) == "0x" and tonumber(text:sub(3), 16) or tonumber(text)
        if not mod or not hash then
            tes3mp.SendMessage(pid, color.Red .. "Unknown file or wrong hash.\n", false)
            return
        end
        mod.hashes[file] = mod.hashes[file] or {}
        table.insert(mod.hashes[file], hash)
    elseif action == "version" and #args == 3 then
        local found = false
        for _, mod in ipairs(mods) do
            if mod.name == args[2] then mod.version = args[3]; found = true end
        end
        if not found then
            tes3mp.SendMessage(pid, color.Red .. "Unknown mod.\n", false)
            return
        end
    elseif action == "remove" and #args == 2 then
        for i = #mods, 1, -1 do
            if mods[i].name == args[2] then table.remove(mods, i) end
        end
    elseif action == "clear" then
        mods = {}
    elseif action ~= "list" then
        tes3mp.SendMessage(pid, "/requiredmod list | add <name> <link> <file...> | version <name> <version> | hash <file> <crc32> | " ..
            "remove <name> | clear\n", false)
        return
    end
    if action ~= "list" then
        push()
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopMods] " .. action .. " by " .. logicHandler.GetChatName(pid) ..
            ": " .. describe())
    end
    tes3mp.SendMessage(pid, describe() .. "\n", false)
end)
