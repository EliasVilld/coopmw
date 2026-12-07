require("config")
fileHelper = require("fileHelper")
tableHelper = require("tableHelper")
local BaseCell = require("cell.base")
cellIndex = require("cell.index")

local Cell = class("Cell", BaseCell)

function Cell:__init(cellDescription)
    BaseCell.__init(self, cellDescription)

    -- Name used in messages only
    self.entryName = fileHelper.fixFilename(cellDescription)

    -- [coop] The file comes from the canonical key of the cell through the cell index (cell/index.lua)
    self.cellKey = cellIndex.GetKey(cellDescription)
    self.entryFile, self.hasEntry = cellIndex.GetFileName(self.cellKey)
end

function Cell:CreateEntry()
    self.hasEntry = jsonInterface.save("cell/" .. self.entryFile, self.data)

    if self.hasEntry then
        cellIndex.Add(self.cellKey, self.entryFile)
        tes3mp.LogMessage(enumerations.log.INFO, "Successfully created JSON file for cell " .. self.entryName)
    else
        local message = "Failed to create JSON file for " .. self.entryName
        tes3mp.SendMessage(self.pid, message, true)
    end
end

function Cell:SaveToDrive()
    if self.hasEntry and not self.loadFailed then
        tableHelper.cleanNils(self.data.packets)
        jsonInterface.save("cell/" .. self.entryFile, self.data, config.cellKeyOrder)
    end
end

function Cell:QuicksaveToDrive()
    if self.hasEntry and not self.loadFailed then
        jsonInterface.quicksave("cell/" .. self.entryFile, self.data)
    end
end

function Cell:LoadFromDrive()

    -- Until the file is entirely read, nothing may be saved over it
    self.loadFailed = true

    self.data = jsonInterface.load("cell/" .. self.entryFile)

    if self.data == nil then
        tes3mp.LogMessage(enumerations.log.ERROR, "cell/" .. self.entryFile .. " cannot be read!")
        tes3mp.StopServer(2)
    else
        -- JSON doesn't allow numerical keys, but we use them, so convert
        -- all string number keys into numerical keys
        tableHelper.fixNumericalKeys(self.data)

        self.loadFailed = nil
    end
end

-- Deprecated function with confusing name, kept around for backwards compatibility
function Cell:Save()
    self:SaveToDrive()
end

function Cell:Load()
    self:LoadFromDrive()
end

return Cell
