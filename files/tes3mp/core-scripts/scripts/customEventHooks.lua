local scriptErrors = require("scriptErrors")

local customEventHooks = {}

-- Events that only end something (nothing is granted by letting them go on, and stopping them would leave a player or
-- a cell behind): an error in one of their validators doesn't refuse them
customEventHooks.unrefusedEvents = {
    OnPlayerDisconnect = true,
    OnLoginTimeExpiration = true,
    OnCellUnload = true,
    OnCellDeletion = true
}

customEventHooks.validators = {}
customEventHooks.handlers = {}

function customEventHooks.makeEventStatus(validDefaultHandler, validCustomHandlers)
    return {
        validDefaultHandler = validDefaultHandler,
        validCustomHandlers = validCustomHandlers
    }
end

function customEventHooks.updateEventStatus(oldStatus, newStatus)
    if newStatus == nil then
        return oldStatus
    end
    local result = {}
    if newStatus.validDefaultHandler ~= nil then
        result.validDefaultHandler = newStatus.validDefaultHandler
    else
        result.validDefaultHandler = oldStatus.validDefaultHandler
    end
    
    if newStatus.validCustomHandlers ~= nil then
        result.validCustomHandlers = newStatus.validCustomHandlers
    else
        result.validCustomHandlers = oldStatus.validCustomHandlers
    end
    
    return result
end

function customEventHooks.registerValidator(event, callback)
    if customEventHooks.validators[event] == nil then
        customEventHooks.validators[event] = {}
    end
    table.insert(customEventHooks.validators[event], callback)
end

function customEventHooks.registerHandler(event, callback)
    if customEventHooks.handlers[event] == nil then
        customEventHooks.handlers[event] = {}
    end
    table.insert(customEventHooks.handlers[event], callback)
end

-- The event status after one more validator or handler, and whether its script ran without error
local function callHook(kind, event, callback, eventStatus, args)

    local succeeded, result = scriptErrors.callHook(kind, event, callback, eventStatus, unpack(args))

    -- A result that isn't a status is an error of the script too
    if succeeded then
        succeeded, result = scriptErrors.callHook("status from a " .. kind, event, customEventHooks.updateEventStatus,
            eventStatus, result)
    end

    if succeeded then
        return result, true
    end

    return eventStatus, false
end

-- An error in a validator refuses the event, whatever the other validators answer, so that a check that can't be made
-- is never taken for an approval; the status then has scriptError set
function customEventHooks.triggerValidators(event, args)
    local eventStatus = customEventHooks.makeEventStatus(true, true)
    local failed = false
    if customEventHooks.validators[event] ~= nil then
        for _, callback in ipairs(customEventHooks.validators[event]) do
            local succeeded
            eventStatus, succeeded = callHook("validator", event, callback, eventStatus, args)

            if not succeeded and not customEventHooks.unrefusedEvents[event] then
                failed = true
                eventStatus = customEventHooks.makeEventStatus(false, false)
            end
        end
    end
    if failed then
        eventStatus = customEventHooks.makeEventStatus(false, false)
        eventStatus.scriptError = true
    end
    return eventStatus
end

-- An error in a handler leaves the status as it was, and the next handlers run
function customEventHooks.triggerHandlers(event, eventStatus, args)
    if customEventHooks.handlers[event] ~= nil then
        for _, callback in ipairs(customEventHooks.handlers[event]) do
            eventStatus = callHook("handler", event, callback, eventStatus, args)
        end
    end
end

return customEventHooks
