# What CoopMW changes

Everything we have added or repaired since November 27, 2026, with a link to the code.

CoopMW started from [Gabriel Max](https://github.com/dev-zetta)'s port of TES3MP to OpenMW 0.52. Many of the first fixes
put back TES3MP features that had got lost on the way. Later ones go after older multiplayer bugs, or add things we
wanted ourselves.

**Working on OpenMW?** The first section is for you.

There is no beta yet: this is what you get by building the `dev` branch. Keep the client, the server and its scripts on the
same version.

The first commits are big, so several lines can share the same link.

- [OpenMW fixes](#openmw-fixes): bugs of the engine itself
- [Bug fixes](#bug-fixes): what was broken in multiplayer
- [Improvements](#improvements): what is new

## OpenMW fixes

### Ours, free to take

Both bugs are in OpenMW's own code, which was still the same on OpenMW's `master` on December 6, 2026.

| Bug fixed | In single-player too? | Commit |
|---|---|---|
| **Long log lines lose characters.** A message longer than the log's buffer is written in pieces, and the first character of each piece was mistaken for the log level and dropped. Only the start of a line is read that way now. | Yes, same code | [`e8edc3703e`](https://github.com/EliasVilld/coopmw/commit/e8edc3703eb2c6c9c665df35191c7aacc0eb7d2e) (`components/debug/debugging.cpp` only) |
| **Some conversations never end.** Ask about the "East Empire Company" away from Ebonheart: the question leads back to itself, with no way to say goodbye. When every choice leads back to the same answer, the question is now dropped. The data is at fault too, so it can be turned off in the launcher. | Yes, from reading the code; we only played it online | [`3c1f009ef8`](https://github.com/EliasVilld/coopmw/commit/3c1f009ef829986a4f4da0d41a8c4d6e589612c9), [`7b5d06a60b`](https://github.com/EliasVilld/coopmw/commit/7b5d06a60b2588b018f04f766a64066cdf38f23c) |

### Borrowed from OpenMW

These are not ours. The OpenMW team fixed them after the port, and we took them early. Thank you!

| Bug fixed | Author of the fix | Original fix | Our copy |
|---|---|---|---|
| Loading a game while a Lua teleport was waiting could crash. | [Evil Eye](https://gitlab.com/Assumeru) | [`cd314f3550`](https://gitlab.com/OpenMW/openmw/-/commit/cd314f355009015103d8e477230fdc67f6efc032) | [`e8edc3703e`](https://github.com/EliasVilld/coopmw/commit/e8edc3703eb2c6c9c665df35191c7aacc0eb7d2e) |
| Empty or damaged Lua storage could crash the game. | [Dave Corley](https://gitlab.com/magicaldave1) | [`8c09e3851d`](https://gitlab.com/OpenMW/openmw/-/commit/8c09e3851d851dd26dfbe3902b090890f8630d75) | [`e8edc3703e`](https://github.com/EliasVilld/coopmw/commit/e8edc3703eb2c6c9c665df35191c7aacc0eb7d2e) |
| A Lua mod looking at a thrown weapon that had just hit could crash the game. | [Evil Eye](https://gitlab.com/Assumeru) | [`5937db8a99`](https://gitlab.com/OpenMW/openmw/-/commit/5937db8a99312ec497c650334337852d49d06a61) | [`e8edc3703e`](https://github.com/EliasVilld/coopmw/commit/e8edc3703eb2c6c9c665df35191c7aacc0eb7d2e) |
| Spellmaking and enchanting windows mixed up effects with the same name, or none. | [Evil Eye](https://gitlab.com/Assumeru) | [`867bc7e904`](https://gitlab.com/OpenMW/openmw/-/commit/867bc7e90407e80ef7b34daddba221d1d2a293bc) | [`e8edc3703e`](https://github.com/EliasVilld/coopmw/commit/e8edc3703eb2c6c9c665df35191c7aacc0eb7d2e) |
| The game froze when someone turned their head towards something that isn't a person or a creature. | [Malte Hammar](https://gitlab.com/Eb-dur) | [`d74869d03e`](https://gitlab.com/OpenMW/openmw/-/commit/d74869d03e9cd5f30c4b52f20977e157d16a80d0) | [`e8edc3703e`](https://github.com/EliasVilld/coopmw/commit/e8edc3703eb2c6c9c665df35191c7aacc0eb7d2e) |
| Line of sight went wrong between two actors at the very same spot. | [Aussiemon](https://gitlab.com/Aussiemon) | [`5f1b7049c6`](https://gitlab.com/OpenMW/openmw/-/commit/5f1b7049c6b708b8554948730866fc9577fe33d0) | [`e8edc3703e`](https://github.com/EliasVilld/coopmw/commit/e8edc3703eb2c6c9c665df35191c7aacc0eb7d2e) |
| A menu mod that saved with no game running crashed. | [elsid](https://gitlab.com/elsid) | [`9329534a86`](https://gitlab.com/OpenMW/openmw/-/commit/9329534a8613715823437b0dccacb37e6f797d21) | [`e8edc3703e`](https://github.com/EliasVilld/coopmw/commit/e8edc3703eb2c6c9c665df35191c7aacc0eb7d2e) |
| Keyboard focus in menus got stuck or lost after a click. | [blagish](https://gitlab.com/blagish) | [`027302c75b`](https://gitlab.com/OpenMW/openmw/-/commit/027302c75b6f2fba021c1162508af4e08f4cc1e8) | [`e8edc3703e`](https://github.com/EliasVilld/coopmw/commit/e8edc3703eb2c6c9c665df35191c7aacc0eb7d2e) |

## Bug fixes

**Where the bug came from:**

- `TES3MP 0.8.1`: it was already there in the last TES3MP release.
- `MWNet`: it came with the port to OpenMW 0.52 that we started from. MWNet has gone its own way since, and may have fixed
  it too.
- `-`: we don't know yet.

### Fights

| Bug fixed | Where the bug came from | Commit |
|---|---|---|
| Melee, arrows and thrown weapons didn't work properly between players. | MWNet | [`8619dd3465`](https://github.com/EliasVilld/coopmw/commit/8619dd346530f1c580d53f9bae9bb4ac1f61fbd3) |
| Deaths weren't credited to the right killer. | MWNet | [`8619dd3465`](https://github.com/EliasVilld/coopmw/commit/8619dd346530f1c580d53f9bae9bb4ac1f61fbd3) |
| NPCs swung one way on your screen and another way on your friend's. | MWNet | [`12d86864fb`](https://github.com/EliasVilld/coopmw/commit/12d86864fb4c354624f91c5e7ae248019b4d63f3) |
| Some creatures seen by another player didn't attack until someone hit them. | - | [`ede640e399`](https://github.com/EliasVilld/coopmw/commit/ede640e399075a88cd4ee4bd48e14117b00b18ef) |
| Combat music never played online. | MWNet | [`5e919788d5`](https://github.com/EliasVilld/coopmw/commit/5e919788d5ef0c62933823fe3037f3c1b3eba2c1) |
| Your friend's summons attacked you over hits traded before you became allies. | TES3MP 0.8.1 | [`15cac1fbb5`](https://github.com/EliasVilld/coopmw/commit/15cac1fbb549ea9e5e8740f25e45d7980b08bf49) |
| An arrow landing on the ground could hurt the last player you hit. | TES3MP 0.8.1 | [`15cac1fbb5`](https://github.com/EliasVilld/coopmw/commit/15cac1fbb549ea9e5e8740f25e45d7980b08bf49) |
| Dying with a weapon drawn could leave you unable to fight. | - | [`15cac1fbb5`](https://github.com/EliasVilld/coopmw/commit/15cac1fbb549ea9e5e8740f25e45d7980b08bf49) |
| You came back to life with a single point of fatigue. | MWNet | [`15cac1fbb5`](https://github.com/EliasVilld/coopmw/commit/15cac1fbb549ea9e5e8740f25e45d7980b08bf49) |
| For a third player watching, the victim of a hit could drop dead for a moment, then get better. | MWNet | [`700bb2592a`](https://github.com/EliasVilld/coopmw/commit/700bb2592ac0db0fcae8fc4a2f844dcb813af262) |
| NPCs forgot their fight when another player's game took over. | TES3MP 0.8.1 | [`2fed5d0ae8`](https://github.com/EliasVilld/coopmw/commit/2fed5d0ae8c9ab634ee6f15dbc9af8f0c8203ce5) |
| Hostile creatures turned peaceful for good when another player's game took over. | TES3MP 0.8.1 | [`7e0dd666e0`](https://github.com/EliasVilld/coopmw/commit/7e0dd666e0b5a63a01bc650b3f609f16d54b0710) |
| Enemies gave up and went home when the player they chased ran too far from the player running them. | TES3MP 0.8.1 | [`0e28ac52b3`](https://github.com/EliasVilld/coopmw/commit/0e28ac52b3738836d76fe2f1105ed7a6cf017b4d) |

### Magic

| Bug fixed | Where the bug came from | Commit |
|---|---|---|
| Other players didn't see your spells, summons and their effects. | MWNet | [`8619dd3465`](https://github.com/EliasVilld/coopmw/commit/8619dd346530f1c580d53f9bae9bb4ac1f61fbd3) |
| Lock and Open spells only worked for their caster, and powers could be used again after a reconnection. | MWNet | [`8619dd3465`](https://github.com/EliasVilld/coopmw/commit/8619dd346530f1c580d53f9bae9bb4ac1f61fbd3) |
| Absorb spells took from the victim but gave nothing to the caster. | MWNet | [`49920d3140`](https://github.com/EliasVilld/coopmw/commit/49920d3140a63920eec4806fe24619a388bbf1c5) |
| Your copy on a friend's screen had your friend's abilities instead of your own. | TES3MP 0.8.1 | [`5e919788d5`](https://github.com/EliasVilld/coopmw/commit/5e919788d5ef0c62933823fe3037f3c1b3eba2c1) |
| Spells cast by NPCs from a script did nothing on other players' screens. | TES3MP 0.8.1 | [`5e919788d5`](https://github.com/EliasVilld/coopmw/commit/5e919788d5ef0c62933823fe3037f3c1b3eba2c1) |
| Curing an NPC's disease could cure your own on the server. | TES3MP 0.8.1 | [`5e919788d5`](https://github.com/EliasVilld/coopmw/commit/5e919788d5ef0c62933823fe3037f3c1b3eba2c1) |
| Effects ended by Dispel or a script stayed active for the others. | MWNet | [`79926ac649`](https://github.com/EliasVilld/coopmw/commit/79926ac64975427f877cab627c869c4ff2b882fd) |
| Abilities that fortify an attribute were counted again each time you came back. | MWNet | [`ddff4ccf88`](https://github.com/EliasVilld/coopmw/commit/ddff4ccf88512d3cece76a8e8877baebc537b2a5) |
| Your last bit of lost or regained health, magicka or fatigue was never sent. | TES3MP 0.8.1 | [`ddff4ccf88`](https://github.com/EliasVilld/coopmw/commit/ddff4ccf88512d3cece76a8e8877baebc537b2a5) |
| Abilities and diseases gained during the game weren't shown to the other players. | TES3MP 0.8.1 | [`5fbf773fd1`](https://github.com/EliasVilld/coopmw/commit/5fbf773fd1152f54de3e02168c58f6ce9955b7f4) |
| On joining, you didn't see the abilities, diseases and spell effects the others already had. | TES3MP 0.8.1 | [`7f5761977b`](https://github.com/EliasVilld/coopmw/commit/7f5761977b1ff529e8729c370da35c36bdefd138), [`b8ad84c907`](https://github.com/EliasVilld/coopmw/commit/b8ad84c907d34aaad88a73f456db865009623bba) |
| A fortified skill, from a shrine blessing for instance, could wipe all your active effects when you came back. | MWNet | [`6aee3bb48f`](https://github.com/EliasVilld/coopmw/commit/6aee3bb48fa5ced203d3246daf2bf2b49c4ef335), [`34c0636449`](https://github.com/EliasVilld/coopmw/commit/34c06364490d06557babd5bfcae4fe262355d38c) |
| Casting a spell again before it ran out could lose it. | TES3MP 0.8.1 | [`2b656a2289`](https://github.com/EliasVilld/coopmw/commit/2b656a22890ab64b176d13f340be224a44fd23c1) |
| Coming back could cost you spell time: earlier sessions and time away were taken off again. | TES3MP 0.8.1 | [`36e11d67f0`](https://github.com/EliasVilld/coopmw/commit/36e11d67f0aea800383743a4387067e8d2f77d7d) |
| Finished spells left an empty entry in the player's file. | TES3MP 0.8.1 | [`3a96fb53b4`](https://github.com/EliasVilld/coopmw/commit/3a96fb53b4bb49f32cd6fef818703fe3322d3732) |
| Leaving as a werewolf gave you a spare robe when you came back. | TES3MP 0.8.1 | [`d2b9ba7529`](https://github.com/EliasVilld/coopmw/commit/d2b9ba752971bb7134a523f6e61e0410d7f48283) |

### Quests and dialogue

| Bug fixed | Where the bug came from | Commit |
|---|---|---|
| Journal entries and topics never reached the server, so they were neither shared nor kept. | MWNet | [`7c19c11054`](https://github.com/EliasVilld/coopmw/commit/7c19c11054818c508dece671b658dde52afef491), [`b4b1351045`](https://github.com/EliasVilld/coopmw/commit/b4b13510457ea4401766aa4b8f3da29b97b1a667) |
| Quest variables were never shared. | MWNet | [`7c19c11054`](https://github.com/EliasVilld/coopmw/commit/7c19c11054818c508dece671b658dde52afef491) |
| Bounties and arrests went wrong. Guards could even arrest you in the middle of a conversation. | MWNet | [`79b14254a9`](https://github.com/EliasVilld/coopmw/commit/79b14254a9c9dd04e57cbbd81fb2a95dbed7cbe2), [`c8dec02285`](https://github.com/EliasVilld/coopmw/commit/c8dec022854b3a6695a97a94b3b119dd7f882b71) |
| Killing someone with a spell could go unpunished. | - | [`c8dec02285`](https://github.com/EliasVilld/coopmw/commit/c8dec022854b3a6695a97a94b3b119dd7f882b71) |
| In a new world, people and objects meant for later in a quest were there from the start, until an admin typed a command. | TES3MP 0.8.1 | [`2a2de60cb5`](https://github.com/EliasVilld/coopmw/commit/2a2de60cb5089f9de81f53178d3dcda87a76bceb) |
| A new character missed the group's reputation, map and world changes, and could reset everyone's reputation. | TES3MP 0.8.1 | [`ae64d58abc`](https://github.com/EliasVilld/coopmw/commit/ae64d58abc347121f21f4af687996a40193a7a37) |
| Quest steps with no journal text only counted for the player who reached them. | TES3MP 0.8.1 | [`89a3ad452c`](https://github.com/EliasVilld/coopmw/commit/89a3ad452ced31bd76b648c33ec82c6ff98b1807) |
| A quest step could play twice, or forget part of its state. | TES3MP 0.8.1 | [`b17b84e069`](https://github.com/EliasVilld/coopmw/commit/b17b84e069511a00bb2d0bff4437fcb6c3ff8e7a) |
| A few quests could only be finished by whoever started them, without leaving: the Skaal ritual stones, Hrothmund's Barrow, the weather machine, the shrine of Malacath. | TES3MP 0.8.1 | [`f43de59493`](https://github.com/EliasVilld/coopmw/commit/f43de59493dcc973732db786394e42608333757d), [`a2ac2b461c`](https://github.com/EliasVilld/coopmw/commit/a2ac2b461cb5dca9310a289a9c870aac3dcd065d) |
| People moved by a quest out of a place nobody had visited went back there. | TES3MP 0.8.1 | [`48f851a793`](https://github.com/EliasVilld/coopmw/commit/48f851a793663659d74665172d4b605a97d57d3b) |
| Quests that wait for something, such as a stronghold being built, stopped when a player left. | TES3MP 0.8.1 | [`b579acd850`](https://github.com/EliasVilld/coopmw/commit/b579acd850a42a7437f5b6682a4bae9bd1cfb38b), [`b2b838a086`](https://github.com/EliasVilld/coopmw/commit/b2b838a086d3e1ea644ae2be240c950cdce0b3a6) |
| Two reputation gains at the same moment counted as one. | TES3MP 0.8.1 | [`2a9e438429`](https://github.com/EliasVilld/coopmw/commit/2a9e4384293f5b0b3711b4b831a76ff2c106b310) |

### NPCs and companions

| Bug fixed | Where the bug came from | Commit |
|---|---|---|
| The game crashed when a companion went through a door. | MWNet | [`ede640e399`](https://github.com/EliasVilld/coopmw/commit/ede640e399075a88cd4ee4bd48e14117b00b18ef) |
| NPCs could get stuck turning on the spot on other players' screens. | - | [`12d86864fb`](https://github.com/EliasVilld/coopmw/commit/12d86864fb4c354624f91c5e7ae248019b4d63f3) |
| NPCs and creatures moved by a script stayed put for the others if they were standing still. | TES3MP 0.8.1 | [`12d86864fb`](https://github.com/EliasVilld/coopmw/commit/12d86864fb4c354624f91c5e7ae248019b4d63f3) |
| `StartCombat` and `StopCombat` in a script only worked for some players. | TES3MP 0.8.1 | [`79b14254a9`](https://github.com/EliasVilld/coopmw/commit/79b14254a9c9dd04e57cbbd81fb2a95dbed7cbe2) |
| The dead fell over again in front of you when you walked in. | MWNet | [`5e919788d5`](https://github.com/EliasVilld/coopmw/commit/5e919788d5ef0c62933823fe3037f3c1b3eba2c1) |
| Bodies that were moved stayed where they were for everyone else. | TES3MP 0.8.1 | [`5e919788d5`](https://github.com/EliasVilld/coopmw/commit/5e919788d5ef0c62933823fe3037f3c1b3eba2c1) |
| NPCs bumped into each other online. | TES3MP 0.8.1 | [`06ece07ac6`](https://github.com/EliasVilld/coopmw/commit/06ece07ac6aac7b01dfdbfecb9d77ee0d208d7e6) |
| NPCs stood still next to you if the player running them was far away. | MWNet | [`b812d67fea`](https://github.com/EliasVilld/coopmw/commit/b812d67fea0fe66c9303568b7e9f369f001efa9a) |
| Companions stopped at the door when another player was already on the other side. | TES3MP 0.8.1, MWNet | [`2b356ca624`](https://github.com/EliasVilld/coopmw/commit/2b356ca6242f43a20254384b9dd0e23d26bafe3a) |
| Companions forgot whom they were following after a reconnection. | TES3MP 0.8.1 | [`4493ad4222`](https://github.com/EliasVilld/coopmw/commit/4493ad42227bf9b0995ffc25ce83644dda54143b) |
| Escorts stood still, and "wait here" was ignored, when another player's game ran them. | TES3MP 0.8.1 | [`f7dde99b7e`](https://github.com/EliasVilld/coopmw/commit/f7dde99b7ea6d412e31ced0f443a988aeda253a4) |
| Someone brought back by a script could stay gone for the others. | MWNet | [`f3ec7d1414`](https://github.com/EliasVilld/coopmw/commit/f3ec7d1414633837235e273d1e0a20e14f3a0ded) |
| Resetting a place could leave the same person in two places. | TES3MP 0.8.1 | [`5f5c85eff7`](https://github.com/EliasVilld/coopmw/commit/5f5c85eff76e1c6771b5f2df622ade92909e7a1a) |

### Items and containers

| Bug fixed | Where the bug came from | Commit |
|---|---|---|
| Doors opened and shut at once, and items were picked up twice. | MWNet | [`6ecdc01c3a`](https://github.com/EliasVilld/coopmw/commit/6ecdc01c3a731c4cecf5ff30ccb6d95b3344795a) |
| Opening some containers could crash the game, and their contents weren't shared. | MWNet | [`6ecdc01c3a`](https://github.com/EliasVilld/coopmw/commit/6ecdc01c3a731c4cecf5ff30ccb6d95b3344795a), [`938ca36e21`](https://github.com/EliasVilld/coopmw/commit/938ca36e2155822bf10e4a022c53c9ac3abf7eb7) |
| Items you dropped couldn't be picked up by others. | MWNet | [`690d723d67`](https://github.com/EliasVilld/coopmw/commit/690d723d679c99df14fdb9cff22e768e04d54565) |
| Enchanted items, home-made spells, filled soul gems and repairs could be lost when you left. | MWNet | [`690d723d67`](https://github.com/EliasVilld/coopmw/commit/690d723d679c99df14fdb9cff22e768e04d54565) |
| Splitting a stack of items ate some of them. | MWNet | [`8619dd3465`](https://github.com/EliasVilld/coopmw/commit/8619dd346530f1c580d53f9bae9bb4ac1f61fbd3) |
| Items and creatures created by a script appeared twice. | MWNet | [`7c19c11054`](https://github.com/EliasVilld/coopmw/commit/7c19c11054818c508dece671b658dde52afef491) |
| Alchemy used up the wrong number of ingredients. | MWNet | [`7c19c11054`](https://github.com/EliasVilld/coopmw/commit/7c19c11054818c508dece671b658dde52afef491) |
| Locks set by a script ignored their level. | MWNet | [`7c19c11054`](https://github.com/EliasVilld/coopmw/commit/7c19c11054818c508dece671b658dde52afef491) |
| Locking something again with a bare `Lock` in a script wasn't shared. | TES3MP 0.8.1 | [`7c19c11054`](https://github.com/EliasVilld/coopmw/commit/7c19c11054818c508dece671b658dde52afef491) |
| Drinking a potion from a quick key drew your weapon. | MWNet | [`49920d3140`](https://github.com/EliasVilld/coopmw/commit/49920d3140a63920eec4806fe24619a388bbf1c5) |
| Items a script put in a chest far away could get lost. | - | [`ad3eda73bc`](https://github.com/EliasVilld/coopmw/commit/ad3eda73bc935ddf6f02c733ce9f8f58b1f12ff5) |
| A chest you had already looked into kept its old contents if something changed while you were elsewhere. | TES3MP 0.8.1 | [`6993aab61d`](https://github.com/EliasVilld/coopmw/commit/6993aab61da942f09f7dd767a5e6658623302ffc) |
| Worn or partly used items could stay in a container after being taken out. | TES3MP 0.8.1 | [`bd09634b84`](https://github.com/EliasVilld/coopmw/commit/bd09634b8496dc38bc24cacaa2f40d4b38f15a14) |
| Someone wearing an item made in game could look half dressed. | TES3MP 0.8.1 | [`751cb39a17`](https://github.com/EliasVilld/coopmw/commit/751cb39a17624f1265a7f93f1a0d60fa1cd9931b) |
| On joining, you only saw the gear and stats the others had changed last. | TES3MP 0.8.1 | [`c4ef8523e3`](https://github.com/EliasVilld/coopmw/commit/c4ef8523e3a039eebe407745bceb74822d34681f) |

### The shared world

| Bug fixed | Where the bug came from | Commit |
|---|---|---|
| Players could each have their own weather. | MWNet | [`79b14254a9`](https://github.com/EliasVilld/coopmw/commit/79b14254a9c9dd04e57cbbd81fb2a95dbed7cbe2) |
| Windows could show day for one player and night for another in the same room. | TES3MP 0.8.1 | [`5bfa18fd4a`](https://github.com/EliasVilld/coopmw/commit/5bfa18fd4ab42532a0097e7869a0be6bf4397658) |
| Voices and music sent by the server didn't play, videos came late, and you couldn't hear each other's sounds. | MWNet | [`7c19c11054`](https://github.com/EliasVilld/coopmw/commit/7c19c11054818c508dece671b658dde52afef491), [`b4b1351045`](https://github.com/EliasVilld/coopmw/commit/b4b13510457ea4401766aa4b8f3da29b97b1a667) |
| Objects moved or turned by a script stayed as they were for the others. | TES3MP 0.8.1 | [`79b14254a9`](https://github.com/EliasVilld/coopmw/commit/79b14254a9c9dd04e57cbbd81fb2a95dbed7cbe2), [`b4b1351045`](https://github.com/EliasVilld/coopmw/commit/b4b13510457ea4401766aa4b8f3da29b97b1a667) |
| Objects turned by a script faced a different way for each player. | TES3MP 0.8.1, MWNet | [`49920d3140`](https://github.com/EliasVilld/coopmw/commit/49920d3140a63920eec4806fe24619a388bbf1c5), [`a44d30af8e`](https://github.com/EliasVilld/coopmw/commit/a44d30af8ed08d76f47bfc31c2adaf7256097d67) |
| Travelling or training put your clock ahead of everyone else's. | MWNet | [`79b14254a9`](https://github.com/EliasVilld/coopmw/commit/79b14254a9c9dd04e57cbbd81fb2a95dbed7cbe2) |
| Joining players got the wrong time of day, and turning the clock back took a while to work. | TES3MP 0.8.1 | [`457ca11355`](https://github.com/EliasVilld/coopmw/commit/457ca1135574efe3e5460a9150f66fb9a2ac95ee), [`ff723b7bb1`](https://github.com/EliasVilld/coopmw/commit/ff723b7bb105c79271fe3537e8d046889893a3d9) |
| The explored map was no longer shared. | MWNet | [`7c19c11054`](https://github.com/EliasVilld/coopmw/commit/7c19c11054818c508dece671b658dde52afef491), [`07d5356ab1`](https://github.com/EliasVilld/coopmw/commit/07d5356ab153b666a68d96e33b0cc22e41de7ea9) |
| Sharing the map failed with a larger map size in your settings. | TES3MP 0.8.1 | [`b7f7e2af14`](https://github.com/EliasVilld/coopmw/commit/b7f7e2af142e0028b767e7ef8ace7b6ecf7277d6) |
| Turning map sharing on made returning players lose their own map. | TES3MP 0.8.1 | [`2ccf3e4b2e`](https://github.com/EliasVilld/coopmw/commit/2ccf3e4b2e4be07266c99fc7008100b68a257b35) |
| Player markers could jump to the wrong place on the map. | TES3MP 0.8.1 | [`d1449d821d`](https://github.com/EliasVilld/coopmw/commit/d1449d821d6212c67004c83a4d1a3eba3fe49491) |
| Resetting a place did nothing. | MWNet | [`7c19c11054`](https://github.com/EliasVilld/coopmw/commit/7c19c11054818c508dece671b658dde52afef491) |
| Resetting a place could crash the players who had just left it. | TES3MP 0.8.1 | [`e8edc3703e`](https://github.com/EliasVilld/coopmw/commit/e8edc3703eb2c6c9c665df35191c7aacc0eb7d2e) |

### Joining and accounts

| Bug fixed | Where the bug came from | Commit |
|---|---|---|
| Joining could overwrite your saved stats with beginner values. | MWNet | [`8619dd3465`](https://github.com/EliasVilld/coopmw/commit/8619dd346530f1c580d53f9bae9bb4ac1f61fbd3) |
| Changing servers or coming back without restarting the game left bits of the last session behind. | MWNet | [`b4b1351045`](https://github.com/EliasVilld/coopmw/commit/b4b13510457ea4401766aa4b8f3da29b97b1a667), [`a44d30af8e`](https://github.com/EliasVilld/coopmw/commit/a44d30af8ed08d76f47bfc31c2adaf7256097d67) |
| Custom classes blocked character creation. | MWNet | [`a37728be3c`](https://github.com/EliasVilld/coopmw/commit/a37728be3cb6c1975155262b4afeb2cdf3bd7fbc) |
| Custom classes weren't shown to the other players. | TES3MP 0.8.1 | [`a37728be3c`](https://github.com/EliasVilld/coopmw/commit/a37728be3cb6c1975155262b4afeb2cdf3bd7fbc) |
| On Windows, a new account whose name only differed by an accented capital could replace an existing one. | TES3MP 0.8.1 | [`e72d1837d8`](https://github.com/EliasVilld/coopmw/commit/e72d1837d89e8fa19f1fb681ca9e034cab5a4a2e) |
| A new character was offered the name of the last one you made. | MWNet | [`53f98b9dc1`](https://github.com/EliasVilld/coopmw/commit/53f98b9dc12a295df821b33f49b9d9ca683e621c) |
| Giving up on a new character could block the chat in your next game. | MWNet | [`6e4879a78c`](https://github.com/EliasVilld/coopmw/commit/6e4879a78c7ad5b8053955a7b1ee19c3e34fa0b4) |
| You fell out of the air when joining. | - | [`14f5851b24`](https://github.com/EliasVilld/coopmw/commit/14f5851b24a149fed7ce949be520cd8695593df8) |
| An ally who had reconnected couldn't be invited again. | TES3MP 0.8.1 | [`433ccc4288`](https://github.com/EliasVilld/coopmw/commit/433ccc42882604b6eab6c79d9b6cd998ebe3cd7f) |
| Servers given by a name instead of an address showed no ping. | MWNet | [`8352c6a73d`](https://github.com/EliasVilld/coopmw/commit/8352c6a73de922408a5eff720f9ebd4815e2e8c1) |

### Menus and languages

| Bug fixed | Where the bug came from | Commit |
|---|---|---|
| A box opened by the server could crash the game later on. | TES3MP 0.8.1 | [`4ce04a190a`](https://github.com/EliasVilld/coopmw/commit/4ce04a190a45c7bb0577370ed94dc304e3d212d7) |
| Quick load worked online, and swapped the shared world for your own save. | MWNet | [`79b14254a9`](https://github.com/EliasVilld/coopmw/commit/79b14254a9c9dd04e57cbbd81fb2a95dbed7cbe2) |
| The game shared OpenMW's settings and saves. It now has its own folder and leaves OpenMW's alone. | TES3MP 0.8.1 | [`d97a1dafb0`](https://github.com/EliasVilld/coopmw/commit/d97a1dafb05c8c675defab79ada621326be6468a), [`57a023d84f`](https://github.com/EliasVilld/coopmw/commit/57a023d84fdaa7a56f3a2c1ee711654357ccf4ca) |

### Hosting

| Bug fixed | Where the bug came from | Commit |
|---|---|---|
| Some server settings, such as difficulty and beds, were ignored. | MWNet | [`79b14254a9`](https://github.com/EliasVilld/coopmw/commit/79b14254a9c9dd04e57cbbd81fb2a95dbed7cbe2) |
| Server settings overwrote each player's own for good. | TES3MP 0.8.1 | [`72b94ad4d2`](https://github.com/EliasVilld/coopmw/commit/72b94ad4d24fe411b7d6377a8e03fbae0ba8edf3) |
| Places with accents in their name could lose their saved state. | TES3MP 0.8.1 | [`e8edc3703e`](https://github.com/EliasVilld/coopmw/commit/e8edc3703eb2c6c9c665df35191c7aacc0eb7d2e) |
| A broken script took the server down. | TES3MP 0.8.1 | [`388844468a`](https://github.com/EliasVilld/coopmw/commit/388844468a4f0aa5a6cdcd84e2c9160d4a7266aa) |
| So did a damaged player file. | TES3MP 0.8.1 | [`242c175eb0`](https://github.com/EliasVilld/coopmw/commit/242c175eb0d5800647c65bdb64694e508c0dc1d8) |
| Stopping the server saved nothing and told nobody. | TES3MP 0.8.1 | [`8fd4f21c20`](https://github.com/EliasVilld/coopmw/commit/8fd4f21c20ed65234f2157b90e6db8c5b7d49125), [`20a705307e`](https://github.com/EliasVilld/coopmw/commit/20a705307e802ae617b403f0ec6474571fe6a52c) |
| On Windows, Ctrl+C or closing the window killed the server instead of asking it to stop. | TES3MP 0.8.1 | [`a670fd8471`](https://github.com/EliasVilld/coopmw/commit/a670fd8471d76057e0ab97d8312d5db51a2d95b4) |
| The server kept some of its files open for nothing. | TES3MP 0.8.1 | [`3d914980ea`](https://github.com/EliasVilld/coopmw/commit/3d914980eab0ee4478c0c3c436264ecb1563fc6f) |
| Kicked players lingered on the server like ghosts. | TES3MP 0.8.1 | [`7d191b1620`](https://github.com/EliasVilld/coopmw/commit/7d191b162020807d2704101c13dfe3a9dd882122) |
| A server script creating an item had to spell out its count and charge, or it failed. | TES3MP 0.8.1 | [`92cb1d8796`](https://github.com/EliasVilld/coopmw/commit/92cb1d87967a11092f318ded341d0cc7fd120cc8) |
| A server rule with a number kept its first value in the server list. | TES3MP 0.8.1 | [`ddd2f161cc`](https://github.com/EliasVilld/coopmw/commit/ddd2f161cca856c211397dad0217562714b5bb69) |
| Private messages were written in the server log. | TES3MP 0.8.1 | [`03b9bb1937`](https://github.com/EliasVilld/coopmw/commit/03b9bb193706d87a49b1143c217d7d272d746756) |

### Lua mods

| Bug fixed | Where the bug came from | Commit |
|---|---|---|
| Race and birthsign abilities removed by a mod came back with the next connection. | TES3MP 0.8.1 | [`d1449d821d`](https://github.com/EliasVilld/coopmw/commit/d1449d821d6212c67004c83a4d1a3eba3fe49491) |
| Mods that asked whether NPCs could think were always told no. | MWNet | [`b4b1351045`](https://github.com/EliasVilld/coopmw/commit/b4b13510457ea4401766aa4b8f3da29b97b1a667) |

## Improvements

### New: fights

| Improvement | Commit |
|---|---|
| The victim's game now works out each hit, so armour counts once and Lua combat mods have their say. | [`12d86864fb`](https://github.com/EliasVilld/coopmw/commit/12d86864fb4c354624f91c5e7ae248019b4d63f3), [`06ece07ac6`](https://github.com/EliasVilld/coopmw/commit/06ece07ac6aac7b01dfdbfecb9d77ee0d208d7e6) |
| Hits and spells reach the others sooner. | [`06ece07ac6`](https://github.com/EliasVilld/coopmw/commit/06ece07ac6aac7b01dfdbfecb9d77ee0d208d7e6), [`c8dec02285`](https://github.com/EliasVilld/coopmw/commit/c8dec022854b3a6695a97a94b3b119dd7f882b71) |
| The host can turn off fighting between players, or only between allies. | [`79b14254a9`](https://github.com/EliasVilld/coopmw/commit/79b14254a9c9dd04e57cbbd81fb2a95dbed7cbe2), [`433ccc4288`](https://github.com/EliasVilld/coopmw/commit/433ccc42882604b6eab6c79d9b6cd998ebe3cd7f) |
| New option: see the health of the enemies your friends hit (`shareEnemyHealth`, off by default). | [`3a578441cd`](https://github.com/EliasVilld/coopmw/commit/3a578441cd86d2a40ae6136e1f50535083224f47) |

### New: quests and dialogue

| Improvement | Commit |
|---|---|
| What an NPC thinks of you is now kept, for each player or for the group. | [`29e9e74f9c`](https://github.com/EliasVilld/coopmw/commit/29e9e74f9c1a368e6b50b1a6927a34b7d75b217f) |

### New: the shared world

| Improvement | Commit |
|---|---|
| New option: rest together. Time passes once everyone rests or waits, and the shortest rest wins (`restTogether`, off by default). | [`9d21cde81b`](https://github.com/EliasVilld/coopmw/commit/9d21cde81b37ee486a0a3afac207301bfb176f15), [`f42503cd0f`](https://github.com/EliasVilld/coopmw/commit/f42503cd0f95f1ff4eabbfb73627ed17d720d389), [`632a14559d`](https://github.com/EliasVilld/coopmw/commit/632a14559df5181463a757f6e324e957403bb699), [`c09716d9d9`](https://github.com/EliasVilld/coopmw/commit/c09716d9d9d05f98b8ecd83d5821878064cb2b85), [`8e5cafe367`](https://github.com/EliasVilld/coopmw/commit/8e5cafe3677df4583aecce0ec13b1bd4439f3dd5) |

### New: joining and accounts

| Improvement | Commit |
|---|---|
| Our own network protocol, with a clear message when versions don't match. It no longer talks to TES3MP 0.8.1. | [`a37728be3c`](https://github.com/EliasVilld/coopmw/commit/a37728be3cb6c1975155262b4afeb2cdf3bd7fbc) |
| You sign in before the world loads, and your password itself is never sent. | [`d97a1dafb0`](https://github.com/EliasVilld/coopmw/commit/d97a1dafb05c8c675defab79ada621326be6468a), [`29ba923fd5`](https://github.com/EliasVilld/coopmw/commit/29ba923fd5640740e2de7a88af92ac3cc4190940), [`829f9211f8`](https://github.com/EliasVilld/coopmw/commit/829f9211f82fdb757ec5944288e5ee5478c5c72c) |
| Your character can have a different name from your account. | [`7cb519e434`](https://github.com/EliasVilld/coopmw/commit/7cb519e434965dc863d57699966bde70fb4127da), [`ad3eda73bc`](https://github.com/EliasVilld/coopmw/commit/ad3eda73bc935ddf6f02c733ce9f8f58b1f12ff5) |
| My characters and Continue: pick up where you left off. | [`9811f787d5`](https://github.com/EliasVilld/coopmw/commit/9811f787d59a2424ec2870865ff7a8bb75b6f818), [`c9ab342696`](https://github.com/EliasVilld/coopmw/commit/c9ab342696bf0c3515d6cd2f105be522c7527110) |
| If you are missing a required mod, you are told which one and where to find it. | [`7cb519e434`](https://github.com/EliasVilld/coopmw/commit/7cb519e434965dc863d57699966bde70fb4127da), [`d57de85909`](https://github.com/EliasVilld/coopmw/commit/d57de85909fafcfcf5c09120ce2b66376ca37848) |
| If your Morrowind is in another language than the server's, or your files differ, you are told so. | [`c7081fc0bf`](https://github.com/EliasVilld/coopmw/commit/c7081fc0bf853a38e6550868ca1764a18b34528e) |
| Passwords of protected servers can be remembered, if you tick the box. | [`15cac1fbb5`](https://github.com/EliasVilld/coopmw/commit/15cac1fbb549ea9e5e8740f25e45d7980b08bf49), [`433ccc4288`](https://github.com/EliasVilld/coopmw/commit/433ccc42882604b6eab6c79d9b6cd998ebe3cd7f), [`96ec4ce90f`](https://github.com/EliasVilld/coopmw/commit/96ec4ce90fa87a637e8d462bd431ef9376e9fed2) |
| You can erase the passwords and characters remembered on your computer. | [`564bb0a1d4`](https://github.com/EliasVilld/coopmw/commit/564bb0a1d47b520f7e233ea26ebb1a76b8e4ff45) |

### New: menus and languages

| Improvement | Commit |
|---|---|
| A new server browser in the game: favourites, details, direct connect, and the reason when you can't join. | [`a37728be3c`](https://github.com/EliasVilld/coopmw/commit/a37728be3cb6c1975155262b4afeb2cdf3bd7fbc), [`4bd4f96b7a`](https://github.com/EliasVilld/coopmw/commit/4bd4f96b7a62884ce7ef2765854ec62eb123b02a), [`2d86485f27`](https://github.com/EliasVilld/coopmw/commit/2d86485f27a249766920815ec4ecd827f4d75168), [`d97a1dafb0`](https://github.com/EliasVilld/coopmw/commit/d97a1dafb05c8c675defab79ada621326be6468a), [`388a1fe2b5`](https://github.com/EliasVilld/coopmw/commit/388a1fe2b56881ad30ed2f2f2b73693a1aef84f6), [`d7824dd580`](https://github.com/EliasVilld/coopmw/commit/d7824dd580c711c1771bf9a974ede4a17ecfa5eb) |
| The browser shows your characters on each server, its mods and the language of its Morrowind. | [`e343561a64`](https://github.com/EliasVilld/coopmw/commit/e343561a6447498aa11b497b997b80856b2af235), [`ad3eda73bc`](https://github.com/EliasVilld/coopmw/commit/ad3eda73bc935ddf6f02c733ce9f8f58b1f12ff5), [`3a18158c1e`](https://github.com/EliasVilld/coopmw/commit/3a18158c1e3d3bfa580dc5da8aefdaaa2297f192) |
| Main and pause menus with text buttons, which work with the keyboard too. | [`7cb519e434`](https://github.com/EliasVilld/coopmw/commit/7cb519e434965dc863d57699966bde70fb4127da), [`9811f787d5`](https://github.com/EliasVilld/coopmw/commit/9811f787d59a2424ec2870865ff7a8bb75b6f818), [`e8edc3703e`](https://github.com/EliasVilld/coopmw/commit/e8edc3703eb2c6c9c665df35191c7aacc0eb7d2e), [`11f1ce729e`](https://github.com/EliasVilld/coopmw/commit/11f1ce729e72af2d029553e33b929cf33708a605), [`ef81dd2603`](https://github.com/EliasVilld/coopmw/commit/ef81dd26036905b453f18bc83c7bd20c7ea0f99c) |
| Options that affect everyone are set by the server and greyed out. You get your own back when you leave. | [`72b94ad4d2`](https://github.com/EliasVilld/coopmw/commit/72b94ad4d24fe411b7d6377a8e03fbae0ba8edf3), [`c2bf897611`](https://github.com/EliasVilld/coopmw/commit/c2bf897611f9c42f1e2fb1b4c13fd93ea70a9b19), [`eea779934c`](https://github.com/EliasVilld/coopmw/commit/eea779934cb6979d3209ff4add456a4e423e297d) |
| Our menus speak English and French. | [`e343561a64`](https://github.com/EliasVilld/coopmw/commit/e343561a6447498aa11b497b997b80856b2af235), [`697df44b47`](https://github.com/EliasVilld/coopmw/commit/697df44b47f3157ecf0eb4c79d15b96d43ef314f), [`79f945a59f`](https://github.com/EliasVilld/coopmw/commit/79f945a59fa11d0b28914b2d930fe3d0f8fdbb8c) |
| They also speak German, Spanish, Italian, Polish, Russian and Swedish. Native speakers, we need your eyes! | [`b04b2749fb`](https://github.com/EliasVilld/coopmw/commit/b04b2749fb067bf986278cf46518704edb022b21), [`18d5694380`](https://github.com/EliasVilld/coopmw/commit/18d5694380daabc4d18420b30ee156f6e2eed836), [`90397dee7a`](https://github.com/EliasVilld/coopmw/commit/90397dee7a9fa03db56d13b5a7313daa5f58e602), [`0b7b4101b8`](https://github.com/EliasVilld/coopmw/commit/0b7b4101b84db0ac754445d30ca9ccc227b04a34), [`9a7f49caf3`](https://github.com/EliasVilld/coopmw/commit/9a7f49caf3b20606660e895eae9088acb7fc80dc), [`cae88ecfe1`](https://github.com/EliasVilld/coopmw/commit/cae88ecfe17f19cf57e18028accf3868d83b09a3) |
| Missing translations, plurals, and room for longer words. | [`2f95addbc9`](https://github.com/EliasVilld/coopmw/commit/2f95addbc935ea34454f730d11621bed8ba4b55f), [`0b75b7f497`](https://github.com/EliasVilld/coopmw/commit/0b75b7f49770edc41b4fc9928fa23f74089f1f6e), [`bd95a345cf`](https://github.com/EliasVilld/coopmw/commit/bd95a345cf111d5118843c47b9ddd6bcf2493bc4), [`38386e6115`](https://github.com/EliasVilld/coopmw/commit/38386e6115406d766321a14704c65e2961501acd), [`62f2fd045b`](https://github.com/EliasVilld/coopmw/commit/62f2fd045b53ef28691076c17ac37293b070a6aa), [`9552f5ec34`](https://github.com/EliasVilld/coopmw/commit/9552f5ec34748c34672ac83ebde6bb92a7b0216a), [`b3a426f2bf`](https://github.com/EliasVilld/coopmw/commit/b3a426f2bf28b5024ff04f6c9792e493a46f1bdc), [`073da85285`](https://github.com/EliasVilld/coopmw/commit/073da85285c7f98e5b5fdd32968a2a0753918b5e), [`ae07bbf00c`](https://github.com/EliasVilld/coopmw/commit/ae07bbf00c9c9e572ea0ae28225dd18709d4bd3e) |

### New: hosting

| Improvement | Commit |
|---|---|
| The server is built from this repository, and its scripts come with it. | [`7ee1003158`](https://github.com/EliasVilld/coopmw/commit/7ee10031580e01a95d4d267d2cb94a1dc8df9b09), [`a37728be3c`](https://github.com/EliasVilld/coopmw/commit/a37728be3cb6c1975155262b4afeb2cdf3bd7fbc) |
| Limit how many accounts can be made from one address. | [`e343561a64`](https://github.com/EliasVilld/coopmw/commit/e343561a6447498aa11b497b997b80856b2af235) |
| Files are replaced in one go when saving at the stop, so an interruption can't leave half a file. | [`336146483b`](https://github.com/EliasVilld/coopmw/commit/336146483b9ecf073089f835e8361b580a4a4779) |
| `/shutdown` and `/restart`, with a warning for the players. | [`3c14c6e2fd`](https://github.com/EliasVilld/coopmw/commit/3c14c6e2fd325dd3699fa4c73c65911bff7c86d1), [`aabb1fc994`](https://github.com/EliasVilld/coopmw/commit/aabb1fc994a937d1b9eb06804f700fd981008e78) |
| A command line tool, `tes3mp-host-cli`, to run the server from the same computer. | [`e9d4b09c08`](https://github.com/EliasVilld/coopmw/commit/e9d4b09c0847eca5cade26f3e731ceed3b60241d), [`fa1ec84375`](https://github.com/EliasVilld/coopmw/commit/fa1ec84375331e4ad5da31f60fed036be334e82d), [`429da8cb63`](https://github.com/EliasVilld/coopmw/commit/429da8cb63857ac29e95bdd250c482dd8abd9199), [`ee314dd3d4`](https://github.com/EliasVilld/coopmw/commit/ee314dd3d4c2884f38def44cade508e069797325) |
| With it: kick, ban, send messages, set ranks, reset a lost password. | [`32b80a4e05`](https://github.com/EliasVilld/coopmw/commit/32b80a4e05b2d263990bd9cb2fa8839bd1b50dc2), [`156dce4035`](https://github.com/EliasVilld/coopmw/commit/156dce4035908fdb0ce794df9ce6d9f55d8da59c) |
| With it: change the server's settings. | [`140c30fa09`](https://github.com/EliasVilld/coopmw/commit/140c30fa096c1e42551324afa49fa18ee3f1df6b), [`55ea6f3a38`](https://github.com/EliasVilld/coopmw/commit/55ea6f3a386b73d972938f20052711cb7a0f7f7a) |
| With it: back up the world, bring it back, read and clear the logs. | [`24a35d8f50`](https://github.com/EliasVilld/coopmw/commit/24a35d8f50fe36ff7aa7eaf2ef1db1755c80801b), [`84045bb321`](https://github.com/EliasVilld/coopmw/commit/84045bb321d8ff226efca71457eaab4a2de11380) |

### New: Lua mods

| Improvement | Commit |
|---|---|
| What Lua mods change in the world is sent to the others. | [`72b94ad4d2`](https://github.com/EliasVilld/coopmw/commit/72b94ad4d24fe411b7d6377a8e03fbae0ba8edf3), [`b4b1351045`](https://github.com/EliasVilld/coopmw/commit/b4b13510457ea4401766aa4b8f3da29b97b1a667), [`49920d3140`](https://github.com/EliasVilld/coopmw/commit/49920d3140a63920eec4806fe24619a388bbf1c5), [`ddff4ccf88`](https://github.com/EliasVilld/coopmw/commit/ddff4ccf88512d3cece76a8e8877baebc537b2a5) |
| Mods remember their state between sessions. | [`79926ac649`](https://github.com/EliasVilld/coopmw/commit/79926ac64975427f877cab627c869c4ff2b882fd), [`ddff4ccf88`](https://github.com/EliasVilld/coopmw/commit/ddff4ccf88512d3cece76a8e8877baebc537b2a5) |
| `openmw.coop`, so that mods can talk to the server and to each other. | [`72b94ad4d2`](https://github.com/EliasVilld/coopmw/commit/72b94ad4d24fe411b7d6377a8e03fbae0ba8edf3), [`29e9e74f9c`](https://github.com/EliasVilld/coopmw/commit/29e9e74f9c1a368e6b50b1a6927a34b7d75b217f) |
| The host decides whether players may bring their own Lua mods, and what mods may change. | [`79b14254a9`](https://github.com/EliasVilld/coopmw/commit/79b14254a9c9dd04e57cbbd81fb2a95dbed7cbe2), [`7cb519e434`](https://github.com/EliasVilld/coopmw/commit/7cb519e434965dc863d57699966bde70fb4127da), [`9811f787d5`](https://github.com/EliasVilld/coopmw/commit/9811f787d59a2424ec2870865ff7a8bb75b6f818) |
| A spell selected by a mod reaches the server. | [`ad3eda73bc`](https://github.com/EliasVilld/coopmw/commit/ad3eda73bc935ddf6f02c733ce9f8f58b1f12ff5) |

### New: the project

| Improvement | Commit |
|---|---|
| It builds on Windows and on Linux. | [`6ecdc01c3a`](https://github.com/EliasVilld/coopmw/commit/6ecdc01c3a731c4cecf5ff30ccb6d95b3344795a), [`68bb03187b`](https://github.com/EliasVilld/coopmw/commit/68bb03187bab1a2eebb3ee33aec94f2364ef7067) |
| A name, an icon and a launcher of our own. | [`3840e8ab69`](https://github.com/EliasVilld/coopmw/commit/3840e8ab69dc3f0fc0316b58a75239b3aba61f06), [`a962d9a1ba`](https://github.com/EliasVilld/coopmw/commit/a962d9a1bab60d6008b3ee0b7e321a76f696738f), [`52d383e7a3`](https://github.com/EliasVilld/coopmw/commit/52d383e7a333d18b528d6ebd47cbc69b7e585fa9), [`076e34604f`](https://github.com/EliasVilld/coopmw/commit/076e34604f14f1d43c949addc8a74d7d1d7a90e9), [`87d13b72cb`](https://github.com/EliasVilld/coopmw/commit/87d13b72cbbf77cc4da85e159f27abdce652f50f), [`db0f338536`](https://github.com/EliasVilld/coopmw/commit/db0f33853667696e44367dd1bc46dbbb0a248ebb), [`e19f3b21f7`](https://github.com/EliasVilld/coopmw/commit/e19f3b21f72bf4ab360f92807aff288fae568e52), [`9cf2cbee13`](https://github.com/EliasVilld/coopmw/commit/9cf2cbee13f2bb35ef5ca0f02684f383ab885d57), [`1891c6ee87`](https://github.com/EliasVilld/coopmw/commit/1891c6ee874a426d50b760b666f7aa564e051db5) |
| Crash messages no longer send our players to other projects, and crash files carry our name. | [`b03162e10a`](https://github.com/EliasVilld/coopmw/commit/b03162e10a19d394d5a6988a0233002b63648fd9), [`734d2bc27f`](https://github.com/EliasVilld/coopmw/commit/734d2bc27fb2863ebf7914d13c0416e7efde979e) |
| README, guides and cleanup. | [`8a29633743`](https://github.com/EliasVilld/coopmw/commit/8a29633743ff5340768d68a5250f49699a1f9a00), [`b5b5717f25`](https://github.com/EliasVilld/coopmw/commit/b5b5717f25f5232cb0140ba123be2447c7e1d16f), [`8a82de9f12`](https://github.com/EliasVilld/coopmw/commit/8a82de9f12ecebfc3161f901c45faa9510ca20ad), [`e96e99755c`](https://github.com/EliasVilld/coopmw/commit/e96e99755cce00284ca24fcf7f582a690d4cf1d8), [`469c5d5d42`](https://github.com/EliasVilld/coopmw/commit/469c5d5d420a9cd43a40c4f597297600636dd796), [`d83928708e`](https://github.com/EliasVilld/coopmw/commit/d83928708ee205bb5edc54ff7c251778f242d4fb), [`ca8fbbf36f`](https://github.com/EliasVilld/coopmw/commit/ca8fbbf36fbfb45ab9c13b92bd5ea304e92f5fb1), [`fe0272b6b0`](https://github.com/EliasVilld/coopmw/commit/fe0272b6b021f65aded15d85ae8e13f1dbae893b), [`0ab9710d64`](https://github.com/EliasVilld/coopmw/commit/0ab9710d648790b028aa0444eca34e94527f3953), [`97659db249`](https://github.com/EliasVilld/coopmw/commit/97659db249655ebc3803dbc22ba13c03ac3c69d0), [`7119658be3`](https://github.com/EliasVilld/coopmw/commit/7119658be391d6a4ce89825e5247341696aa9a92), [`1510628884`](https://github.com/EliasVilld/coopmw/commit/15106288841479cde7b1b05f8d3452849b415daa), [`cc815cd331`](https://github.com/EliasVilld/coopmw/commit/cc815cd3311bcc4620c8009b0097dbdef73bf422), [`0ba6d672c2`](https://github.com/EliasVilld/coopmw/commit/0ba6d672c2d6eebb5aac3d5d38d00c8e4d4b4a0d), [`cf019e27a4`](https://github.com/EliasVilld/coopmw/commit/cf019e27a433c5e9fac70e3d23e718d4c5adf221) |

---

CoopMW stands on the work of the [OpenMW](https://gitlab.com/OpenMW/openmw) and
[TES3MP](https://github.com/TES3MP/TES3MP) teams, and of Gabriel Max, who carried TES3MP over to OpenMW 0.52.
