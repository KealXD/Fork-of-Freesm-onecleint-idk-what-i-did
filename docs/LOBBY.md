# Lobby & Party

This fork replaces the launcher's start screen with a **lobby** that looks and feels like a modern
in-game main menu — before the game is even running — and adds **parties, friends, "join friend" and
world sharing** that work with Ely.by accounts.

<div align="center">
  <img src="assets/screenshots/lobby/lobby.webp" alt="The lobby" width="900" />
</div>

## The lobby

- **Your character in 3D**, rendered from your account's skin (drag to turn it). Ely.by skins are loaded
  automatically; accounts without a skin get a default character in your accent colour.
- **Play** opens an instance picker ("What do you want to play?") with search, groups and sorting.
  You can also pick a server to join right away, and — if you lead a party — bring your party along.
  Prefer the old behaviour? *Settings → Lobby & Party → Play button* → "Launch the selected instance right away".
- **Selected instance** card with version, loader, last played and play time; *Change*, *Edit* and *Folder*.
- **▾ next to Play**: launch offline / demo / with a profiler, kill a running instance, create an instance.
- **Quick Play**: your favourite servers (★) and the servers you joined recently. Click to play, right-click
  to add to favourites or forget.
- **Account switcher** (top right), **news headline**, launcher settings and lobby customisation buttons.
- **Browse** (top bar) searches Modrinth without leaving the lobby. *Modpacks* install as a new instance in
  one click. *Mods*, *Resource packs* and *Shaders* only show what works with the selected instance (its
  Minecraft version and loader) and *Add* puts them straight into it, together with any libraries a mod needs
  (like Fabric API). Things the instance already has are recognised and not downloaded again.
  *More sources…* opens the classic window with CurseForge, FTB, ATLauncher and Technic.
- **Library** (top left) switches to the classic instance grid with every Prism tool; the **Lobby** button
  in its toolbar (or <kbd>Ctrl</kbd>+<kbd>L</kbd>) brings you back.

<div align="center">
  <img src="assets/screenshots/lobby/picker.webp" alt="Instance picker" width="440" />
  <img src="assets/screenshots/lobby/partylaunch.webp" alt="A party member is asked to follow the leader" width="440" />
</div>

### The side menu

Everything the launcher can do, without leaving the lobby:

| Section | What's in it |
| --- | --- |
| Instance | Kill, Edit, Rename, Change icon, Change group, Folder, Export (zip / Modrinth / CurseForge), Copy, Create shortcut, Delete, Undo delete |
| Content | Version & loaders, Mods, Resource packs, Shader packs, Data packs, Worlds, Servers, Screenshots, Notes, Game log, Instance settings |
| Library | Add instance, Import instance, Browse modpacks, Library (classic view) |
| Launcher | Settings, Accounts, Theme, Cat, Check for updates, Launcher log, Clear metadata cache, Customize lobby |
| Folders | Launcher root, Instances, Central mods, Skins, Java, Icon themes, Widget themes, Cat packs, Icons, Logs |
| Help & community | Wiki, Report a bug, Discord, Telegram, Reddit, News, About |

Collapse it to icons with ☰, move it to the other side or hide sections in the settings.

## Customising

*Settings → Lobby & Party* (or the brush button in the lobby). Every change previews live; *Cancel* puts
everything back.

- **Theme presets**: Midnight, Ely green, Nether, Ocean, Glass, Daylight, Minimal — plus **Import / Export**
  of your own theme as a small JSON file to share with friends.
- **Colours**: any accent colour, dark or light scheme, gradient / filled / outline Play button.
- **Background**: a blocky landscape tinted with your accent, one of the painted sceneries (Sunset hills, Starry night,
  Cherry grove, Nether, The End), any image (fill, fit, stretch, tile, centre),
  the latest screenshot of the selected instance, the current cat pack, or a solid colour — with adjustable
  darkening and blur.
- **Panels & text**: panel opacity (glass look), corner roundness, text size, font.
- **Layout**: side menu left/right/compact/hidden and which sections it shows; party panel left/right/hidden;
  show or hide the 3D model (and its idle animation), greeting, instance details, Quick Play, news.
- **Play button**: your own text, and whether it asks which instance to launch.
- **Advanced**: load your own Qt stylesheet on top (`#lobbyRoot`, `#lobbySidebar`, `#lobbyPartyPanel`,
  `#lobbyLaunchButton`, cards have `lobbyCard="true"`).
- Prefer the old start screen? Untick *Open the launcher in the lobby*.

<div align="center">
  <img src="assets/screenshots/lobby/light.webp" alt="Light scheme, menu on the right, party on the left" width="440" />
  <img src="assets/screenshots/lobby/glass.webp" alt="Blurred wallpaper with glass panels" width="440" />
  <img src="assets/screenshots/lobby/settings.webp" alt="Lobby settings" width="440" />
</div>

## Party & friends

These features talk to a small **party server** — included in [`party-server/`](../party-server/README.md).
Official BRTHRHD builds already point at the BRTHRHD party server, so there is nothing to set up. To use your own,
deploy `party-server/` to Cloudflare Workers (the free plan is enough, see its README) and put the address into
*Settings → Lobby & Party → Party & friends*. If you build the launcher yourself, `-DLauncher_PARTY_SERVER_URL=https://…`
makes it the default.

Your identity is checked with Ely.by or Microsoft itself (the same "join server" handshake the game uses), so the
party server never sees your password or tokens, and nobody can pretend to be you.

The party works like OneClient's:

- **Your party on stage**: in the lobby you stand in front and everyone in your party stands around you, with
  name tags (the leader wears a crown). People who join walk in and wave; people who leave walk off. Heads follow
  your mouse. Click someone to make them hop and wave, right-click them to make them go limp and fall over (they
  get back up after a moment), or drag them to pick them up: they kick and swing, and when you let go (or throw
  them) they land and walk back to their spot. Drag the empty stage to turn the camera.
  Turn it off with *Show my party standing next to me*.

- **Friends**: add by username, accept requests (also right from the pop-up), see who's online and what
  they're doing (in the launcher, in the menus, singleplayer, on a server, hosting a world).
- **Parties**: up to 8 players. Invite friends from *Invite players*; invites expire after 10 minutes. The leader
  can kick, hand over leadership and make invites leader-only; if the leader leaves, the longest-standing member
  takes over. Everyone sees joins, leaves and status changes live, and there is a party chat.
- **Launch together**: when the leader presses Play with *Bring my party along*, every member gets
  "Steve is launching *Pack (1.21.1 Fabric)* on *play.example.net*" and can join with their matching
  instance in one click (or automatically — see *When my party leader starts a game*).
- **Join a friend**: friends who are on a server show a **Join** button that launches your matching
  instance straight into that server (they can hide their server from friends; party members always see it).
- **Share your world without port forwarding**: use *Open to LAN* in game and party members (and, if you allow it,
  friends) see **Join world**. They connect directly when they can (same network, or UPnP) and through the party
  server's relay otherwise. Everyone needs the same Minecraft version/mods — and accounts from the same
  service (e.g. all Ely.by), because your game checks who joins.

## Cosmetics & Extras

The **Cosmetics** tab picks what you wear in game: a cape, a hat (top hat, crown, halo, witch and wizard
hats, beanie, cowboy hat, viking helmet, flower crown, propeller cap, cat or bunny ears, horns, party hat,
headphones, cyber optics), a back item (angel, phoenix, raven, pixel, demon, dragon, fairy, butterfly or mech
wings, a backpack, the Sandevistan) and cyberware for the arms (Mantis Blades, Cyberarms) and legs (Reinforced Tendons, Cyberlegs), plus a Jaw Plate for the head.
Two full suits, **Trauma Team** and **MaxTac**, cover the head, chest and back, arms and legs. All the art is original to BRTHRHD.

The tab is laid out like the cyberware screen in Cyberpunk 2077: your own character (your skin) stands in the
middle and the seven places something can go (head, neural, arms, legs, back, afterimages, cape) sit around it, each wired
to its part of the body. Afterimages is only there while you wear the Sandevistan, which leaves them. Clicking a place turns the camera to it and opens what fits there; pointing at an item
tries it on, clicking it equips it. Drag the character to turn it, scroll over it to zoom, right-click or Escape
goes back, and the arrow keys, Tab and Enter work too. Statuses (your sign-in, the selected instance, the last
game) are the lights at the bottom right; point at one for the details. Everything on it is drawn by
`launcher/ui/lobby/CyberwareView.cpp`, with the character from `FigureRenderer.cpp`.

- When a **Fabric or Quilt instance on Minecraft 1.21.11 or 26.1–26.4** starts, the launcher puts the
  BRTHRHD Cosmetics mod (`brthrhd-cosmetics.jar`) in its mods folder and writes
  `config/brthrhd-cosmetics.json`. Turning off "Wear cosmetics in game" removes the mod again on the
  next launch, and renaming it to `.disabled` in the mod list keeps it off for that instance.
- Changes reach a running game within a couple of seconds, with no restart needed.
- Your picks are sent to the party server, so other players with the mod see them too. That needs a
  verified Microsoft or Ely.by sign-in, because in game players are known by their account UUID. The
  mod looks players up with `GET /v1/cosmetics?uuids=…` (public, at most 64 per request).
- The mod is client-only and needs neither Fabric API nor anything on the server.
- Wings are jointed (shoulder, forearm, hand or fingers) and flap to one steady beat, a quick downstroke
  and a slower recovery, with the outer joints trailing behind. Some cosmetics are high-definition (more
  texture pixels than the model's UV layout); others keep the game's blocky look. The models come from
  `mods/brthrhd-cosmetics/designs.py` (jointed parts, packed UVs) and `paint.py` (textures); parts can
  name a `parent` part and an `anim` (`flap`, `sway`, `spin`...), and a wearable's `res` is its texture detail.
- **Client badges**: players on the client have a small black and white badge in front of their name, over their head
  and in the player list: the star, or the V (with or without its ring of stars) for accounts with premium. *Settings →
  Extras* has the switch that shows or hides them, your own badge, and the field for the activation code. Premium names
  can also have a colour, a gradient or the rainbow, still or moving (`NameColours` in the launcher and in the mod, which
  come to the same colours letter by letter; `NameTags` puts them on). A name that the server gives a colour, as in team
  games, keeps that one. Your badge and colours are
  kept with your account on the party server (`/v1/badge`), which only gives it to others while you're in a game, with a
  verified sign-in. In game it is a letter of a font of the mod's own (`Badges`), so it behaves like the rest of the name:
  behind walls, sneaking, at any GUI scale. `badges.py` draws each size for itself. Turning off "Wear cosmetics in game"
  takes the mod, and so the badges, out too.
- **Quickhacks**: the Netrunner Implant goes in the **Neural** place, which nobody sees on you. Its key (H unless you
  change it) blacks out the screens of all players within 20 blocks in your world, for 1, 2, 3, 5, 8 or 10 seconds;
  the screen is just black for that time, with nothing on it, no fades and no sound. The implant then recharges for 15 seconds.
  "Others can quickhack you" is on until you turn it off, whether or not you wear the implant. The mod sends hacks
  through the party server (`/v1/game/ws`), signed in with a ticket the launcher keeps in `cosmetics/game-ticket`, so
  both players need the mod and a verified sign-in. A readout next to your crosshair says who went dark and when you
  can go again; with "Quickhack HUD" off, the key just does it and shows nothing. "Quickhack sound"
  is a quiet ding only you hear when yours hits. Key, seconds and the switches are on the Neural page in the launcher
  and in V Config.
- **Cyberware**: arm and leg pieces sit on that limb (`"attach": "right_arm"` and so on) and swing with it.
  Mantis Blades fold along the forearm and snap out when you swing (and in the lobby when picked up, thrown or
  spinning); Reinforced Tendons' struts pump with your stride. Parts marked `"glow"` are drawn at full brightness.
  The Sandevistan (`"afterimage": true`) leaves a trail of colour-shifting afterimages behind a moving
  character in the lobby, and now and then spins its wearer round in a blur. In game it is hidden under a
  chestplate (any chest armour), and sprinting with it on
  leaves glowing, colour-shifting afterimages behind you (seen by you in third person and by other players);
  "Leave afterimages when sprinting" under **Afterimages** on the Cosmetics tab turns that off (`"sprint_smear"` in the
  mod's config). Below it, **Style** picks Classic (a short trail) or Surge (a longer, denser, brighter trail
  whose afterimages hang and swell as they fade; `"smear_style"`), and "Only when sprinting fast (Speed II)"
  limits afterimages to fast sprints (`"smear_fast_only"`: Speed II for you, a matching speed when others
  watch you). Both are the wearer's choice: they are sent with your picks (`"smear"`, `"smear_fast"`), so other
  players see your trail as you set it; turning afterimages off only hides them on your own screen.
- **In game (V Config)**: with V Config installed, its Mods list has a **BRTHRHD Cosmetics** page (Right
  Shift, or the V button in the pause menu): the same cyberware screen as the launcher's, full screen, with
  your real in-game player model in the middle. It is a `WardrobePage` (V Config's `config` module; drawn by
  `screens/wardrobe` in its `internal` module), which the mod fills in with `CosmeticsWardrobe` and
  `FigurePreview`; an older V Config or plain OneConfig shows the same choices as a list. A change there applies at once; the mod hands
  it to the launcher in `config/brthrhd-cosmetics-ingame.json`, which saves it as your launcher settings,
  sends your picks to the server (so others see them) and updates the Cosmetics tab. Changes made in the
  launcher show on the page too. Your drawn and imported capes are there too, as "Your cape 1", "Your
  cape 2" and so on (the launcher lists them in `"custom_capes"`).
- **Draw a cape**: the "Draw a cape" tile under **Cape** opens a pixel editor for the cape's outside and inside
  (pencil, fill, colour picker, undo) with a live preview, or imports a picture. A full cape texture
  (twice as wide as tall, 64–512 px wide) is used as it is; any other picture becomes the outside. Drawn
  capes are kept in `<data>/cosmetics/capes/c_<hash>.png`; pick one to get its Edit and Delete buttons. While
  you wear one, the launcher uploads it with `PUT /v1/cosmetics/capes` (raw PNG, at most 16 KB, 2:1,
  10 per player) and everyone fetches it from `GET /v1/cosmetics/capes/<id>.png`. With an
  elytra on, the cape's outside becomes the wings: the elytra part of the texture only has the pixels vanilla's elytra
  has, and the mod (`CapeElytra`) gives older capes, whose elytra part was painted all over, the same shape.
- The lobby stage shows what you and your party members wear.
- In game the mod stays quiet in chat; it writes
  `config/brthrhd-cosmetics-status.json`. The Cosmetics tab shows it as the "Last game" light, including any
  error, so it's clear whether the mod ran and drew your cosmetics.

**Emotes** come with the launcher: Emotecraft (`mods/emotes`, unchanged from its makers) goes into every Fabric or Quilt
instance on a supported version when it starts, after V Config, whose Fabric API it uses too. Press B in game for the emote
wheel, which starts out with eight of its emotes on it. An Emotecraft you put in yourself is used instead, turning it off in the mod list keeps it off, and it is left out
(the log says why) when something it needs is missing or too old.

**Extras…** (on the Cosmetics tab) adds open-source mods to the selected instance from Modrinth, matched
to its version and loader: Emotecraft (emote wheel) and Polyfrost's GPL mods (Chatting, VanillaHUD,
EvergreenHUD, PolyNametag, PolySprint and CrashPatch, plus optional PolyWeather, PolyTime, PolyBlur,
OverflowParticles and Redaction). Their settings open from V Config in game (Right Shift). Mods you
already have are left alone. A mod's newest version can need a newer OneConfig than the V Config that comes with the
launcher (only its `fabric.mod.json` says so, not Modrinth), and the game wouldn't start with it: then its newest
version that works is added instead, or the mod is left out, and the dialog says why. Its libraries are checked the same
way (Emotecraft 3.6.0 needs Player Animation Library 1.3.0, for example): the newest release that fits every mod is
added, or a beta when no release does, and an installed library that's too old is replaced (the old jar stays as
`.disabled`). Nothing goes into the mods folder until all of it fits. The OneConfig check also runs before each
launch for every mod that uses OneConfig, whichever way it was added: one that doesn't fit is swapped (the old jar stays
as `.disabled`) or turned off, and PolyCompose is updated when a mod needs a newer one. So is Player
Animation Library, which older launchers added in a version that was too old for Emotecraft. OneClient's own cosmetics and branding are not open source and are not used.

The item pictures, descriptions and traits both screens show are made by `mods/brthrhd-cosmetics/loadout.py`
(`textures/loadout/` and `loadout.json` in the mod, bundled by the launcher too). The font is Rajdhani (SIL Open
Font License, `fonts/`).

The mod's source is in `mods/brthrhd-cosmetics` (`build.sh` repaints the textures from
`wearables.json`, builds both jars and copies them into `dist/`, which the launcher bundles).

## For developers

| Path | What |
| --- | --- |
| `launcher/ui/lobby/` | Lobby widget, side menu, 3D party stage and player model (software renderer), painted sceneries, instance picker, party panel, toasts, backgrounds, settings & presets |
| `launcher/ui/pages/global/LobbyPage.*` | *Settings → Lobby & Party* |
| `launcher/party/` | Party client (REST + WebSocket), world tunnels, game log watcher, skin cache |
| `party-server/` | Party server for Cloudflare Workers (Durable Objects) with integration tests |
| `tests/LobbyParty_test.cpp` | Log parsing across Minecraft versions, relay tunnel, JSON parsing, presets, blur |

Run the tests with `ctest -R LobbyParty` and `cd party-server && npm test`.
