# Playing CoopMW

How to join a friend's game. Want to run the server? See [HOSTING.md](HOSTING.md).

## What you need

- Your own copy of Morrowind with Tribunal and Bloodmoon.
- The same CoopMW version as the server. TES3MP 0.8.1 clients and servers don't work with it.
- Morrowind in the same language as the server's. Changing the language of the menus isn't enough. On Steam: right-click
  Morrowind > Properties > Language.
- The server's mods, if it has any.

## Install

Get the build for your system on the [Releases](https://github.com/EliasVilld/coopmw/releases) page.

- **Windows:** run `CoopMW-Setup-…exe`. You don't need to be an administrator. The setup isn't signed, so Windows may warn
  you: choose *More info*, then *Run anyway*. It finds Morrowind by itself and changes nothing in it, nor in an OpenMW you
  already have. Then start **CoopMW** from the Start menu.
- **Linux:** make `CoopMW-…-x86_64.AppImage` executable and run it. If nothing opens, run it from a terminal with
  `--appimage-extract-and-run`.
- **Built it yourself** ([BUILD_INSTRUCTIONS.md](BUILD_INSTRUCTIONS.md)): the programs still have their old names, so start
  `tes3mp`.

CoopMW keeps its settings in a folder of its own: `Documents\My Games\TES3MP-0.52` on Windows, usually
`~/.config/tes3mp-0.52` on Linux. If you already use OpenMW, your settings, keys and mod list are copied there the first
time. After that the two are separate, and your OpenMW files are never changed.

To update, install the new version over the old one, with the game closed. Your settings stay, and your character lives on
the server: you won't lose it. When the host updates, you update too.

## Join a server

1. In the main menu, open **Multiplayer**.
2. Pick a server in the **Internet** tab, or type the address your friend gave you in **Direct connect**. The usual port
   is 25565.
3. Type the server's password, if it has one. Tick **Remember the password** if you don't want to type it again.
4. Choose **Create new**, then a character name and a password. This password is yours: it protects your character, and
   is used nowhere else.
5. Next time, the same name and password, then **Resume**.

In game, `Y` opens the chat and `F2` changes or hides its window. You can pick other keys in the options, under Multiplayer.
`/help` in the chat lists the commands you can use. On a server run to test the game, `/testkit` gives your character what
it needs to test everything.

## Can't get in?

| The game says | What to do |
|---|---|
| Version mismatch | Get the same CoopMW version as the server |
| Your mods differ from this server's, your data files are not the server's, or required mods are missing | See [Your mods are not the server's](#your-mods-are-not-the-servers) |
| This server uses Morrowind in another language | Install Morrowind in that language |
| You are not on the list of the players of this server | Ask the host to let you in |
| Wrong password, for your character | Ask the host for a [new password code](HOSTING.md#lost-password) |
| No answer | Check the address and port, and that the server is running |

### Your mods are not the server's

The game shows the server's files in its order, then the Lua mods it requires, and what to do with each: enable, disable,
move, download or replace.

1. Install what you have to download or replace. If the server's host gave a link, it is in the list. The list follows what
   you install, so you can leave the window open. To replace a file the game is using, quit the game first.
2. Choose **Adjust**. The game checks the files and shows the changes.
3. Choose **Restart and join**. The game starts again with the server's list and joins.

This is for that server and that run only: your own mod list doesn't change, and the next normal start uses it again. Before
you go to another server, quit and start the game normally.

## Mods

Nothing is downloaded for you: install the server's mods yourself, as you would for OpenMW. You don't have to put them in the
right order: [Adjust](#your-mods-are-not-the-servers) does it when you join.

| Kind of mod | Do you need the server's? | Can you add your own? |
|---|---|---|
| Content files: `.esm`, `.esp`, `.omwaddon` | Yes, all of them, in the same order | No |
| Lua mods: `.omwscripts` | Only those the host requires. Best to have those that change the game | Yes, unless the host refuses it |
| Textures, models, sounds | No | Yes |

A player who lacks a required mod is told its name and where to get it. [MOD_COMPATIBILITY.md](MOD_COMPATIBILITY.md) lists
the mods we tried.

## Found a bug?

See [Found a bug?](README.md#found-a-bug) in the README: what to write, and which files to attach.
