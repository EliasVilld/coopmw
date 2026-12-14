-- Names that cells have in the translated versions of Morrowind: the scripts name cells in English, but the game of a
-- player only knows those of its own Morrowind.esm. By English name, then by language (see tes3mp.GetGameLanguage)
local cellTranslations = {
    ["Seyda Neen, Census and Excise Office"] = {
        fr = "Seyda Nihyn, Bureau des Taxes et du Recensement"
    }
}

-- The name of the cell in the given language, or the given name if no other is known
function cellTranslations.GetName(cellDescription, language)
    local translations = cellTranslations[cellDescription]
    return translations ~= nil and translations[language] or cellDescription
end

return cellTranslations
