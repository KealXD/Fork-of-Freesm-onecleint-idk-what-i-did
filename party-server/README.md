# Party server

The small service behind the lobby's **party, friends, "join friend" and world sharing** features.
It runs on **Cloudflare Workers** with Durable Objects and fits in Cloudflare's free plan: no card,
no server to look after, and it doesn't go to sleep.

Its API follows the one OneClient's party uses (`/v1/party`, `/v1/party/invites`, a WebSocket that pushes
`PartyUpdated`, `PartyInviteReceived`, … packets), extended with friends, presence, chat, "launch together"
and a world relay.

What it does:

- **Friends** – send/accept requests by username, see who is online and what they are doing.
- **Parties** – up to 8 players. Friends invite each other; invites expire after 10 minutes. The leader can
  kick, hand over leadership and make invites leader-only. If the leader leaves, the longest-standing
  member who is online takes over. Changes reach everyone live over the WebSocket.
- **Launch together** – when the leader presses *Play* with "bring my party along", everyone in the party
  is asked to launch a matching instance and join the same server.
- **Join friends** – a friend's card shows *Join* when they are on a server (and share it) and
  *Join world* when they opened their singleplayer world to LAN.
- **World sharing without port forwarding** – the launcher tries a direct connection first (same network,
  or UPnP); otherwise the game traffic goes through a WebSocket relay on the server.
- **Badges** – the mark next to the names of players who are on the client. A player has one while they are in a game
  (their game or their launcher is connected and says so), and anyone who asks about their UUID or name can see it: the
  star, or the V for accounts that have activated premium with a code (`PREMIUM_CODES`). Those can also give their name
  one colour, a gradient of two or three, or the rainbow, still or moving (`nametag` in `PUT /v1/badge`).
- **Quickhacks** – a game whose player wears the netrunner implant can black out the screens of players near them for
  a few seconds. The launcher hands each game a ticket (`POST /v1/game/ticket`) that is good for this and nothing
  else; games connect with it to `/v1/game/ws`. The server checks the implant, caps the time at 10 seconds, allows one
  every 15 seconds and passes it on. The other player's game has the last word: it checks that the hacker really is
  within 20 blocks, and players can switch being hacked off.

Housekeeping: a party with nobody online closes after 30 minutes, a member who has been offline for
2 hours leaves their party, and sessions expire after 30 days without use.

## How accounts are verified

The server never sees passwords or access tokens. It reuses the standard Minecraft "server join"
handshake against the account's own login service:

1. the launcher asks the party server for a challenge (`POST /v1/auth/challenge`),
2. the launcher calls `…/session/minecraft/join` on **Ely.by** or **Microsoft** with its own token and that
   challenge — exactly like the game does when joining an online-mode server,
3. the party server asks the same service `…/hasJoined?username=…&serverId=…` who that was.

Mojang refuses every request that comes from Cloudflare Workers (403), so step 3 can't work for **Microsoft** accounts.
Their launcher brings what Mojang has signed instead (`src/mojang.js`):

- the account's *player certificate*, the key pair the game signs chat with. Mojang signs its public half together with the
  account's UUID. The launcher signs the challenge, and this server's address, with the private half;
- the account's profile, signed by Mojang too, for the name and the skin.

The private key and the token stay with the launcher. Mojang's public keys are in `src/mojang.js`; if Mojang ever changes them,
set the variable `MOJANG_KEYS` to what <https://api.minecraftservices.com/publickeys> answers.

Only if Ely.by or Mojang confirms it does the player get a party session. Players are identified as
`<provider>:<uuid>`, so an Ely.by "Steve" and a Microsoft "Steve" are different people. Session tokens are
stored only as SHA-256 hashes.

Offline accounts can't be verified, so they are **refused by default**. `ALLOW_OFFLINE = "true"` in
`wrangler.toml` lets them in (useful for testing), but then anyone can claim any offline name.

## Deploy it (free)

You need [Node.js](https://nodejs.org) 18 or newer and a free Cloudflare account
([sign up](https://dash.cloudflare.com/sign-up), no card needed).

```bash
cd party-server
npm install
npx wrangler login      # opens the browser once
npx wrangler deploy
```

`wrangler deploy` prints the address, something like `https://brthrhd-party.<your-name>.workers.dev`.
Put it in *Settings → Lobby & Party → Party & friends → Address* on every launcher that should play together,
or build the launcher with `-DLauncher_PARTY_SERVER_URL=https://…` to make it the default. The *Test* button
there checks that the address answers.

Without a browser (CI, a server), create an API token at *My Profile → API Tokens → Create Token →
"Edit Cloudflare Workers"* and run `CLOUDFLARE_API_TOKEN=… npx wrangler deploy` instead of `wrangler login`.

Settings live in `wrangler.toml` under `[vars]`:

| Variable | Default | Meaning |
| --- | --- | --- |
| `SERVER_NAME` | `BRTHRHD Party` | Name shown in the launcher's *Test* result |
| `ENABLED_PROVIDERS` | `elyby,msa` | Which login services are accepted |
| `ALLOW_OFFLINE` | `false` | Accept unverified offline accounts |
| `PREMIUM_CODES` | the BRTHRHD server's | a secret (`npx wrangler secret put PREMIUM_CODES`): SHA-256 hashes of the codes that activate premium; `node scripts/premium-code.js` makes a code and its hash |

### What the free plan covers

Cloudflare's free plan allows 100,000 requests a day, and every 20 WebSocket messages count as one request.
Party features (friends, invites, status, chat) use very little: a few hundred requests per player per day.

The world relay is the expensive part, because every chunk of game traffic is a message. Roughly, the free
plan carries **about 10 player-hours of relayed play a day**. Players on the same network, or whose router
allows UPnP (*Let friends connect straight to my LAN world*), connect directly and don't use the relay at all.
If you go over the limit, requests fail until the daily reset (midnight UTC); nothing is charged. The
$5/month Workers Paid plan raises the limits far beyond what a group of friends needs.

## Run it locally

```bash
npm install
npx wrangler dev        # http://localhost:8787
npm test                # starts wrangler dev and runs the integration tests
```

The tests start `wrangler dev` with `--var ALLOW_OFFLINE:true`, sign players in with offline accounts, and
cover sign-in, friends, the whole party flow (invites, leader changes, kicks, who may see which server) and
the world relay.

## Layout

| File | What |
| --- | --- |
| `src/worker.js` | Entry point: sends `/v1/relay/…` to a relay object, everything else to the hub |
| `src/hub.js` | The hub Durable Object: players, sessions, friends, parties, invites, presence, WebSocket pushes |
| `src/relay.js` | One Durable Object per world connection: pairs the host's and the guest's WebSocket and forwards bytes |
| `src/auth.js` | Ely.by `hasJoined` verification and helpers |
| `src/mojang.js` | Checks the signed proof of Microsoft accounts |
| `test/` | Integration tests against `wrangler dev` |
