-- A new password for a player who lost theirs. The host gets a one-time code (tes3mp-host-cli resetpassword) and gives it
-- to the player, who signs in with it as their password, then is asked for a new one.
--
-- The previous password ends when the code is made. The code ends when it is used, after an hour, or after a few wrong
-- passwords; a player who leaves before choosing a new password needs another code. As for a password, only a salted
-- hash of the code is kept (login.passwordHash), and the code itself is in no file or log.
--   login.oneTimeCode = { expires, attempts }: the hash is the one of a code
--   login.needsCode = true                   : no password is valid

local passwordReset = {}

passwordReset.validTime = 3600
passwordReset.maxAttempts = 5

local guiId = 9005

-- Without the characters that look alike
local codeCharacters = "abcdefghjkmnpqrstuvwxyz23456789"
local codeGroups, codeGroupLength = 3, 4

local choices = {} -- pid -> { player, first }, while a new password is asked

local function makeCode()
    local groups = {}

    while #groups < codeGroups do
        local group = ""

        while #group < codeGroupLength do
            -- A string of its own for each character: the server draws a new seed for each string
            local character = tes3mp.GenerateRandomString(1)
            if string.find(codeCharacters, character, 1, true) then group = group .. character end
        end

        table.insert(groups, group)
    end

    return table.concat(groups, "-")
end

-- What a client sends for a password, before the salt
local function hashLikeClient(password)
    local hash = tes3mp.GetSHA256Hash(password)
    return tes3mp.GetSHA256Hash(hash .. tes3mp.GetSHA256Hash(tes3mp.GetSHA256Hash(hash)))
end

local function endPassword(player)
    player:GenerateSaltedHash(tes3mp.GenerateRandomString(64))
    player.data.login.oneTimeCode = nil
    player.data.login.needsCode = true
    player:QuicksaveToDrive()
end

-- Ends the password of this account, and returns the code that replaces it
function passwordReset.Start(player)
    local code = makeCode()
    player:GenerateSaltedHash(hashLikeClient(code))
    player.data.login.needsCode = nil
    player.data.login.oneTimeCode = { expires = os.time() + passwordReset.validTime, attempts = 0 }
    player:QuicksaveToDrive()
    tes3mp.LogMessage(enumerations.log.INFO, "The password of " .. player.accountName .. " was reset by the host")
    return code
end

function passwordReset.UsesCode(player)
    return player.data.login.oneTimeCode ~= nil
end

-- Why nobody can sign in with this account, or nil
function passwordReset.GetRefusal(player)

    local code = player.data.login.oneTimeCode

    if code ~= nil and os.time() >= code.expires then
        tes3mp.LogMessage(enumerations.log.INFO, "The code of " .. player.accountName .. " has expired")
        endPassword(player)
    end

    if player.data.login.needsCode then
        return "Ask the host for a code: " .. player.accountName .. " has no password."
    end

    return nil
end

-- A wrong password was given
function passwordReset.CountFailure(player)

    local code = player.data.login.oneTimeCode
    if code == nil then return end

    code.attempts = code.attempts + 1

    if code.attempts >= passwordReset.maxAttempts then
        tes3mp.LogMessage(enumerations.log.WARN, "The code of " .. player.accountName ..
            " is no longer valid: too many wrong passwords")
        endPassword(player)
    else
        player:QuicksaveToDrive()
    end
end

-- The code was given: it can't be again
function passwordReset.UseCode(player)
    tes3mp.LogMessage(enumerations.log.INFO, "The code of " .. player.accountName .. " was used from " ..
        tes3mp.GetIP(player.pid))
    endPassword(player)
end

-- Asks a player in the game for their new password, twice
function passwordReset.Ask(pid, note)
    choices[pid] = { player = Players[pid] }
    tes3mp.PasswordDialog(pid, guiId, "Choose your new password:", note or
        "The code of the host is no longer valid: if you leave now, you will need another one.")
end

-- Whether this was the answer to Ask, which no other script has to know
function passwordReset.OnGUIAction(pid, id, data)

    if id ~= guiId then return false end

    local choice = choices[pid]
    choices[pid] = nil

    if choice == nil or Players[pid] == nil or choice.player ~= Players[pid] or not Players[pid]:IsLoggedIn() then
        return true
    end

    -- The client hashes it
    if string.match(data, "^%x+$") == nil or string.len(data) ~= 64 then
        passwordReset.Ask(pid, "This password could not be read.")
    elseif choice.first == nil then
        choice.first = data
        choices[pid] = choice
        tes3mp.PasswordDialog(pid, guiId, "Type your new password again:", "")
    elseif choice.first ~= data then
        passwordReset.Ask(pid, "These passwords were different.")
    else
        Players[pid]:GenerateSaltedHash(data)
        Players[pid].data.login.needsCode = nil
        Players[pid]:QuicksaveToDrive()
        tes3mp.LogMessage(enumerations.log.INFO, "New password chosen for " .. Players[pid].accountName)
        Players[pid]:Message("Your new password is saved.\n")
    end

    return true
end

return passwordReset
