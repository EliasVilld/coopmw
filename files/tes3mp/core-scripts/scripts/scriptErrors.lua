-- Errors of scripts contained instead of stopping the server (config.ignoreScriptErrors). Nothing is contained until the
-- server has started: an error while it loads its scripts or initializes the world stops it.

local scriptErrors = {}

-- "custom/script.lua:12" for a function defined at line 12 of that script
local function describe(callback)
    local info = type(callback) == "function" and debug.getinfo(callback, "S") or nil
    if info == nil then return tostring(callback) end
    local source = info.source:gsub("\\", "/")
    return (source:match("scripts/(.+)$") or info.short_src) .. ":" .. info.linedefined
end

-- Calls the function with the arguments given: true and its results, or false once its error is in the log.
-- context: what is running, or a function that gives it
function scriptErrors.call(context, callback, ...)

    if not tes3mp.GetScriptErrorIgnoringState() then
        return true, callback(...)
    end

    return xpcall(callback, function(err)
        if type(context) == "function" then context = context() end
        tes3mp.LogScriptError(context, debug.traceback(tostring(err), 2))
        return err
    end, ...)
end

-- The same for a function of an event or a command, named in the log with the script it comes from
function scriptErrors.callHook(kind, name, callback, ...)
    return scriptErrors.call(function()
        return kind .. " " .. name .. " (" .. describe(callback) .. ")"
    end, callback, ...)
end

-- The same for a chat command, whose player is told that it failed
function scriptErrors.callCommand(pid, name, callback, ...)

    local succeeded = scriptErrors.callHook("command", "/" .. tostring(name), callback, ...)

    if not succeeded then
        tes3mp.SendMessage(pid, color.Error .. "This command failed because of a script error, see the server log.\n" ..
            color.Default, false)
    end

    return succeeded
end

return scriptErrors
