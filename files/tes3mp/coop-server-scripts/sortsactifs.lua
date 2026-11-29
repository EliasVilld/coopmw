-- Retrait des effets empilables (P14) pour TES3MP 0.8.1.
-- Au retrait d'un sort actif (ID_PLAYER_SPELLS_ACTIVE, action REMOVE), le serveur supprime toujours l'instance n° 1
-- du sort dans la fiche du joueur (BasePlayer:SaveSpellsActive). Pour un effet empilable (deux potions identiques
-- bues a la suite), ce n'est pas toujours celle qui vient de finir ; et une fois l'instance n° 1 retiree, les
-- retraits suivants ne retirent plus rien : les autres instances restaient a vie dans la fiche et revenaient a
-- chaque reconnexion.
-- Avant le traitement normal, on place donc en n° 1 l'instance qui se termine le plus tot (debut + plus long temps
-- restant de ses effets, en secondes reelles). Le paquet ne porte pas d'identifiant d'instance (format 0.8.1) :
-- c'est la meilleure estimation possible cote serveur.

local function finEstimee(instance)
    local resteMax = 0
    for _, effet in pairs(instance.effects or {}) do
        if type(effet.timeLeft) == "number" and effet.timeLeft > resteMax then resteMax = effet.timeLeft end
    end
    return (instance.startTime or 0) + resteMax
end

customEventHooks.registerValidator("OnPlayerSpellsActive", function(eventStatus, pid, playerPacket)
    local joueur = Players[pid]
    if joueur == nil or joueur.data == nil or joueur.data.spellsActive == nil then return end
    if playerPacket == nil or playerPacket.action ~= enumerations.spellbook.REMOVE then return end

    for spellId, _ in pairs(playerPacket.spellsActive or {}) do
        local instances = joueur.data.spellsActive[spellId]
        if instances ~= nil then
            local meilleurIndex, meilleureFin = nil, nil
            for index, instance in pairs(instances) do
                local fin = finEstimee(instance)
                if meilleureFin == nil or fin < meilleureFin then
                    meilleurIndex, meilleureFin = index, fin
                end
            end
            if meilleurIndex ~= nil and meilleurIndex ~= 1 then
                instances[1], instances[meilleurIndex] = instances[meilleurIndex], instances[1]
            end
        end
    end
end)

-- Apres le traitement normal : un sort sans plus aucune instance est retire de la fiche (sinon une table vide
-- restait et partait a chaque connexion)
customEventHooks.registerHandler("OnPlayerSpellsActive", function(eventStatus, pid, playerPacket)
    local joueur = Players[pid]
    if joueur == nil or joueur.data == nil or joueur.data.spellsActive == nil then return end
    if playerPacket == nil or playerPacket.action ~= enumerations.spellbook.REMOVE then return end
    for spellId, _ in pairs(playerPacket.spellsActive or {}) do
        local instances = joueur.data.spellsActive[spellId]
        if instances ~= nil and next(instances) == nil then
            joueur.data.spellsActive[spellId] = nil
        end
    end
end)
