require("config")
tableHelper = require("tableHelper")
local BaseWorld = require("world.base")

local World = class("World", BaseWorld)

function World:__init()
    BaseWorld.__init(self)

    self.coreVariablesFile = "coreVariables.json"
    self.worldFile = "world.json"

    if self.hasEntry == nil then
        local home = config.dataPath .. "/world/"
        local file = io.open(home .. self.worldFile, "r")
        if file ~= nil then
            file:close()
            self.hasEntry = true
        else
            self.hasEntry = false
        end
    end
end

function World:CreateEntry()
    jsonInterface.save("world/" .. self.coreVariablesFile, self.coreVariables)
    jsonInterface.save("world/" .. self.worldFile, self.data)
    self.hasEntry = true
end

function World:SaveToDrive()
    if self.hasEntry and not self.loadFailed then
        jsonInterface.save("world/" .. self.coreVariablesFile, self.coreVariables)
        jsonInterface.save("world/" .. self.worldFile, self.data, config.worldKeyOrder)
    end
end

function World:QuicksaveToDrive()
    if self.hasEntry and not self.loadFailed then
        jsonInterface.quicksave("world/" .. self.coreVariablesFile, self.coreVariables)
        jsonInterface.quicksave("world/" .. self.worldFile, self.data)
    end
end

function World:QuicksaveCoreVariablesToDrive()
    if self.hasEntry and not self.loadFailed then
        jsonInterface.quicksave("world/" .. self.coreVariablesFile, self.coreVariables)
    end
end

function World:LoadFromDrive()

    -- Until the file is entirely read, nothing may be saved over it
    self.loadFailed = true

    self.coreVariables = jsonInterface.load("world/" .. self.coreVariablesFile)
    self.data = jsonInterface.load("world/" .. self.worldFile)

    local coreVariablesPath = "world/" .. self.coreVariablesFile

    if self.data == nil or jsonInterface.isUnreadable(coreVariablesPath) then
        tes3mp.StopServer(2)
        error((self.data == nil and "world/" .. self.worldFile or coreVariablesPath) .. " cannot be read!", 0)
    else
        -- JSON doesn't allow numerical keys, but we use them, so convert
        -- all string number keys into numerical keys
        tableHelper.fixNumericalKeys(self.data)

        self.loadFailed = nil
    end
end


-- Deprecated functions with confusing names, kept around for backwards compatibility
function World:Save()
    self:SaveToDrive()
end

function World:Load()
    self:LoadFromDrive()
end

return World
