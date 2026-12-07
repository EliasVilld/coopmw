require("config")
fileHelper = require("fileHelper")
tableHelper = require("tableHelper")
local BasePlayer = require("player.base")
local playerFiles = require("player.files")

local Player = class("Player", BasePlayer)

function Player:__init(pid, playerName)
    BasePlayer.__init(self, pid, playerName)

    -- Ensure filename is valid
    self.accountName = fileHelper.fixFilename(playerName)

    self.accountFile, self.hasAccount = playerFiles.Find(self.accountName)
end

function Player:CreateAccount()
    -- Another account may have taken the file name since this player joined: never write over its file
    local isTaken = false
    if not self.hasAccount then
        self.accountFile, isTaken = playerFiles.Find(self.accountName)
    end

    self.hasAccount = not isTaken and jsonInterface.save("player/" .. self.accountFile, self.data)

    if self.hasAccount then
        tes3mp.LogMessage(enumerations.log.INFO, "Successfully created JSON file for player " .. self.accountName)
    else
        local message = "Failed to create JSON file for " .. self.accountName
        tes3mp.SendMessage(self.pid, message, true)
        tes3mp.Kick(self.pid)
    end
end

function Player:SaveToDrive()
    if self.hasAccount and not self.loadFailed then
        tes3mp.LogMessage(enumerations.log.INFO, "Saving player " .. logicHandler.GetChatName(self.pid))
        jsonInterface.save("player/" .. self.accountFile, self.data, config.playerKeyOrder)
    end
end

function Player:QuicksaveToDrive()
    if self.hasAccount and not self.loadFailed then
        jsonInterface.quicksave("player/" .. self.accountFile, self.data)
    end
end

function Player:LoadFromDrive()

    -- Until the file is entirely read, nothing may be saved over it
    self.loadFailed = true

    local data = jsonInterface.load("player/" .. self.accountFile)

    -- The player keeps the data of a new one, never saved: they can't join, and the others go on playing
    if data == nil then
        tes3mp.LogMessage(enumerations.log.ERROR, "player/" .. self.accountFile .. " cannot be read! The player " ..
            self.accountName .. " can't join until this file is repaired or removed.")
    else
        self.data = data

        -- JSON doesn't allow numerical keys, but we use them, so convert
        -- all string number keys into numerical keys
        tableHelper.fixNumericalKeys(self.data)

        if self.data.login.password ~= nil and self.data.login.passwordHash == nil then
            self:ConvertPlaintextPassword()
        end

        self:MigrateStatNames()

        self.loadFailed = nil
    end
end

-- Deprecated functions with confusing names, kept around for backwards compatibility
function Player:Save()
    self:SaveToDrive()
end

function Player:Load()
    self:LoadFromDrive()
end

return Player
