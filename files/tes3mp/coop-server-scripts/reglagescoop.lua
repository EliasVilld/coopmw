-- Reglages propres a la coop 0.52, envoyes a chaque joueur dans config.gameSettings (ID_GAME_SETTINGS, deja envoye
-- par le serveur 0.8.1 : aucun changement de binaire). Le client les lit et ne les recopie pas dans les reglages
-- d'OpenMW du joueur. Un serveur qui n'a pas ce script n'envoie rien : valeurs par defaut indiquees ci-dessous.

-- Mods Lua purement client (.omwscripts) : true = acceptes (defaut) ; false = le client affiche une fenetre avec la
-- cause du refus et la liste de ses mods en conflit, puis se deconnecte quand le joueur la ferme.
local AUTORISER_MODS_CLIENT = true

-- Combat entre joueurs (attaques, sorts nuisibles) : true = permis (defaut, comme TES3MP 0.8.1).
local AUTORISER_PVP = true

-- Combat entre joueurs allies (/invite) : true = permis (defaut, comme TES3MP 0.8.1) ; false = un allie ne peut pas
-- blesser un allie (les sorts benefiques, soins par exemple, passent toujours).
local AUTORISER_PVP_EQUIPE = false

table.insert(config.gameSettings, { name = "allow client-only mods", value = AUTORISER_MODS_CLIENT })
table.insert(config.gameSettings, { name = "allow pvp", value = AUTORISER_PVP })
table.insert(config.gameSettings, { name = "allow pvp in team", value = AUTORISER_PVP_EQUIPE })
