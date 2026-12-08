-- The allies of the player in the HUD. The data come from openmw.coop.getAllies, open to every mod; the interface
-- AllyPanel lets a mod change what is shown. Outside scripts/omw so that onSave is kept for each character
-- (mwmp/LuaState).

local async = require('openmw.async')
local coop = require('openmw.coop')
local core = require('openmw.core')
local storage = require('openmw.storage')
local ui = require('openmw.ui')
local util = require('openmw.util')

local I = require('openmw.interfaces')

local v2 = util.vector2

-- Settings

local L10N = 'TES3MP'
local PAGE = 'CoopMWAllies'
local DISPLAY = 'SettingsCoopMWAlliesDisplay'
local LAYOUT = 'SettingsCoopMWAlliesLayout'

local function check(key, default)
    return { key = key, renderer = 'checkbox', name = key, default = default }
end

local function number(key, default, min, max)
    return { key = key, renderer = 'number', name = key, default = default,
        argument = { integer = true, min = min, max = max } }
end

local function select(key, default, items)
    return { key = key, renderer = 'select', name = key, default = default, argument = { l10n = L10N, items = items } }
end

local ANCHORS = {
    AllyTopLeft = v2(0, 0), AllyTop = v2(0.5, 0), AllyTopRight = v2(1, 0),
    AllyLeft = v2(0, 0.5), AllyRight = v2(1, 0.5),
    AllyBottomLeft = v2(0, 1), AllyBottom = v2(0.5, 1), AllyBottomRight = v2(1, 1),
}

local sections, defaults = {}, {}

local function registerGroup(group)
    I.Settings.registerGroup(group)
    sections[group.key] = storage.playerSection(group.key)
    defaults[group.key] = {}
    for _, setting in ipairs(group.settings) do defaults[group.key][setting.key] = setting.default end
end

-- The saved settings of a character, and the defaults of those it doesn't have (reset alone would leave them nil)
local function restore(saved)
    for key, section in pairs(sections) do
        local values = {}
        for name, default in pairs(defaults[key]) do values[name] = default end
        for name, value in pairs(saved and saved[key] or {}) do values[name] = value end
        if values.AllySecondary == 'AllyHidden' then -- saved before each bar could be hidden
            values.AllySecondary, values.AllyMagickaBar, values.AllyFatigueBar = 'AllySideBySide', false, false
        end
        section:reset(values)
    end
end

I.Settings.registerPage { key = PAGE, l10n = L10N, name = 'AllyPage', description = 'AllyPageDescription' }
local VALUES = { 'AllyHidden', 'AllyValueCurrent', 'AllyValueMax' }

-- In proportion to the font size of the interface
local function fontSize(size) return math.floor(ui._getDefaultFontSize() * size / 16 + 0.5) end

registerGroup {
    key = DISPLAY, page = PAGE, l10n = L10N, name = 'AllyDisplay', order = 0, permanentStorage = true,
    settings = {
        check('AllyShow', true),
        check('AllyInMenus', false),
        check('AllyLevel', false),
        check('AllyHealthBar', true),
        check('AllyMagickaBar', true),
        check('AllyFatigueBar', true),
        select('AllySecondary', 'AllySideBySide', { 'AllySideBySide', 'AllyStacked' }),
        select('AllyValues', 'AllyValueMax', VALUES),
        select('AllyMagickaValues', 'AllyHidden', VALUES),
        select('AllyFatigueValues', 'AllyHidden', VALUES),
        select('AllyEffects', 'AllyBeside', { 'AllyHidden', 'AllyBeside', 'AllyBelow' }),
        number('AllyEffectSize', 16, 8, 48),
        number('AllyEffectsPerRow', 6, 1, 20),
        number('AllyLength', 120, 80, 500),
        number('AllyHealthHeight', 14, 5, 40),
        number('AllyMagickaHeight', 10, 5, 40),
        number('AllyFatigueHeight', 10, 5, 40),
        number('AllyBarSpacing', 2, 0, 40),
        number('AllySize', 100, 50, 200),
        number('AllyTextSize', fontSize(14), 8, 32),
        number('AllyHealthTextSize', math.max(fontSize(14) - 2, 8), 6, 32),
        number('AllyMagickaTextSize', fontSize(10), 6, 32),
        number('AllyFatigueTextSize', fontSize(10), 6, 32),
        number('AllyOpacity', 90, 20, 100),
    },
}
registerGroup {
    key = LAYOUT, page = PAGE, l10n = L10N, name = 'AllyLayout', order = 1, permanentStorage = true,
    settings = {
        select('AllyAnchor', 'AllyTopLeft', { 'AllyTopLeft', 'AllyTop', 'AllyTopRight', 'AllyRight', 'AllyBottomRight',
            'AllyBottom', 'AllyBottomLeft', 'AllyLeft' }),
        select('AllyDirection', 'AllyColumn', { 'AllyColumn', 'AllyRow' }),
        number('AllySpacing', 6, 0, 200),
        number('AllyOffsetX', 12, 0, 2000),
        number('AllyOffsetY', 6, 0, 2000),
    },
}

local display, layout = sections[DISPLAY], sections[LAYOUT]

-- Drawing of an ally

local white = ui.texture { path = 'white' }
local barTexture = ui.texture { path = 'textures/menu_bar_gray.dds' }
local black = util.color.rgb(0, 0, 0)
local DEFAULT_FONT_SIZE = 16
local BORDER = 2

local function gmstColor(name) return util.color.commaString(core.getGMST('FontColor_color_' .. name)) end
local colors = {
    text = gmstColor('normal'),
    header = gmstColor('header'),
    dead = gmstColor('disabled'),
    health = gmstColor('health'),
    magicka = gmstColor('magic'),
    fatigue = gmstColor('fatigue'),
}

local function round(value) return math.floor(value + 0.5) end

local function text(value, size, color, position, anchor)
    return {
        type = ui.TYPE.Text,
        props = {
            text = value, textSize = size, textSharp = true, textColor = color, textShadow = true, textShadowColor = black,
            position = position, anchor = anchor,
        },
    }
end

local function background(alpha)
    return { type = ui.TYPE.Image, props = { resource = white, color = black, alpha = alpha, relativeSize = v2(1, 1) } }
end

local function border() return { template = I.MWUI.templates.borders, props = { relativeSize = v2(1, 1) } } end

local function bar(stat, color, position, size)
    local ratio = stat.max > 0 and util.clamp(stat.current / stat.max, 0, 1) or 0
    local content = ui.content {
        background(0.7),
        {
            type = ui.TYPE.Image,
            props = {
                resource = barTexture, color = color, tileH = true,
                position = v2(BORDER, BORDER), size = v2((size.x - 2 * BORDER) * ratio, math.max(size.y - 2 * BORDER, 1)),
            },
        },
        border(),
    }
    return { props = { position = position, size = size }, content = content }
end

local function valueText(stat, mode)
    local current = ('%d'):format(math.floor(stat.current))
    return mode == 'AllyValueMax' and ('%s/%d'):format(current, math.floor(stat.max)) or current
end

local iconTextures = {}
-- The permanent effects (abilities, worn items), which come last, only fill what the others leave of two rows
local function effectIcons(ally, perRow)
    local result, seen = {}, {}
    for _, effect in ipairs(ally.effects) do
        local record = core.magic.effects.records[effect.id]
        if record and not seen[effect.id] and not (effect.constant and #result >= 2 * perRow) then
            seen[effect.id] = true
            iconTextures[record.icon] = iconTextures[record.icon] or ui.texture { path = record.icon }
            result[#result + 1] = iconTextures[record.icon]
        end
    end
    return result
end

-- Widget of an ally; mirrored: on the right side of the screen, the effects are on the left of the bars
local BARS = {
    { stat = 'health', shown = 'AllyHealthBar', height = 'AllyHealthHeight', values = 'AllyValues',
        textSize = 'AllyHealthTextSize' },
    { stat = 'magicka', shown = 'AllyMagickaBar', height = 'AllyMagickaHeight', values = 'AllyMagickaValues',
        textSize = 'AllyMagickaTextSize' },
    { stat = 'fatigue', shown = 'AllyFatigueBar', height = 'AllyFatigueHeight', values = 'AllyFatigueValues',
        textSize = 'AllyFatigueTextSize' },
}

-- The bars to show, from top to bottom: magicka and fatigue may share a row
local function barRows()
    local rows = {}
    for _, spec in ipairs(BARS) do
        if display:get(spec.shown) then
            local last = rows[#rows]
            if spec.stat == 'fatigue' and last and last[1].stat == 'magicka'
                and display:get('AllySecondary') == 'AllySideBySide' then
                last[2] = spec
            else
                rows[#rows + 1] = { spec }
            end
        end
    end
    return rows
end

local function renderAlly(ally, mirrored)
    local unit = ui._getDefaultFontSize() * display:get('AllySize') / 100 / DEFAULT_FONT_SIZE
    local font = display:get('AllyTextSize') -- not scaled by the size of the frames
    local function px(value) return round(value * unit) end

    local effects = display:get('AllyEffects')
    local length = px(display:get('AllyLength'))
    local nameHeight, gap, barGap = round(font * 1.15), px(2), px(display:get('AllyBarSpacing'))
    local icon = px(display:get('AllyEffectSize'))

    local rows = barRows()
    local height = nameHeight
    for i, row in ipairs(rows) do
        row.top = height + (i > 1 and barGap or 0)
        height = row.top
        for _, spec in ipairs(row) do height = math.max(height, row.top + px(display:get(spec.height))) end
    end
    if #rows == 0 and effects == 'AllyBeside' then effects = 'AllyBelow' end -- no bar to be beside

    local levelSize = display:get('AllyLevel') and math.max(height - nameHeight, font + px(4)) or 0
    local barsLeft = levelSize > 0 and levelSize + px(3) or 0
    local width = barsLeft + length
    local content = ui.content {}

    local iconsBeside = effects == 'AllyBeside'
    local perRow = display:get('AllyEffectsPerRow')
    local iconsWidth = effects == 'AllyHidden' and 0 or perRow * (icon + 1)
    local left = 0 -- of the bars, which stay at the edge of the screen when mirrored
    if mirrored then left = iconsBeside and iconsWidth + px(5) or math.max(0, iconsWidth - width) end

    local x = left + barsLeft
    if levelSize > 0 then
        content:add {
            props = { position = v2(left, nameHeight), size = v2(levelSize, levelSize) },
            content = ui.content { background(0.6), border() },
        }
        content:add(text(tostring(ally.level), font, colors.header,
            v2(left + levelSize / 2, nameHeight + levelSize / 2), v2(0.5, 0.5)))
        height = math.max(height, nameHeight + levelSize)
    end
    content:add(text(ally.name, font, ally.isDead and colors.dead or colors.text, v2(x, 0)))
    for _, row in ipairs(rows) do
        local barLength = #row == 1 and length or math.floor((length - barGap) / 2)
        for i, spec in ipairs(row) do
            local position = v2(i == 1 and x or x + length - barLength, row.top)
            local size = v2(barLength, px(display:get(spec.height)))
            local stat, mode = ally[spec.stat], display:get(spec.values)
            content:add(bar(stat, colors[spec.stat], position, size))
            if mode ~= 'AllyHidden' then
                content:add(text(valueText(stat, mode), display:get(spec.textSize), colors.header,
                    position + size / 2, v2(0.5, 0.5)))
            end
        end
    end

    if effects ~= 'AllyHidden' then
        local icons = effectIcons(ally, perRow)
        local iconRows = math.max(1, math.ceil(#icons / perRow))
        local top = iconsBeside and nameHeight or height + gap
        for i, texture in ipairs(icons) do
            local column = (i - 1) % perRow
            local iconX = column * (icon + 1)
            if iconsBeside then
                iconX = mirrored and left - px(5) - (column + 1) * (icon + 1) or width + px(5) + iconX
            end
            content:add {
                type = ui.TYPE.Image,
                props = {
                    resource = texture, size = v2(icon, icon),
                    position = v2(iconX, top + math.floor((i - 1) / perRow) * (icon + 1)),
                },
            }
        end
        if iconsBeside then
            width = width + px(5) + iconsWidth
        else
            width = math.max(width, iconsWidth)
        end
        -- A frame with many effects is taller: they never cover the next ally
        height = math.max(height, top + iconRows * (icon + 1) - 1)
    end

    return { props = { size = v2(width, height), alpha = ally.isDead and 0.6 or 1 }, content = content }
end

-- The panel

local enabled = true
local source = coop.getAllies
local render = renderAlly

local element = nil
local shown = '' -- what the element shows, to make it again only when that changes

local function describe(allies)
    local parts = {}
    for _, ally in ipairs(allies) do
        local line = { ally.name, ('level=%d dead=%s'):format(ally.level, tostring(ally.isDead)) }
        for _, name in ipairs { 'health', 'magicka', 'fatigue' } do
            line[#line + 1] = ('%s=%d/%d'):format(name, math.floor(ally[name].current), math.floor(ally[name].max))
        end
        local effects = {}
        for i, effect in ipairs(ally.effects) do effects[i] = effect.id end
        line[#line + 1] = 'effects=' .. table.concat(effects, ',')
        parts[#parts + 1] = table.concat(line, ' ')
    end
    return table.concat(parts, ' | ')
end

local function destroy()
    if element then element:destroy() end
    element = nil
    shown = ''
end

local function isVisible()
    return enabled and display:get('AllyShow') and I.UI.isHudVisible()
        and (display:get('AllyInMenus') or I.UI.getMode() == nil)
end

local function refresh()
    local allies = isVisible() and source() or {}
    if #allies == 0 then return destroy() end

    local description = describe(allies)
    if description == shown then return end

    local anchor = ANCHORS[layout:get('AllyAnchor')] or v2(0, 0)
    local row = layout:get('AllyDirection') == 'AllyRow'
    local spacing = layout:get('AllySpacing')
    local content = ui.content {}
    local width, height, offset = 0, 0, 0
    local frames = {}
    for i, ally in ipairs(allies) do
        frames[i] = render(ally, anchor.x == 1)
        local size = frames[i].props.size
        width, height = math.max(width, size.x), math.max(height, size.y)
        frames[i].props.position = row and v2(offset, 0) or v2(0, offset)
        offset = offset + (row and size.x or size.y) + spacing
        content:add(frames[i])
    end
    local size = row and v2(offset - spacing, height) or v2(width, offset - spacing)

    -- The distances are from the edges of the screen that the anchor touches
    local function inward(side, distance) return side == 0 and distance or side == 1 and -distance or 0 end
    local props = {
        relativePosition = anchor,
        anchor = anchor,
        position = v2(inward(anchor.x, layout:get('AllyOffsetX')), inward(anchor.y, layout:get('AllyOffsetY'))),
        size = size,
        alpha = display:get('AllyOpacity') / 100,
    }
    if element then
        element.layout.props = props
        element.layout.content = content
        element:update()
    else
        element = ui.create { layer = 'HUD', props = props, content = content }
    end
    shown = description
end

for _, section in pairs(sections) do
    section:subscribe(async:callback(destroy))
end

return {
    interfaceName = 'AllyPanel',
    ---
    -- The allies in the HUD.
    -- @module AllyPanel
    -- @usage -- Only the names
    -- require('openmw.interfaces').AllyPanel.setRenderer(function(ally)
    --     return { type = ui.TYPE.Text, props = { text = ally.name, textSize = 16, size = util.vector2(150, 20) } }
    -- end)
    interface = {
        --- Interface version
        version = 0,
        --- Shows or hides the panel, for a mod that has its own
        setEnabled = function(value) enabled = value; destroy() end,
        --- The function that gives the list to show, openmw.coop.getAllies by default (a mod may add companions)
        setSource = function(value) source = value or coop.getAllies; destroy() end,
        --- The function that makes the widget of an ally (its props.size is needed): `render(ally, mirrored)`, where
        -- mirrored says that the panel is on the right side of the screen; nil for the default one, `renderAlly`
        setRenderer = function(value) render = value or renderAlly; destroy() end,
        renderAlly = renderAlly,
        --- What the panel shows, as text (empty when it is hidden)
        describe = function() return shown end,
    },
    engineHandlers = {
        onFrame = refresh, -- each frame: a healer needs the health of the others at once
        -- The settings of this character. The sections are permanent storage, shared by every character of the
        -- profile: a character without saved settings (a new one) starts from the defaults, not from the last one.
        onInit = function() restore(nil) end,
        onSave = function()
            local saved = {}
            for key, section in pairs(sections) do saved[key] = section:asTable() end
            return saved
        end,
        onLoad = restore,
    },
}
