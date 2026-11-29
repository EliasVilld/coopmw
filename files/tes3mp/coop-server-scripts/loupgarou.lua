-- Robe de loup-garou (P19) pour TES3MP 0.8.1.
-- La robe "WerewolfRobe" est un objet technique que le jeu ajoute pendant la transformation et retire au retour.
-- Deconnecte en loup-garou, le joueur etait sauve avec la robe ; a la reconnexion, la transformation rejouee en
-- ajoutait une seconde, et le retour n'en retirait qu'une : une robe restait dans l'inventaire.
-- On ne sauve donc jamais la robe : elle est retiree de la fiche (inventaire et equipement) juste avant la sauvegarde
-- de deconnexion. Si le joueur est encore loup-garou, la transformation rejouee a la connexion la redonne.

local ROBE = "werewolfrobe"

local function estRobe(objet)
    return objet ~= nil and type(objet.refId) == "string" and string.lower(objet.refId) == ROBE
end

customEventHooks.registerValidator("OnPlayerDisconnect", function(eventStatus, pid)
    local joueur = Players[pid]
    if joueur == nil or joueur.data == nil then return end

    local retirees = 0
    local inventaire = joueur.data.inventory
    if inventaire ~= nil then
        for index, objet in pairs(inventaire) do
            if estRobe(objet) then
                retirees = retirees + (objet.count or 1)
                inventaire[index] = nil
            end
        end
        tableHelper.cleanNils(inventaire)
    end

    local equipement = joueur.data.equipment
    if equipement ~= nil then
        for emplacement, objet in pairs(equipement) do
            if estRobe(objet) then equipement[emplacement] = nil end
        end
    end

    if retirees > 0 then
        tes3mp.LogMessage(enumerations.log.INFO, "[loupgarou] robe retiree de la fiche de " ..
            logicHandler.GetChatName(pid) .. " avant sauvegarde (" .. retirees .. ")")
    end
end)
