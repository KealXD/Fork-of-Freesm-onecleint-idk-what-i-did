# Party server

The small service behind the lobby's **party, friends, "join friend" and world sharing** features.
It has no dependencies besides Node.js ≥ 18 and keeps almost everything in memory.

What it does:

- **Friends** – send/accept requests by username, see who is online and what they play.
- **Parties** – create a party, invite friends (or share a 6-letter code), party chat, a party leader.
- **Launch together** – when the leader presses *Play* with "bring my party along", everyone in the party
  is asked to launch a matching instance and join the same server.
- **Join friends** – a friend's card shows *Join* when they are on a server (and share it) and
  *Join world* when they opened their singleplayer world to LAN.
- **World sharing without port forwarding** – "Open to LAN" worlds are tunnelled through the
  server's TCP relay, so party members and friends can join from anywhere.

## How accounts are verified

The server never sees passwords or access tokens. It reuses the standard Minecraft "server join"
handshake against the account's own login service:

1. the launcher asks the party server for a random `serverId`,
2. the launcher calls `…/session/minecraft/join` on **Ely.by** (or Microsoft / your authlib-injector server)
   with its own token and that `serverId` — exactly like the game does when joining an online-mode server,
3. the party server asks the same service `…/hasJoined?username=…&serverId=…` who that was.

Only if Ely.by (or Mojang) confirms it, the player gets a party session. Players are identified as
`<provider>:<uuid>`, so an Ely.by "Steve" and a Microsoft "Steve" are different people.

Offline accounts can't be verified. They are **refused by default**; `PARTY_ALLOW_OFFLINE=true`
lets them in (marked as unverified) — only do that for a private LAN setup.

## Running it

```bash
cd party-server
node src/index.js            # API on :8787, world relay on :8788
npm test                     # unit + integration tests (node --test)
```

With Docker:

```bash
cd party-server
docker compose up -d
```

Then, in the launcher: **Settings → Lobby & Party → Party & friends → Party server address**, e.g.
`https://party.example.com` (press *Test*). Everyone you want to play with must use the same party server.

If you build the launcher yourself you can bake the address in so nobody has to type it:

```bash
cmake -B build -DLauncher_PARTY_SERVER_URL=https://party.example.com ...
```

## Configuration

| Variable | Default | Meaning |
| --- | --- | --- |
| `PARTY_PORT` (or `PORT`) | `8787` | HTTP API + event stream |
| `PARTY_HOST` | `0.0.0.0` | Interface to listen on |
| `PARTY_RELAY_PORT` | `8788` | TCP port of the world relay |
| `PARTY_RELAY_ENABLED` | `true` | Turn world sharing off entirely |
| `PARTY_PUBLIC_RELAY_HOST` | *(API host)* | Host name launchers use for the relay, if it differs from the API's |
| `PARTY_PUBLIC_RELAY_PORT` | `PARTY_RELAY_PORT` | Port launchers use for the relay (e.g. behind a TCP proxy) |
| `PARTY_ENABLED_PROVIDERS` | `elyby,msa` | Which account types are accepted, e.g. `elyby` for an Ely.by-only server |
| `PARTY_PROVIDERS_JSON` | – | Extra authlib-injector servers: `{"myauth":{"name":"My Auth","authlibInjector":"https://auth.example.com/api/yggdrasil"}}` |
| `PARTY_ALLOW_OFFLINE` | `false` | Accept unverified offline accounts |
| `PARTY_MAX_SIZE` | `8` | Players per party |
| `PARTY_MAX_TUNNELS_PER_HOST` | `16` | Simultaneous connections into one shared world |
| `PARTY_SERVER_NAME` | `Freesm Party Server` | Shown in the launcher |
| `PARTY_DATA_DIR` | `./data` | Where friends lists are stored (`party-data.json`) |
| `PARTY_TRUST_PROXY` | `false` | Use `X-Forwarded-For` for rate limiting (behind a reverse proxy) |

## Deploying

Any small VPS works. You need:

1. **HTTPS for the API** (port 8787) — any reverse proxy. The event stream is a long-lived
   `text/event-stream` response, so response buffering must be off. nginx:

   ```nginx
   location / {
       proxy_pass http://127.0.0.1:8787;
       proxy_http_version 1.1;
       proxy_set_header Connection "";
       proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
       proxy_buffering off;
       proxy_read_timeout 1h;
   }
   ```

   Caddy needs nothing special: `party.example.com { reverse_proxy 127.0.0.1:8787 }`.

2. **The relay port (8788) open to the internet as plain TCP.** It is not HTTP; don't put it behind
   the HTTP proxy. Platforms without raw TCP (e.g. most "web service" PaaS tiers) can run everything
   except world sharing — set `PARTY_RELAY_ENABLED=false` there.

Relay traffic counts against your server's bandwidth: a Minecraft player uses roughly
20–200 KB/s while playing.

## Notes on sharing worlds

- Use **Open to LAN** in game. The launcher sees the LAN port in the game log and shares it
  (Settings → Lobby & Party lets you choose *friends and party*, *party only* or *nobody*).
- Joining players connect through the relay to the host's computer; Minecraft's own encryption and
  login checks still run end to end. The host's game verifies joiners against the host's account
  service, so **everyone needs accounts from the same service** (e.g. all Ely.by) and a matching
  Minecraft version / modpack.
- **Direct connections (lower ping).** The relay adds a detour: every packet goes guest → party
  server → host, so the ping players see is roughly *guest↔server + server↔host*. Launchers try a
  direct route first and fall back to the relay within a couple of seconds:
  - guests behind the **same public address** as the host (same house / LAN) are given the host's
    LAN address and connect straight to it;
  - if the host turns on *Settings → Lobby & Party → "Let friends connect straight to my LAN world
    (UPnP)"*, the launcher asks the router to open the world port and guests elsewhere connect to
    the host's public address. Only players allowed to join that world are told the address.
  This needs `PARTY_TRUST_PROXY=true` when the server runs behind a reverse proxy, so it sees real
  client addresses. Older servers simply keep using the relay.

## API (v1)

All endpoints are JSON. Authenticated requests send `Authorization: Bearer <token>`.

| Endpoint | Purpose |
| --- | --- |
| `GET /api/v1/info` | Server name, accepted providers, relay info |
| `POST /api/v1/auth/challenge` | → `{challengeId, serverId}` |
| `POST /api/v1/auth/verify` | `{challengeId, provider, username}` → `{token, me}` |
| `POST /api/v1/auth/offline` | `{username}` (only when allowed) |
| `GET /api/v1/events` | Server-sent events: `snapshot`, `friends`, `party`, `invites`, `chat`, `notice`, `party_launch`, `world_connect` |
| `POST /api/v1/presence` | `{state, instance, server, shareServer}` |
| `POST /api/v1/friends/{request,accept,decline,remove}` | `{name}` or `{id}` |
| `POST /api/v1/party/{create,invite,accept,decline,join,leave,kick,promote,settings,ready,chat,launch}` | party management |
| `POST /api/v1/world/{host,stop,connect}` | world sharing; `connect` returns a relay ticket and any direct routes |
| `POST /api/v1/world/direct` | the guest reached the host directly: drop the unused relay ticket |

Relay protocol: connect to the relay port, send `MCPARTY1 <connId> <token>\n`, wait for `OK\n`, then it's a
transparent byte pipe to the other side.
