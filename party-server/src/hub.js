// SPDX-License-Identifier: GPL-3.0-only
/*
 * The party hub: one Durable Object that holds every player, friendship, party and invite.
 *
 * The party API follows the shape of OneClient's open-source party client (Polyfrost/OneLauncher,
 * packages/oneclient_polyplus/src/party.rs, GPL-3.0): the same REST paths under /v1/party, the same
 * party / member / invite objects and the same live packets (PartyUpdated, PartyMemberStateChanged,
 * PartyLeft, PartyInviteReceived, PartyInviteUpdated, FriendRemoved). OneClient's backend itself is
 * not open source; this is our own implementation of that protocol, plus friends, presence, party
 * chat, "play together" and world sharing.
 *
 * Live updates go over a hibernatable WebSocket, so an idle hub costs nothing while players stay connected.
 */

import { DurableObject } from 'cloudflare:workers';
import {
    providersFor,
    verifyHasJoined,
    offlineUuid,
    isValidOfflineName,
    isPlausibleUsername,
    randomHex,
    sha256Hex,
    premiumHash,
    normalizeUuid,
} from './auth.js';
import { mojangKeys, verifyProof } from './mojang.js';

export const MAX_PARTY_SIZE = 8;
const SESSION_TTL = 30 * 24 * 3600 * 1000; // sign-ins last 30 days (sliding)
const CHALLENGE_TTL = 2 * 60 * 1000;
const INVITE_TTL = 10 * 60 * 1000; // party invites expire after 10 minutes
const STALE_SOCKET = 100 * 1000; // launchers ping every 30 s; no ping for this long = gone
const EMPTY_PARTY_TTL = 30 * 60 * 1000; // a party with nobody online closes after 30 minutes
const OFFLINE_MEMBER_TTL = 2 * 3600 * 1000; // members offline this long leave the party
const SWEEP_EVERY = 60 * 1000;
const MAX_FRIENDS = 200;
const MAX_MESSAGE = 500; // characters in one friend message
const KEEP_MESSAGES = 200; // newest messages kept per conversation
const MESSAGE_TTL = 30 * 24 * 3600 * 1000; // friend messages are deleted after 30 days
const MESSAGES_PER_MINUTE = 30;
// BRTHRHD Cosmetics catalogue (the art ships in the cosmetics mod); anything else is refused
export const COSMETICS = {
    cape: new Set(['tungsten', 'platinum', 'ember', 'aurora', 'sakura', 'ocean', 'forest', 'void', 'sunset', 'checker']),
    head: new Set(['tophat', 'crown', 'halo', 'cat_ears', 'horns', 'party_hat', 'headphones', 'witch_hat', 'wizard_hat', 'beanie', 'cowboy_hat', 'viking_helmet', 'flower_crown', 'propeller_cap', 'bunny_ears', 'cyber_optics', 'jaw_plate', 'trauma_helmet', 'maxtac_helmet']),
    back: new Set(['angel_wings', 'demon_wings', 'butterfly_wings', 'backpack', 'dragon_wings', 'phoenix_wings', 'raven_wings', 'retro_wings', 'fairy_wings', 'mech_wings', 'chrono_spine', 'trauma_vest', 'maxtac_rig']),
    arms: new Set(['arm_blades', 'cyber_arms', 'trauma_arms', 'maxtac_arms']),
    legs: new Set(['leaper_legs', 'cyber_legs', 'trauma_legs', 'maxtac_legs']),
    neural: new Set(['netrunner_implant']),
};
// Quickhacks: whoever wears the netrunner implant can black out the screens of players near them in game, for a few
// seconds, if those players let it happen. The cosmetics mod does the seeing (who is near, whether the hacker really
// is in the same world, whether you allow it); this only carries it between the two games and keeps it in check.
const HACK_IMPLANT = 'netrunner_implant';
const HACK_MAX_SECONDS = 10;
const HACK_COOLDOWN = 15 * 1000;
const HACK_MAX_TARGETS = 32;
const HACK_REPLY_WINDOW = 10 * 1000;
const GAME_TICKET_TTL = 48 * 3600 * 1000; // what a game gets instead of your sign-in: good for quickhacks and nothing else
const MAX_GAME_TICKETS = 8;
const MAX_GAME_SOCKETS = 4;
const MAX_COSMETIC_LOOKUP = 64;
// capes players draw in the launcher: id = "c_" + the start of the PNG's SHA-256
const CUSTOM_CAPE_ID = /^c_[0-9a-f]{24}$/;
const MAX_CAPE_BYTES = 12 * 1024 * 1024; // up to 4096x2048 ("4K")
const MAX_CAPE_WIDTH = 4096;
const CAPE_CHUNK = 1024 * 1024; // SQLite values stay under 2 MB, so big capes are stored in pieces
const MAX_CAPES_PER_PLAYER = 10;
// Badges: the star next to the name of everyone who is playing on the client right now, or the V for who has activated it
const BADGE_STYLES = new Set(['star', 'v']);
// The colours of a premium name: "rainbow" or one to three colours with dashes between them (more than one is a gradient),
// and a ~ at the end when they move. "" is the game's own white.
const NAMETAG = /^(rainbow|[0-9a-f]{6}(-[0-9a-f]{6}){0,2})(~?)$/;
const DARKEST_NAME = 90; // of 255: names stand on a dark background, and nobody gets to hide theirs in it
const PLAYING_KINDS = new Set(['singleplayer', 'server', 'hosted_world']);
const CODE_TRIES = 10; // wrong activation codes per player and hour
const LOCATION_KINDS = new Set(['launcher', 'menu', 'launching', 'singleplayer', 'server', 'hosted_world']);

class ApiError extends Error {
    constructor(status, code, message) {
        super(message);
        this.status = status;
        this.code = code;
    }
}

const iso = (ms) => (ms ? new Date(ms).toISOString() : null);
const str = (v, max = 64) => (typeof v === 'string' ? v.slice(0, max) : '');

/** The same colour, mixed with as much white as it takes to be readable. */
function readable(hex) {
    const rgb = [0, 2, 4].map((i) => parseInt(hex.slice(i, i + 2), 16));
    const light = 0.299 * rgb[0] + 0.587 * rgb[1] + 0.114 * rgb[2];
    if (light >= DARKEST_NAME) return hex;
    const white = (DARKEST_NAME - light) / (255 - light);
    return rgb.map((c) => Math.ceil(c + (255 - c) * white).toString(16).padStart(2, '0')).join('');
}

/** How a name's colours are kept, or null for what isn't any. */
export function nametagOf(value) {
    if (value === '') return '';
    const m = typeof value === 'string' && value.length <= 32 ? NAMETAG.exec(value.toLowerCase().replaceAll('#', '')) : null;
    if (!m) return null;
    if (m[1] === 'rainbow') return m[0];
    const colours = m[1].split('-').map(readable);
    return colours.join('-') + (colours.length > 1 ? m[3] : ''); // one colour has nowhere to move
}

function json(status, body) {
    if (status === 204) {
        return new Response(null, { status });
    }
    return new Response(JSON.stringify(body), {
        status,
        headers: { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' },
    });
}

function isPublicIPv4(ip) {
    const m = /^(\d+)\.(\d+)\.(\d+)\.(\d+)$/.exec(ip || '');
    if (!m) return false;
    const [a, b] = [Number(m[1]), Number(m[2])];
    if (a === 10 || a === 127 || a === 0 || a >= 224) return false;
    if (a === 172 && b >= 16 && b <= 31) return false;
    if (a === 192 && b === 168) return false;
    if (a === 169 && b === 254) return false;
    if (a === 100 && b >= 64 && b <= 127) return false;
    return true;
}

/** The Durable Object location hint nearest to where a request came from (Cloudflare's request.cf), or null. */
export function relayLocationHint(cf) {
    if (!cf) return null;
    const lon = Number(cf.longitude);
    switch (cf.continent) {
        case 'NA':
            return Number.isFinite(lon) && lon < -100 ? 'wnam' : 'enam';
        case 'SA':
            return 'sam';
        case 'EU':
            return Number.isFinite(lon) && lon > 20 ? 'eeur' : 'weur';
        case 'AF':
            return 'afr';
        case 'OC':
            return 'oc';
        case 'AS':
            return ['AE', 'SA', 'QA', 'BH', 'KW', 'OM', 'IL', 'JO', 'IR', 'IQ', 'TR'].includes(cf.country) ? 'me' : 'apac';
        default:
            return null;
    }
}

export class Hub extends DurableObject {
    constructor(ctx, env) {
        super(ctx, env);
        this.sql = ctx.storage.sql;
        this.providers = providersFor(env.ENABLED_PROVIDERS);
        this.mojangKeys = mojangKeys(env.MOJANG_KEYS);
        this.allowOffline = String(env.ALLOW_OFFLINE || '') === 'true';
        this.premiumCodes = new Set(String(env.PREMIUM_CODES || '').toLowerCase().split(',').map((x) => x.trim()).filter((x) => /^[0-9a-f]{64}$/.test(x)));
        this.serverName = env.SERVER_NAME || 'BRTHRHD Party';
        ctx.setWebSocketAutoResponse(new WebSocketRequestResponsePair('ping', 'pong'));
        ctx.blockConcurrencyWhile(async () => this.migrate());
    }

    migrate() {
        this.sql.exec(`
            CREATE TABLE IF NOT EXISTS players(
                id TEXT PRIMARY KEY, provider TEXT NOT NULL, uuid TEXT NOT NULL, name TEXT NOT NULL,
                name_lc TEXT NOT NULL, skin_url TEXT, slim INTEGER DEFAULT 0, verified INTEGER DEFAULT 1,
                created INTEGER, last_seen INTEGER, state TEXT, ip TEXT);
            CREATE INDEX IF NOT EXISTS players_name ON players(name_lc);
            CREATE INDEX IF NOT EXISTS players_uuid ON players(uuid);
            CREATE TABLE IF NOT EXISTS sessions(token TEXT PRIMARY KEY, player TEXT NOT NULL, expires INTEGER NOT NULL);
            CREATE TABLE IF NOT EXISTS challenges(id TEXT PRIMARY KEY, server_id TEXT NOT NULL, provider TEXT NOT NULL, expires INTEGER NOT NULL);
            CREATE TABLE IF NOT EXISTS friends(a TEXT NOT NULL, b TEXT NOT NULL, since INTEGER, PRIMARY KEY(a, b));
            CREATE TABLE IF NOT EXISTS friend_requests(src TEXT NOT NULL, dst TEXT NOT NULL, created INTEGER, PRIMARY KEY(src, dst));
            CREATE TABLE IF NOT EXISTS parties(id TEXT PRIMARY KEY, leader TEXT NOT NULL, invite_policy TEXT NOT NULL,
                created INTEGER, empty_since INTEGER);
            CREATE TABLE IF NOT EXISTS party_members(player TEXT PRIMARY KEY, party TEXT NOT NULL, joined_at INTEGER,
                offline_since INTEGER);
            CREATE INDEX IF NOT EXISTS party_members_party ON party_members(party);
            CREATE TABLE IF NOT EXISTS party_invites(id TEXT PRIMARY KEY, party TEXT NOT NULL, sender TEXT NOT NULL,
                recipient TEXT NOT NULL, status TEXT NOT NULL, created INTEGER, expires INTEGER);
            CREATE INDEX IF NOT EXISTS party_invites_recipient ON party_invites(recipient);
            CREATE TABLE IF NOT EXISTS cosmetics(uuid TEXT PRIMARY KEY, player TEXT NOT NULL, data TEXT NOT NULL, updated INTEGER);
            CREATE TABLE IF NOT EXISTS custom_capes(id TEXT PRIMARY KEY, owner TEXT NOT NULL, png BLOB NOT NULL, created INTEGER);
            CREATE INDEX IF NOT EXISTS custom_capes_owner ON custom_capes(owner);
            CREATE TABLE IF NOT EXISTS custom_cape_parts(id TEXT NOT NULL, n INTEGER NOT NULL, data BLOB NOT NULL, PRIMARY KEY(id, n));
            CREATE TABLE IF NOT EXISTS messages(id INTEGER PRIMARY KEY AUTOINCREMENT, src TEXT NOT NULL, dst TEXT NOT NULL,
                text TEXT NOT NULL, at INTEGER NOT NULL, seen INTEGER DEFAULT 0);
            CREATE INDEX IF NOT EXISTS messages_pair ON messages(src, dst, id);
            CREATE INDEX IF NOT EXISTS messages_unread ON messages(dst, seen);
            CREATE TABLE IF NOT EXISTS game_tickets(token TEXT PRIMARY KEY, player TEXT NOT NULL, expires INTEGER NOT NULL);
            CREATE INDEX IF NOT EXISTS game_tickets_player ON game_tickets(player);
            CREATE TABLE IF NOT EXISTS quickhacks(player TEXT PRIMARY KEY, at INTEGER NOT NULL);
            CREATE TABLE IF NOT EXISTS badges(player TEXT PRIMARY KEY, premium INTEGER DEFAULT 0, style TEXT DEFAULT 'star',
                stars INTEGER DEFAULT 1, tries INTEGER DEFAULT 0, tries_since INTEGER DEFAULT 0);
        `);
        if (!this.rows('PRAGMA table_info(badges)').some((c) => c.name === 'nametag')) {
            this.sql.exec("ALTER TABLE badges ADD COLUMN nametag TEXT DEFAULT ''");
        }
        // offline-mode / LAN worlds use name-based UUIDs, so picks are also findable by player name
        const cols = this.rows('PRAGMA table_info(cosmetics)').map((c) => c.name);
        if (!cols.includes('name_lc')) {
            this.sql.exec('ALTER TABLE cosmetics ADD COLUMN name_lc TEXT');
            this.sql.exec('UPDATE cosmetics SET name_lc = (SELECT name_lc FROM players WHERE players.id = cosmetics.player)');
        }
        this.sql.exec('CREATE INDEX IF NOT EXISTS cosmetics_name ON cosmetics(name_lc)');
    }

    // ------------------------------------------------------------------ small sql helpers

    rows(query, ...args) {
        return this.sql.exec(query, ...args).toArray();
    }

    row(query, ...args) {
        const r = this.rows(query, ...args);
        return r.length ? r[0] : null;
    }

    player(id) {
        return this.row('SELECT * FROM players WHERE id = ?', id);
    }

    // ------------------------------------------------------------------ presence & sockets

    sockets(playerId, except = null) {
        return this.ctx.getWebSockets(playerId).filter((ws) => ws !== except && ws.readyState === 1);
    }

    isOnline(playerId, except = null) {
        return this.sockets(playerId, except).length > 0;
    }

    send(playerId, packet) {
        const text = JSON.stringify(packet);
        for (const ws of this.sockets(playerId)) {
            try {
                ws.send(text);
            } catch {
                // closed meanwhile
            }
        }
    }

    samePartyAs(a, b) {
        const pa = this.partyOf(a);
        return !!(pa && this.memberIds(pa.id).includes(b));
    }

    stateOf(row, online, viewer = null) {
        if (!online || !row.state) {
            return online ? { location: { kind: 'launcher', display: null } } : null;
        }
        try {
            const s = JSON.parse(row.state);
            // The world's network details stay on the server; peers only learn its name.
            const out = { location: { ...(s.location || { kind: 'launcher', display: null }) } };
            // Players can keep their server to the party: other friends only see "Playing on a server".
            if (s.share_server === false && viewer && viewer !== row.id && !this.samePartyAs(viewer, row.id)) {
                delete out.location.server;
                if (out.location.kind === 'server') out.location.display = null;
            }
            if (s.instance) out.instance = s.instance;
            if (s.world && s.world.name) out.world = { name: s.world.name };
            return out;
        } catch {
            return { location: { kind: 'launcher', display: null } };
        }
    }

    /** A player as seen by friends and party members. */
    view(rowOrId, except = null, viewer = null) {
        const row = typeof rowOrId === 'string' ? this.player(rowOrId) : rowOrId;
        if (!row) {
            return null;
        }
        const online = this.isOnline(row.id, except);
        return {
            id: row.id,
            name: row.name,
            provider: row.provider,
            uuid: row.uuid,
            skin_url: row.skin_url || null,
            slim: !!row.slim,
            verified: !!row.verified,
            online,
            state: this.stateOf(row, online, viewer),
        };
    }

    /** Just enough to show a name and a head. */
    lite(id) {
        const row = this.player(id);
        return row ? { id: row.id, name: row.name, provider: row.provider, uuid: row.uuid, skin_url: row.skin_url || null, slim: !!row.slim } : { id, name: id };
    }

    // ------------------------------------------------------------------ friends

    friendIds(id) {
        return this.rows('SELECT b FROM friends WHERE a = ?', id).map((r) => r.b);
    }

    areFriends(a, b) {
        return !!this.row('SELECT 1 AS x FROM friends WHERE a = ? AND b = ?', a, b);
    }

    friendsPayload(id, except = null) {
        return {
            friends: this.friendIds(id)
                .map((f) => {
                    const v = this.view(f, except, id);
                    if (v) v.unread = this.unreadFrom(f, id);
                    return v;
                })
                .filter(Boolean)
                .sort((x, y) => Number(y.online) - Number(x.online) || x.name.localeCompare(y.name)),
            incoming: this.rows('SELECT src FROM friend_requests WHERE dst = ? ORDER BY created', id).map((r) => this.view(r.src)).filter(Boolean),
            outgoing: this.rows('SELECT dst FROM friend_requests WHERE src = ? ORDER BY created', id).map((r) => this.view(r.dst)).filter(Boolean),
        };
    }

    pushFriends(id) {
        this.send(id, { type: 'FriendsUpdated', friends: this.friendsPayload(id) });
    }

    findByName(name, preferProvider) {
        const matches = this.rows('SELECT * FROM players WHERE name_lc = ? ORDER BY last_seen DESC', String(name).toLowerCase());
        return matches.find((m) => m.provider === preferProvider) || matches[0] || null;
    }

    requestFriend(me, body) {
        let target = null;
        if (body.player) {
            target = this.player(String(body.player));
        } else if (body.name) {
            target = this.findByName(str(body.name, 32), this.player(me).provider);
        }
        if (!target) {
            throw new ApiError(404, 'player_not_found', "Nobody with that name has used the party yet. Ask them to open the launcher once.");
        }
        if (target.id === me) {
            throw new ApiError(400, 'self', "You can't add yourself.");
        }
        if (this.areFriends(me, target.id)) {
            throw new ApiError(409, 'already_friends', `You're already friends with ${target.name}.`);
        }
        if (this.friendIds(me).length >= MAX_FRIENDS) {
            throw new ApiError(409, 'too_many_friends', 'Your friend list is full.');
        }
        // They already asked us: this is an accept.
        if (this.row('SELECT 1 AS x FROM friend_requests WHERE src = ? AND dst = ?', target.id, me)) {
            this.acceptFriend(me, target.id);
            return { status: 'accepted', player: this.view(target.id) };
        }
        this.sql.exec('INSERT OR IGNORE INTO friend_requests(src, dst, created) VALUES (?, ?, ?)', me, target.id, Date.now());
        this.send(target.id, { type: 'FriendRequestReceived', player: this.view(me) });
        this.pushFriends(target.id);
        this.pushFriends(me);
        return { status: 'requested', player: this.view(target.id) };
    }

    acceptFriend(me, other) {
        if (!this.row('SELECT 1 AS x FROM friend_requests WHERE src = ? AND dst = ?', other, me)) {
            throw new ApiError(404, 'no_request', 'That friend request no longer exists.');
        }
        this.sql.exec('DELETE FROM friend_requests WHERE (src = ? AND dst = ?) OR (src = ? AND dst = ?)', other, me, me, other);
        const t = Date.now();
        this.sql.exec('INSERT OR IGNORE INTO friends(a, b, since) VALUES (?, ?, ?), (?, ?, ?)', me, other, t, other, me, t);
        this.send(other, { type: 'FriendAdded', player: this.view(me) });
        this.pushFriends(other);
        this.pushFriends(me);
    }

    dropFriendRequest(me, other) {
        this.sql.exec('DELETE FROM friend_requests WHERE (src = ? AND dst = ?) OR (src = ? AND dst = ?)', other, me, me, other);
        this.pushFriends(other);
        this.pushFriends(me);
    }

    removeFriend(me, other) {
        this.sql.exec('DELETE FROM friends WHERE (a = ? AND b = ?) OR (a = ? AND b = ?)', me, other, other, me);
        this.sql.exec('DELETE FROM messages WHERE (src = ? AND dst = ?) OR (src = ? AND dst = ?)', me, other, other, me);
        this.send(other, { type: 'FriendRemoved', player: me });
        this.send(me, { type: 'FriendRemoved', player: other });
        this.pushFriends(other);
        this.pushFriends(me);
    }

    // ------------------------------------------------------------------ friend messages

    unreadFrom(src, dst) {
        return this.row('SELECT COUNT(*) AS n FROM messages WHERE src = ? AND dst = ? AND seen = 0', src, dst).n;
    }

    messagePayload(m) {
        return { id: m.id, from: m.src, to: m.dst, text: m.text, at: iso(m.at) };
    }

    sendMessage(me, other, body) {
        if (!this.areFriends(me, other)) throw new ApiError(403, 'not_friends', 'You can only message your friends.');
        const text = str(body.text, MAX_MESSAGE).trim();
        if (!text) throw new ApiError(400, 'empty', 'Say something first.');
        const t = Date.now();
        if (this.row('SELECT COUNT(*) AS n FROM messages WHERE src = ? AND at > ?', me, t - 60 * 1000).n >= MESSAGES_PER_MINUTE) {
            throw new ApiError(429, 'slow_down', 'You are sending messages too fast.');
        }
        this.sql.exec('INSERT INTO messages(src, dst, text, at) VALUES (?, ?, ?, ?)', me, other, text, t);
        const id = this.row('SELECT last_insert_rowid() AS id').id;
        // keep each conversation to its newest messages
        const pair = '((src = ? AND dst = ?) OR (src = ? AND dst = ?))';
        this.sql.exec(
            `DELETE FROM messages WHERE ${pair} AND id < (SELECT MIN(id) FROM (SELECT id FROM messages WHERE ${pair} ORDER BY id DESC LIMIT ?))`,
            me, other, other, me, me, other, other, me, KEEP_MESSAGES,
        );
        const message = this.messagePayload({ id, src: me, dst: other, text, at: t });
        // the recipient, and the sender's other launchers, see it right away
        this.send(other, { type: 'FriendMessage', message, from: this.lite(me) });
        this.send(me, { type: 'FriendMessage', message, from: this.lite(me) });
        return message;
    }

    messageHistory(me, other, before) {
        if (!this.areFriends(me, other)) throw new ApiError(403, 'not_friends', 'You can only message your friends.');
        const limit = 50;
        const upTo = Number.isFinite(before) && before > 0 ? before : Number.MAX_SAFE_INTEGER;
        const list = this.rows(
            `SELECT * FROM messages WHERE ((src = ? AND dst = ?) OR (src = ? AND dst = ?)) AND id < ? ORDER BY id DESC LIMIT ?`,
            me, other, other, me, upTo, limit,
        ).reverse();
        return { messages: list.map((m) => this.messagePayload(m)), more: list.length === limit };
    }

    markRead(me, other) {
        this.sql.exec('UPDATE messages SET seen = 1 WHERE src = ? AND dst = ? AND seen = 0', other, me);
        // the reader's other launchers clear their badge too
        this.send(me, { type: 'FriendMessagesRead', player: other });
    }

    // ------------------------------------------------------------------ parties

    partyOf(playerId) {
        const m = this.row('SELECT party FROM party_members WHERE player = ?', playerId);
        return m ? this.row('SELECT * FROM parties WHERE id = ?', m.party) : null;
    }

    memberIds(partyId) {
        return this.rows('SELECT player FROM party_members WHERE party = ? ORDER BY joined_at', partyId).map((r) => r.player);
    }

    partyPayload(partyId, except = null) {
        const p = this.row('SELECT * FROM parties WHERE id = ?', partyId);
        if (!p) {
            return null;
        }
        const members = this.rows('SELECT * FROM party_members WHERE party = ? ORDER BY joined_at', partyId).map((m) => {
            const v = this.view(m.player, except) || { id: m.player, name: m.player, online: false, state: null };
            return {
                player: m.player,
                name: v.name,
                provider: v.provider,
                uuid: v.uuid,
                skin_url: v.skin_url,
                slim: v.slim,
                joined_at: iso(m.joined_at),
                online: v.online,
                state: v.state,
            };
        });
        return {
            id: p.id,
            leader: p.leader,
            created_at: iso(p.created),
            max_size: MAX_PARTY_SIZE,
            settings: { invite_policy: p.invite_policy },
            members,
        };
    }

    broadcastParty(partyId, except = null) {
        const party = this.partyPayload(partyId, except);
        if (!party) return;
        for (const m of party.members) {
            this.send(m.player, { type: 'PartyUpdated', party });
        }
    }

    invitePayload(inv) {
        const size = this.row('SELECT COUNT(*) AS n FROM party_members WHERE party = ?', inv.party).n;
        return {
            id: inv.id,
            party_id: inv.party,
            sender: inv.sender,
            recipient: inv.recipient,
            sender_player: this.lite(inv.sender),
            recipient_player: this.lite(inv.recipient),
            status: inv.status,
            created_at: iso(inv.created),
            expires_at: iso(inv.expires),
            party_size: size,
            max_size: MAX_PARTY_SIZE,
        };
    }

    incomingInvites(me) {
        return this.rows("SELECT * FROM party_invites WHERE recipient = ? AND status = 'pending' AND expires > ? ORDER BY created", me, Date.now()).map((i) =>
            this.invitePayload(i),
        );
    }

    outgoingInvites(me) {
        const party = this.partyOf(me);
        if (!party) return [];
        return this.rows("SELECT * FROM party_invites WHERE party = ? AND status = 'pending' AND expires > ? ORDER BY created", party.id, Date.now()).map((i) =>
            this.invitePayload(i),
        );
    }

    setInviteStatus(inv, status) {
        this.sql.exec('UPDATE party_invites SET status = ? WHERE id = ?', status, inv.id);
        const packet = { type: 'PartyInviteUpdated', invite_id: inv.id, status };
        this.send(inv.recipient, packet);
        for (const m of this.memberIds(inv.party)) {
            this.send(m, packet);
        }
        if (!this.memberIds(inv.party).includes(inv.sender)) {
            this.send(inv.sender, packet);
        }
    }

    requireParty(me) {
        const p = this.partyOf(me);
        if (!p) {
            throw new ApiError(404, 'not_in_party', "You're not in a party.");
        }
        return p;
    }

    requireLeader(me) {
        const p = this.requireParty(me);
        if (p.leader !== me) {
            throw new ApiError(403, 'not_leader', 'Only the party leader can do that.');
        }
        return p;
    }

    createParty(me) {
        if (this.partyOf(me)) {
            throw new ApiError(409, 'already_in_party', "You're already in a party.");
        }
        const id = crypto.randomUUID();
        const t = Date.now();
        this.sql.exec("INSERT INTO parties(id, leader, invite_policy, created) VALUES (?, ?, 'members', ?)", id, me, t);
        this.sql.exec('INSERT INTO party_members(player, party, joined_at) VALUES (?, ?, ?)', me, id, t);
        this.broadcastParty(id);
        return this.partyPayload(id);
    }

    /** Removes a member; closes the party when nobody is left. */
    removeMember(partyId, playerId, reason) {
        const party = this.row('SELECT * FROM parties WHERE id = ?', partyId);
        if (!party) return;
        this.sql.exec('DELETE FROM party_members WHERE player = ?', playerId);
        this.send(playerId, { type: 'PartyLeft', party_id: partyId, reason });
        const rest = this.memberIds(partyId);
        if (!rest.length) {
            this.closeParty(partyId, 'disbanded', false);
            return;
        }
        if (party.leader === playerId) {
            // Leadership passes to the longest-standing member who is online, else the longest-standing one.
            const next = rest.find((m) => this.isOnline(m)) || rest[0];
            this.sql.exec('UPDATE parties SET leader = ? WHERE id = ?', next, partyId);
        }
        // Invites the leaver sent stay valid: the party still exists.
        this.broadcastParty(partyId);
    }

    closeParty(partyId, reason, notify = true) {
        const members = this.memberIds(partyId);
        for (const inv of this.rows("SELECT * FROM party_invites WHERE party = ? AND status = 'pending'", partyId)) {
            this.setInviteStatus(inv, 'cancelled');
        }
        this.sql.exec('DELETE FROM party_members WHERE party = ?', partyId);
        this.sql.exec('DELETE FROM parties WHERE id = ?', partyId);
        this.sql.exec('DELETE FROM party_invites WHERE party = ?', partyId);
        if (notify) {
            for (const m of members) {
                this.send(m, { type: 'PartyLeft', party_id: partyId, reason });
            }
        }
    }

    invite(me, body) {
        let party = this.partyOf(me);
        if (!party) {
            // Inviting someone while alone starts a party, like pressing "Create party" first.
            this.createParty(me);
            party = this.partyOf(me);
        }
        if (party.invite_policy === 'leader' && party.leader !== me) {
            throw new ApiError(403, 'not_leader', `Only ${this.lite(party.leader).name} can invite players.`);
        }
        const target = body.player ? this.player(String(body.player)) : body.name ? this.findByName(str(body.name, 32), this.player(me).provider) : null;
        if (!target) {
            throw new ApiError(404, 'player_not_found', "Nobody with that name has used the party yet.");
        }
        if (target.id === me) {
            throw new ApiError(400, 'self', "You can't invite yourself.");
        }
        if (!this.areFriends(me, target.id)) {
            throw new ApiError(403, 'not_friends', `Add ${target.name} as a friend first.`);
        }
        const members = this.memberIds(party.id);
        if (members.includes(target.id)) {
            throw new ApiError(409, 'already_member', `${target.name} is already in the party.`);
        }
        if (members.length >= MAX_PARTY_SIZE) {
            throw new ApiError(409, 'party_full', 'The party is full. Kick a player to invite someone else.');
        }
        const t = Date.now();
        const existing = this.row(
            "SELECT * FROM party_invites WHERE party = ? AND recipient = ? AND status = 'pending' AND expires > ?",
            party.id,
            target.id,
            t,
        );
        if (existing) {
            return this.invitePayload(existing);
        }
        const inv = { id: crypto.randomUUID(), party: party.id, sender: me, recipient: target.id, status: 'pending', created: t, expires: t + INVITE_TTL };
        this.sql.exec(
            'INSERT INTO party_invites(id, party, sender, recipient, status, created, expires) VALUES (?, ?, ?, ?, ?, ?, ?)',
            inv.id,
            inv.party,
            inv.sender,
            inv.recipient,
            inv.status,
            inv.created,
            inv.expires,
        );
        const payload = this.invitePayload(inv);
        this.send(target.id, { type: 'PartyInviteReceived', invite: payload });
        for (const m of members) {
            this.send(m, { type: 'PartyInviteSent', invite: payload });
        }
        return payload;
    }

    acceptInvite(me, inviteId, leaveCurrent) {
        const inv = this.row('SELECT * FROM party_invites WHERE id = ? AND recipient = ?', inviteId, me);
        if (!inv || inv.status !== 'pending') {
            throw new ApiError(404, 'invite_gone', 'That invite is no longer valid.');
        }
        if (inv.expires <= Date.now()) {
            this.setInviteStatus(inv, 'expired');
            throw new ApiError(410, 'invite_expired', 'That invite has expired.');
        }
        const target = this.row('SELECT * FROM parties WHERE id = ?', inv.party);
        if (!target) {
            this.setInviteStatus(inv, 'cancelled');
            throw new ApiError(404, 'party_gone', 'That party no longer exists.');
        }
        const current = this.partyOf(me);
        if (current && current.id === target.id) {
            this.setInviteStatus(inv, 'accepted');
            return this.partyPayload(target.id);
        }
        if (current && !leaveCurrent) {
            throw new ApiError(409, 'in_party', "You're already in a party. Leave it to join this one.");
        }
        if (this.memberIds(target.id).length >= MAX_PARTY_SIZE) {
            throw new ApiError(409, 'party_full', 'That party is full.');
        }
        if (current) {
            this.removeMember(current.id, me, 'left');
        }
        this.sql.exec('INSERT INTO party_members(player, party, joined_at) VALUES (?, ?, ?)', me, target.id, Date.now());
        this.sql.exec('UPDATE parties SET empty_since = NULL WHERE id = ?', target.id);
        this.setInviteStatus(inv, 'accepted');
        // Any other invites into the same party are now pointless.
        for (const other of this.rows("SELECT * FROM party_invites WHERE party = ? AND recipient = ? AND status = 'pending'", target.id, me)) {
            this.setInviteStatus(other, 'accepted');
        }
        this.broadcastParty(target.id);
        return this.partyPayload(target.id);
    }

    // ------------------------------------------------------------------ presence

    setPresence(me, body, ip) {
        const loc = body.location || {};
        const kind = LOCATION_KINDS.has(loc.kind) ? loc.kind : 'menu';
        const state = { location: { kind, display: str(loc.display, 80) || null }, share_server: body.share_server !== false };
        if (kind === 'server' && loc.server) {
            state.location.server = str(loc.server, 255);
        }
        if (body.instance && typeof body.instance === 'object') {
            state.instance = {
                name: str(body.instance.name, 80),
                mc_version: str(body.instance.mc_version, 32),
                loader: str(body.instance.loader, 32),
            };
        }
        if (body.world && typeof body.world === 'object' && body.world.name) {
            const lan = Array.isArray(body.world.lan) ? body.world.lan.slice(0, 4).map((a) => str(a, 45)).filter(Boolean) : [];
            state.world = {
                name: str(body.world.name, 80),
                lan,
                lan_port: Number(body.world.lan_port) | 0,
                public_port: Number(body.world.public_port) | 0,
                access: body.world.access === 'party' ? 'party' : 'friends',
            };
            state.location.kind = 'hosted_world';
            if (!state.location.display) state.location.display = state.world.name;
        }
        this.sql.exec('UPDATE players SET state = ?, ip = ?, last_seen = ? WHERE id = ?', JSON.stringify(state), ip || null, Date.now(), me);
        this.announceState(me);
        return this.view(me);
    }

    /** Tells friends and party members that a player's status changed. */
    announceState(id, except = null) {
        const v = this.view(id, except);
        if (!v) return;
        for (const f of this.friendIds(id)) {
            this.send(f, { type: 'FriendStateChanged', player: this.view(id, except, f) });
        }
        const party = this.partyOf(id);
        if (party) {
            for (const m of this.memberIds(party.id)) {
                this.send(m, { type: 'PartyMemberStateChanged', party_id: party.id, player: id, online: v.online, state: v.state });
            }
        }
    }

    canSeeWorld(guest, host, access = 'friends') {
        if (access !== 'party' && this.areFriends(guest, host)) return true;
        const a = this.partyOf(guest);
        const b = this.partyOf(host);
        return !!(a && b && a.id === b.id);
    }

    async connectWorld(me, hostId, ip, cf) {
        const host = this.player(hostId);
        let world = null;
        try {
            world = host ? JSON.parse(host.state || '{}').world || null : null;
        } catch {
            world = null;
        }
        if (!host || !this.canSeeWorld(me, hostId, world ? world.access : 'friends')) {
            throw new ApiError(403, 'world_forbidden', "You can't join that world.");
        }
        if (!this.isOnline(hostId)) {
            throw new ApiError(409, 'host_offline', `${host.name} is offline.`);
        }
        if (!world) {
            throw new ApiError(404, 'no_world', `${host.name} isn't sharing a world right now.`);
        }
        const conn = randomHex(16);
        const hostSecret = randomHex(16);
        const guestSecret = randomHex(16);
        // A Durable Object is created where it is first used. Without a hint that is next to this hub, which can be a
        // continent away from both players, adding that round trip to every packet of their game.
        const hint = relayLocationHint(cf);
        const relay = this.env.RELAY.get(this.env.RELAY.idFromName(conn), hint ? { locationHint: hint } : undefined);
        const res = await relay.fetch('https://relay.internal/internal/setup', {
            method: 'POST',
            body: JSON.stringify({ host: hostSecret, guest: guestSecret }),
        });
        if (!res.ok) {
            throw new ApiError(503, 'relay_unavailable', 'The world relay is unavailable right now.');
        }
        this.send(hostId, { type: 'WorldConnect', conn, secret: hostSecret, guest: this.lite(me) });
        const direct = [];
        if (host.ip && ip && host.ip === ip && world.lan_port) {
            for (const a of world.lan) direct.push({ host: a, port: world.lan_port, kind: 'lan' });
        } else if (host.ip && world.public_port && isPublicIPv4(host.ip)) {
            direct.push({ host: host.ip, port: world.public_port, kind: 'public' });
        }
        return { conn, secret: guestSecret, world: world.name, direct };
    }

    // ------------------------------------------------------------------ auth

    // ------------------------------------------------------------------ cosmetics

    cosmeticsOf(me) {
        const p = this.player(me);
        const row = p ? this.row('SELECT data FROM cosmetics WHERE uuid = ?', p.uuid) : null;
        try {
            return row ? JSON.parse(row.data) : {};
        } catch {
            return {};
        }
    }

    setCosmetics(me, b) {
        const p = this.player(me);
        // in game players are known by their account UUID, which only a verified sign-in proves
        if (!p || (!p.verified && !this.allowOffline)) {
            throw new ApiError(403, 'not_verified', 'Sign in with a Microsoft or Ely.by account to wear cosmetics in game.');
        }
        const data = {};
        for (const slot of Object.keys(COSMETICS)) {
            const v = b[slot];
            if (v === undefined || v === null || v === '') continue;
            const custom = slot === 'cape' && typeof v === 'string' && CUSTOM_CAPE_ID.test(v) && this.row('SELECT id FROM custom_capes WHERE id = ?', v);
            if (!custom && (typeof v !== 'string' || !COSMETICS[slot].has(v))) {
                throw new ApiError(400, 'unknown_cosmetic', `Unknown ${slot} cosmetic.`);
            }
            data[slot] = v;
        }
        const worn = Object.keys(data).length;
        // how your Sandevistan afterimages look to everyone
        if (worn && b.smear === 'surge') data.smear = 'surge';
        if (worn && b.smear_fast === true) data.smear_fast = true;
        if (worn === 0) {
            this.sql.exec('DELETE FROM cosmetics WHERE uuid = ?', p.uuid);
        } else {
            this.sql.exec(
                `INSERT INTO cosmetics(uuid, player, name_lc, data, updated) VALUES (?, ?, ?, ?, ?)
                 ON CONFLICT(uuid) DO UPDATE SET player = excluded.player, name_lc = excluded.name_lc,
                     data = excluded.data, updated = excluded.updated`,
                p.uuid,
                me,
                p.name_lc,
                JSON.stringify(data),
                Date.now(),
            );
        }
        return data;
    }

    /** A cape drawn or imported in the launcher: PNG, twice as wide as tall (64x32 up to 4096x2048). */
    async uploadCape(me, request) {
        const p = this.player(me);
        if (!p || (!p.verified && !this.allowOffline)) {
            throw new ApiError(403, 'not_verified', 'Sign in with a Microsoft or Ely.by account to share your own cape.');
        }
        const buf = new Uint8Array(await request.arrayBuffer());
        if (buf.length > MAX_CAPE_BYTES) throw new ApiError(413, 'too_large', 'That cape image is too big.');
        const png = [0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a];
        if (buf.length < 33 || png.some((b, i) => buf[i] !== b) || String.fromCharCode(...buf.slice(12, 16)) !== 'IHDR') {
            throw new ApiError(400, 'bad_image', 'A cape has to be a PNG image.');
        }
        const view = new DataView(buf.buffer, buf.byteOffset, buf.byteLength);
        const w = view.getUint32(16);
        const h = view.getUint32(20);
        if (w !== h * 2 || w < 64 || w > MAX_CAPE_WIDTH) {
            throw new ApiError(400, 'bad_size', 'A cape image has to be twice as wide as it is tall (64x32 up to 4096x2048).');
        }
        const hash = [...new Uint8Array(await crypto.subtle.digest('SHA-256', buf))].map((b) => b.toString(16).padStart(2, '0')).join('');
        const id = 'c_' + hash.slice(0, 24);
        if (!this.row('SELECT id FROM custom_capes WHERE id = ?', id)) {
            // keep each player's newest few; the one being worn is never dropped
            const worn = this.cosmeticsOf(me).cape || '';
            const mine = this.rows('SELECT id FROM custom_capes WHERE owner = ? ORDER BY created DESC', me);
            for (const r of mine.slice(MAX_CAPES_PER_PLAYER - 1)) {
                if (r.id !== worn) {
                    this.sql.exec('DELETE FROM custom_capes WHERE id = ?', r.id);
                    this.sql.exec('DELETE FROM custom_cape_parts WHERE id = ?', r.id);
                }
            }
            const bytes = (from, to) => buf.buffer.slice(buf.byteOffset + from, buf.byteOffset + Math.min(to, buf.length));
            if (buf.length <= CAPE_CHUNK) {
                this.sql.exec('INSERT INTO custom_capes(id, owner, png, created) VALUES (?, ?, ?, ?)', id, me, bytes(0, buf.length), Date.now());
            } else {
                // big capes: an empty png here, the picture in custom_cape_parts
                this.sql.exec('DELETE FROM custom_cape_parts WHERE id = ?', id);
                for (let n = 0, at = 0; at < buf.length; n++, at += CAPE_CHUNK) {
                    this.sql.exec('INSERT INTO custom_cape_parts(id, n, data) VALUES (?, ?, ?)', id, n, bytes(at, at + CAPE_CHUNK));
                }
                this.sql.exec('INSERT INTO custom_capes(id, owner, png, created) VALUES (?, ?, ?, ?)', id, me, new ArrayBuffer(0), Date.now());
            }
        }
        return { id };
    }

    capeImage(id) {
        const row = CUSTOM_CAPE_ID.test(id) ? this.row('SELECT png FROM custom_capes WHERE id = ?', id) : null;
        if (!row) return new Response('Not found', { status: 404 });
        let png = row.png;
        if (!png || png.byteLength === 0) {
            const parts = this.rows('SELECT data FROM custom_cape_parts WHERE id = ? ORDER BY n', id).map((r) => new Uint8Array(r.data));
            const all = new Uint8Array(parts.reduce((t, p) => t + p.length, 0));
            let at = 0;
            for (const p of parts) {
                all.set(p, at);
                at += p.length;
            }
            png = all;
        }
        return new Response(png, {
            status: 200,
            headers: { 'Content-Type': 'image/png', 'Cache-Control': 'public, max-age=31536000, immutable' },
        });
    }

    // ------------------------------------------------------------------ badges

    badgeOf(me) {
        const row = this.row('SELECT * FROM badges WHERE player = ?', me);
        const premium = !!(row && row.premium);
        return { premium, style: premium && row.style === 'v' ? 'v' : 'star', stars: row ? !!row.stars : true, nametag: (premium && row.nametag) || '' };
    }

    /** Which picture that is: "star", "v" or "v_stars". */
    badgeName(me) {
        const b = this.badgeOf(me);
        return b.style === 'v' ? (b.stars ? 'v_stars' : 'v') : 'star';
    }

    setBadge(me, b) {
        const now = this.badgeOf(me);
        const style = b.style === undefined ? now.style : b.style;
        if (!BADGE_STYLES.has(style)) throw new ApiError(400, 'unknown_badge', 'Unknown badge.');
        if (style === 'v' && !now.premium) throw new ApiError(403, 'not_premium', 'Activate premium to wear the V.');
        const stars = typeof b.stars === 'boolean' ? b.stars : now.stars;
        const nametag = b.nametag === undefined ? now.nametag : nametagOf(b.nametag);
        if (nametag === null) throw new ApiError(400, 'unknown_nametag', "Those aren't colours a name can have.");
        if (nametag && !now.premium) throw new ApiError(403, 'not_premium', 'Activate premium to colour your name.');
        this.sql.exec(
            `INSERT INTO badges(player, style, stars, nametag) VALUES (?, ?, ?, ?)
             ON CONFLICT(player) DO UPDATE SET style = excluded.style, stars = excluded.stars, nametag = excluded.nametag`,
            me, style, stars ? 1 : 0, nametag,
        );
        return this.badgeOf(me);
    }

    async activatePremium(me, b) {
        const p = this.player(me);
        if (!p || (!p.verified && !this.allowOffline)) {
            throw new ApiError(403, 'not_verified', 'Sign in with a Microsoft or Ely.by account to activate premium.');
        }
        const right = this.premiumCodes.has(await premiumHash(str(b.code, 64)));
        // counted after the wait above, so asking many times at once doesn't help
        const t = Date.now();
        const row = this.row('SELECT * FROM badges WHERE player = ?', me);
        const recent = row && t - row.tries_since < 3600 * 1000;
        if (recent && row.tries >= CODE_TRIES) throw new ApiError(429, 'slow_down', 'Too many wrong codes. Try again in an hour.');
        if (!right) {
            this.sql.exec(
                'INSERT INTO badges(player, tries, tries_since) VALUES (?, 1, ?) ON CONFLICT(player) DO UPDATE SET tries = ?, tries_since = ?',
                me, t, recent ? row.tries + 1 : 1, recent ? row.tries_since : t,
            );
            throw new ApiError(403, 'wrong_code', "That code isn't right.");
        }
        // the V goes on straight away
        this.sql.exec(
            "INSERT INTO badges(player, premium, style) VALUES (?, 1, 'v') ON CONFLICT(player) DO UPDATE SET premium = 1, style = 'v', tries = 0",
            me,
        );
        return this.badgeOf(me);
    }

    /** In a game started from the launcher right now: the game says so itself, or the launcher that watches it does. */
    isPlaying(row) {
        if (this.gameSockets(row.id).length) return true;
        if (!row.state || !this.isOnline(row.id)) return false;
        try {
            return PLAYING_KINDS.has(JSON.parse(row.state).location?.kind);
        } catch {
            return false;
        }
    }

    /** The badges and name colours of those among these players who are playing, by account UUID and by name (see lookupCosmetics). */
    lookupBadges(ids, names) {
        const find = (column, values) => {
            const out = { badges: {}, nametags: {} };
            if (!values.length) return out;
            const rows = this.rows(`SELECT * FROM players WHERE ${column} IN (${values.map(() => '?').join(',')}) ORDER BY last_seen ASC`, ...values);
            for (const row of rows) {
                if (!(row.verified || this.allowOffline) || !this.isPlaying(row)) continue;
                const key = row[column];
                const nametag = this.badgeOf(row.id).nametag;
                out.badges[key] = this.badgeName(row.id);
                if (nametag) out.nametags[key] = nametag;
                else delete out.nametags[key]; // an older account of that name had colours
            }
            return out;
        };
        const byId = find('uuid', ids);
        const byName = find('name_lc', names);
        return { badges: byId.badges, badges_by_name: byName.badges, nametags: byId.nametags, nametags_by_name: byName.nametags };
    }

    lookupCosmetics(list, nameList = '') {
        const ids = [...new Set(list.split(',').map((x) => normalizeUuid(x.trim())).filter(Boolean))];
        const names = [...new Set(nameList.split(',').map((x) => x.trim().toLowerCase()).filter((x) => /^[a-z0-9_]{1,16}$/.test(x)))];
        if (ids.length > MAX_COSMETIC_LOOKUP || names.length > MAX_COSMETIC_LOOKUP) {
            throw new ApiError(400, 'too_many', `Ask about at most ${MAX_COSMETIC_LOOKUP} players at once.`);
        }
        const out = {};
        if (ids.length) {
            const rows = this.rows(`SELECT uuid, data FROM cosmetics WHERE uuid IN (${ids.map(() => '?').join(',')})`, ...ids);
            for (const r of rows) {
                try {
                    out[r.uuid] = JSON.parse(r.data);
                } catch {
                    // skip
                }
            }
        }
        const byName = {};
        if (names.length) {
            // oldest first so the most recently updated account with that name wins
            const rows = this.rows(
                `SELECT name_lc, data FROM cosmetics WHERE name_lc IN (${names.map(() => '?').join(',')}) ORDER BY updated ASC`,
                ...names,
            );
            for (const r of rows) {
                try {
                    byName[r.name_lc] = JSON.parse(r.data);
                } catch {
                    // skip
                }
            }
        }
        // a neural implant can't be seen, so nobody gets told about it
        for (const worn of [...Object.values(out), ...Object.values(byName)]) delete worn.neural;
        return new Response(JSON.stringify({ cosmetics: out, by_name: byName, ...this.lookupBadges(ids, names) }), {
            status: 200,
            headers: { 'Content-Type': 'application/json', 'Cache-Control': 'public, max-age=60' },
        });
    }

    // ------------------------------------------------------------------ quickhacks (sent between running games)

    /** A ticket the launcher hands to a game it starts, so the game never holds the launcher's own sign-in. */
    async issueGameTicket(me) {
        const p = this.player(me);
        if (!p || (!p.verified && !this.allowOffline)) {
            throw new ApiError(403, 'not_verified', 'Sign in with a Microsoft or Ely.by account to use quickhacks.');
        }
        const t = Date.now();
        const ticket = randomHex(32);
        const old = this.rows('SELECT token FROM game_tickets WHERE player = ? ORDER BY expires DESC', me);
        for (const r of old.slice(MAX_GAME_TICKETS - 1)) this.sql.exec('DELETE FROM game_tickets WHERE token = ?', r.token);
        this.sql.exec('INSERT INTO game_tickets(token, player, expires) VALUES (?, ?, ?)', await sha256Hex(ticket), me, t + GAME_TICKET_TTL);
        return { ticket, expires_in: Math.floor(GAME_TICKET_TTL / 1000) };
    }

    /** A running game's connection. It has its own tag, so it never makes anyone look online. */
    async acceptGame(request) {
        if ((request.headers.get('Upgrade') || '').toLowerCase() !== 'websocket') {
            throw new ApiError(426, 'websocket_required', 'Expected a WebSocket.');
        }
        const header = request.headers.get('Authorization') || '';
        const ticket = header.startsWith('Bearer ') ? header.slice(7).trim() : '';
        const row = ticket ? this.row('SELECT * FROM game_tickets WHERE token = ?', await sha256Hex(ticket)) : null;
        if (!row || row.expires < Date.now() || !this.player(row.player)) {
            throw new ApiError(401, 'unauthorized', 'That game ticket is no longer valid.');
        }
        const open = this.gameSockets(row.player);
        for (const ws of open.slice(0, Math.max(0, open.length - MAX_GAME_SOCKETS + 1))) {
            try {
                ws.close(1000, 'too many games');
            } catch {
                // already closed
            }
        }
        const [client, server] = Object.values(new WebSocketPair());
        this.ctx.acceptWebSocket(server, [`game:${row.player}`]);
        server.serializeAttachment({ game: row.player, since: Date.now() });
        await this.ensureAlarm();
        return new Response(null, { status: 101, webSocket: client });
    }

    gameSockets(playerId) {
        return this.ctx.getWebSockets(`game:${playerId}`).filter((ws) => ws.readyState === 1);
    }

    gameMessage(ws, player, message) {
        let b = null;
        try {
            b = typeof message === 'string' && message.length <= 8192 ? JSON.parse(message) : null;
        } catch {
            b = null;
        }
        if (!b || typeof b !== 'object') return;
        if (b.type === 'Hack') this.quickhack(ws, player, b);
        else if (b.type === 'HackResult') this.hackResult(ws, player, b);
    }

    quickhack(ws, player, b) {
        const reply = (packet) => ws.send(JSON.stringify(packet));
        if (this.cosmeticsOf(player).neural !== HACK_IMPLANT) {
            return reply({ type: 'HackRefused', reason: 'no_implant' });
        }
        const t = Date.now();
        const last = this.row('SELECT at FROM quickhacks WHERE player = ?', player);
        if (last && t - last.at < HACK_COOLDOWN) {
            return reply({ type: 'HackRefused', reason: 'cooldown', wait_ms: HACK_COOLDOWN - (t - last.at) });
        }
        const seconds = Math.min(HACK_MAX_SECONDS, Math.max(1, Math.round(Number(b.seconds)) || 0));
        const me = this.player(player);
        const by = { uuid: me.uuid, name: me.name };
        const hit = new Set();
        for (const target of Array.isArray(b.targets) ? b.targets.slice(0, HACK_MAX_TARGETS) : []) {
            if (!target || typeof target !== 'object') continue;
            // offline-mode and LAN worlds give everyone a UUID made from their name, which no account has
            const uuid = normalizeUuid(str(target.uuid, 40));
            const name = str(target.name, 16).toLowerCase();
            let who = uuid ? this.rows('SELECT id FROM players WHERE uuid = ?', uuid) : [];
            if (!who.length && target.offline === true && /^[a-z0-9_]{1,16}$/.test(name)) {
                who = this.rows('SELECT id FROM players WHERE name_lc = ?', name);
            }
            for (const { id } of who) {
                if (id === player || hit.has(id)) continue;
                for (const game of this.gameSockets(id)) {
                    try {
                        game.send(JSON.stringify({ type: 'Hacked', by, seconds }));
                        game.serializeAttachment({ ...game.deserializeAttachment(), by: player, at: t });
                        hit.add(id);
                    } catch {
                        // closed meanwhile
                    }
                }
            }
        }
        // a hack that reaches nobody costs nothing
        if (hit.size) {
            this.sql.exec('INSERT INTO quickhacks(player, at) VALUES (?, ?) ON CONFLICT(player) DO UPDATE SET at = excluded.at', player, t);
        }
        reply({ type: 'HackSent', reached: hit.size, seconds, wait_ms: hit.size ? HACK_COOLDOWN : 0 });
    }

    /** What became of it, told by the game it was sent to and passed on to the hacker once. */
    hackResult(ws, player, b) {
        const a = ws.deserializeAttachment() || {};
        const result = ['hit', 'blocked', 'busy'].includes(b.result) ? b.result : null;
        const by = a.by;
        if (!by || Date.now() - a.at > HACK_REPLY_WINDOW) return;
        ws.serializeAttachment({ game: a.game, since: a.since });
        if (!result) return; // not near the hacker after all: nothing to tell
        const text = JSON.stringify({ type: 'HackResult', name: this.player(player).name, result });
        for (const game of this.gameSockets(by)) {
            try {
                game.send(text);
            } catch {
                // closed meanwhile
            }
        }
    }

    async authenticate(request) {
        const header = request.headers.get('Authorization') || '';
        const url = new URL(request.url);
        const token = header.startsWith('Bearer ') ? header.slice(7).trim() : url.searchParams.get('token') || '';
        if (!token) {
            throw new ApiError(401, 'unauthorized', 'Sign in first.');
        }
        const s = this.row('SELECT * FROM sessions WHERE token = ?', await sha256Hex(token));
        if (!s || s.expires < Date.now() || !this.player(s.player)) {
            throw new ApiError(401, 'unauthorized', 'Your party sign-in expired.');
        }
        if (s.expires - Date.now() < SESSION_TTL - 24 * 3600 * 1000) {
            this.sql.exec('UPDATE sessions SET expires = ? WHERE token = ?', Date.now() + SESSION_TTL, s.token);
        }
        return s.player;
    }

    async issueSession(provider, uuid, name, skinUrl, slim, verified) {
        const id = `${provider}:${uuid}`;
        const t = Date.now();
        this.sql.exec(
            `INSERT INTO players(id, provider, uuid, name, name_lc, skin_url, slim, verified, created, last_seen)
             VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
             ON CONFLICT(id) DO UPDATE SET name = excluded.name, name_lc = excluded.name_lc, skin_url = excluded.skin_url,
                 slim = excluded.slim, verified = excluded.verified, last_seen = excluded.last_seen`,
            id,
            provider,
            uuid,
            name,
            name.toLowerCase(),
            skinUrl || null,
            slim ? 1 : 0,
            verified ? 1 : 0,
            t,
            t,
        );
        const token = randomHex(32);
        this.sql.exec('INSERT INTO sessions(token, player, expires) VALUES (?, ?, ?)', await sha256Hex(token), id, t + SESSION_TTL);
        await this.ensureAlarm();
        return { token, player: this.view(id) };
    }

    // ------------------------------------------------------------------ http

    async fetch(request) {
        try {
            return await this.route(request);
        } catch (e) {
            if (e instanceof ApiError) {
                return json(e.status, { error: e.code, message: e.message });
            }
            console.error('hub error', e && e.stack ? e.stack : e);
            return json(500, { error: 'internal', message: 'Something went wrong on the party server.' });
        }
    }

    async body(request) {
        if (request.method === 'GET' || request.method === 'DELETE') {
            return {};
        }
        const text = await request.text();
        if (!text) return {};
        if (text.length > 16384) throw new ApiError(413, 'too_large', 'Request too large.');
        try {
            const b = JSON.parse(text);
            return b && typeof b === 'object' ? b : {};
        } catch {
            throw new ApiError(400, 'bad_json', 'Malformed request.');
        }
    }

    async route(request) {
        const url = new URL(request.url);
        const path = url.pathname.replace(/\/+$/, '') || '/';
        const method = request.method;
        const ip = request.headers.get('CF-Connecting-IP') || '';
        const parts = path.split('/').filter(Boolean); // ["v1", "party", ...]

        if (path === '/' || path === '/v1/info') {
            return json(200, {
                service: 'brthrhd-party',
                version: 2,
                name: this.serverName,
                providers: Object.entries(this.providers).map(([id, p]) => ({ id, name: p.name, proof: p.proof })),
                allow_offline: this.allowOffline,
                max_party_size: MAX_PARTY_SIZE,
                relay: true,
            });
        }

        // ---- sign-in
        if (method === 'POST' && path === '/v1/auth/challenge') {
            const b = await this.body(request);
            const provider = str(b.provider, 32);
            if (!this.providers[provider]) {
                throw new ApiError(400, 'unsupported_provider', "This party server doesn't accept that account type.");
            }
            const id = randomHex(12);
            const serverId = randomHex(20);
            this.sql.exec('DELETE FROM challenges WHERE expires < ?', Date.now());
            this.sql.exec('INSERT INTO challenges(id, server_id, provider, expires) VALUES (?, ?, ?, ?)', id, serverId, provider, Date.now() + CHALLENGE_TTL);
            return json(200, { challenge_id: id, server_id: serverId });
        }
        if (method === 'POST' && path === '/v1/auth/verify') {
            const b = await this.body(request);
            const c = this.row('SELECT * FROM challenges WHERE id = ?', str(b.challenge_id));
            if (!c || c.expires < Date.now()) {
                throw new ApiError(400, 'challenge_expired', 'Sign-in took too long, try again.');
            }
            this.sql.exec('DELETE FROM challenges WHERE id = ?', c.id);
            const username = str(b.username, 32);
            if (!isPlausibleUsername(username)) {
                throw new ApiError(400, 'bad_username', 'Invalid username.');
            }
            const provider = this.providers[c.provider];
            const who =
                provider.proof && b.proof
                    ? await verifyProof(b.proof, url.host, c.server_id, this.mojangKeys)
                    : await verifyHasJoined(provider, username, c.server_id);
            if (!who?.uuid) {
                if (provider.proof && who?.refused) {
                    throw new ApiError(401, 'update_needed', `${provider.name} accounts need a newer version of the launcher here. Update it, then try again.`);
                }
                throw new ApiError(401, 'not_verified', `${provider.name} didn't confirm this account. Try signing in again.`);
            }
            return json(200, await this.issueSession(c.provider, who.uuid, who.name, who.skinUrl, who.slim, true));
        }
        if (method === 'POST' && path === '/v1/auth/offline') {
            if (!this.allowOffline) {
                throw new ApiError(403, 'offline_disabled', "This party server doesn't accept offline accounts.");
            }
            const b = await this.body(request);
            const name = str(b.username, 16);
            if (!isValidOfflineName(name)) {
                throw new ApiError(400, 'bad_username', 'Invalid username.');
            }
            return json(200, await this.issueSession('offline', await offlineUuid(name), name, null, false, false));
        }

        // ---- cosmetics lookup: public, the in-game mod asks about the players it can see
        if (method === 'GET' && path === '/v1/cosmetics') {
            return this.lookupCosmetics(url.searchParams.get('uuids') || '', url.searchParams.get('names') || '');
        }
        const capeImage = method === 'GET' && path.match(/^\/v1\/cosmetics\/capes\/([a-z0-9_]+)\.png$/);
        if (capeImage) {
            return this.capeImage(capeImage[1]);
        }

        // ---- a running game's connection, let in by its ticket
        if (path === '/v1/game/ws') {
            return this.acceptGame(request);
        }

        const me = await this.authenticate(request);

        // ---- your own cape image (raw PNG, before the JSON body is read)
        if (method === 'PUT' && path === '/v1/cosmetics/capes') {
            return json(200, await this.uploadCape(me, request));
        }

        // ---- live events
        if (path === '/v1/ws') {
            if ((request.headers.get('Upgrade') || '').toLowerCase() !== 'websocket') {
                throw new ApiError(426, 'websocket_required', 'Expected a WebSocket.');
            }
            const wasOnline = this.isOnline(me);
            const pair = new WebSocketPair();
            const [client, server] = Object.values(pair);
            this.ctx.acceptWebSocket(server, [me]);
            server.serializeAttachment({ player: me, since: Date.now() });
            this.sql.exec('UPDATE players SET last_seen = ?, ip = ? WHERE id = ?', Date.now(), ip || null, me);
            if (!wasOnline) {
                this.sql.exec("UPDATE players SET state = NULL WHERE id = ?", me);
            }
            const party = this.partyOf(me);
            if (party) {
                this.sql.exec('UPDATE parties SET empty_since = NULL WHERE id = ?', party.id);
                this.sql.exec('UPDATE party_members SET offline_since = NULL WHERE player = ?', me);
            }
            server.send(
                JSON.stringify({
                    type: 'Hello',
                    me: this.view(me),
                    badge: this.badgeOf(me),
                    friends: this.friendsPayload(me),
                    party: party ? this.partyPayload(party.id) : null,
                    invites: { incoming: this.incomingInvites(me), outgoing: this.outgoingInvites(me) },
                }),
            );
            if (!wasOnline) {
                this.announceState(me);
            }
            await this.ensureAlarm();
            return new Response(null, { status: 101, webSocket: client });
        }

        const b = await this.body(request);

        if (method === 'GET' && path === '/v1/me') {
            const party = this.partyOf(me);
            return json(200, {
                me: this.view(me),
                friends: this.friendsPayload(me),
                party: party ? this.partyPayload(party.id) : null,
                invites: { incoming: this.incomingInvites(me), outgoing: this.outgoingInvites(me) },
            });
        }
        if (method === 'GET' && path === '/v1/cosmetics/me') {
            return json(200, { cosmetics: this.cosmeticsOf(me) });
        }
        if (method === 'PUT' && path === '/v1/cosmetics/me') {
            return json(200, { cosmetics: this.setCosmetics(me, b) });
        }
        if (method === 'GET' && path === '/v1/badge') return json(200, { badge: this.badgeOf(me) });
        if (method === 'PUT' && path === '/v1/badge') return json(200, { badge: this.setBadge(me, b) });
        if (method === 'POST' && path === '/v1/badge/activate') return json(200, { badge: await this.activatePremium(me, b) });
        if (method === 'POST' && path === '/v1/game/ticket') {
            return json(200, await this.issueGameTicket(me));
        }
        if (method === 'PUT' && path === '/v1/presence') {
            return json(200, this.setPresence(me, b, ip));
        }

        // ---- friends
        if (parts[1] === 'friends') {
            if (method === 'GET' && parts.length === 2) return json(200, this.friendsPayload(me));
            if (method === 'POST' && path === '/v1/friends/requests') return json(200, this.requestFriend(me, b));
            if (method === 'POST' && parts[2] === 'requests' && parts[4] === 'accept') {
                this.acceptFriend(me, decodeURIComponent(parts[3]));
                return json(200, this.friendsPayload(me));
            }
            if (method === 'DELETE' && parts[2] === 'requests' && parts.length === 4) {
                this.dropFriendRequest(me, decodeURIComponent(parts[3]));
                return json(204);
            }
            if (method === 'DELETE' && parts.length === 3) {
                this.removeFriend(me, decodeURIComponent(parts[2]));
                return json(204);
            }
            if (parts.length >= 4 && parts[3] === 'messages') {
                const other = decodeURIComponent(parts[2]);
                if (method === 'POST' && parts.length === 4) return json(200, { message: this.sendMessage(me, other, b) });
                if (method === 'GET' && parts.length === 4) return json(200, this.messageHistory(me, other, Number(url.searchParams.get('before'))));
                if (method === 'POST' && parts[4] === 'read') {
                    this.markRead(me, other);
                    return json(204);
                }
            }
        }

        // ---- party (same paths as OneClient's party client)
        if (parts[1] === 'party') {
            if (parts.length === 2) {
                if (method === 'GET') {
                    const p = this.partyOf(me);
                    return p ? json(200, this.partyPayload(p.id)) : json(204);
                }
                if (method === 'POST') return json(200, this.createParty(me));
                if (method === 'DELETE') {
                    const p = this.requireLeader(me);
                    this.closeParty(p.id, 'disbanded');
                    return json(204);
                }
            }
            if (method === 'POST' && path === '/v1/party/leave') {
                const p = this.requireParty(me);
                this.removeMember(p.id, me, 'left');
                return json(204);
            }
            if (method === 'POST' && path === '/v1/party/leader') {
                const p = this.requireLeader(me);
                const target = str(b.player, 80);
                if (!this.memberIds(p.id).includes(target)) throw new ApiError(404, 'not_member', "They're not in the party.");
                this.sql.exec('UPDATE parties SET leader = ? WHERE id = ?', target, p.id);
                this.broadcastParty(p.id);
                return json(200, this.partyPayload(p.id));
            }
            if (method === 'PATCH' && path === '/v1/party/settings') {
                const p = this.requireLeader(me);
                const policy = b.invite_policy === 'leader' ? 'leader' : 'members';
                this.sql.exec('UPDATE parties SET invite_policy = ? WHERE id = ?', policy, p.id);
                this.broadcastParty(p.id);
                return json(200, this.partyPayload(p.id));
            }
            if (method === 'DELETE' && parts[2] === 'members' && parts.length === 4) {
                const p = this.requireLeader(me);
                const target = decodeURIComponent(parts[3]);
                if (target === me) throw new ApiError(400, 'self', 'Use Leave instead.');
                if (!this.memberIds(p.id).includes(target)) throw new ApiError(404, 'not_member', "They're not in the party.");
                this.removeMember(p.id, target, 'kicked');
                return json(204);
            }
            if (method === 'POST' && path === '/v1/party/invites') return json(200, this.invite(me, b));
            if (method === 'GET' && path === '/v1/party/invites/incoming') return json(200, this.incomingInvites(me));
            if (method === 'GET' && path === '/v1/party/invites/outgoing') return json(200, this.outgoingInvites(me));
            if (parts[2] === 'invites' && parts.length >= 4) {
                const inviteId = decodeURIComponent(parts[3]);
                if (method === 'POST' && parts[4] === 'accept') return json(200, this.acceptInvite(me, inviteId, !!b.leave_current));
                if (method === 'POST' && parts[4] === 'decline') {
                    const inv = this.row("SELECT * FROM party_invites WHERE id = ? AND recipient = ? AND status = 'pending'", inviteId, me);
                    if (inv) this.setInviteStatus(inv, 'declined');
                    return json(204);
                }
                if (method === 'DELETE' && parts.length === 4) {
                    const inv = this.row("SELECT * FROM party_invites WHERE id = ? AND status = 'pending'", inviteId);
                    const p = this.partyOf(me);
                    if (!inv || !p || inv.party !== p.id) throw new ApiError(404, 'invite_gone', 'That invite is no longer pending.');
                    if (inv.sender !== me && p.leader !== me) throw new ApiError(403, 'not_leader', 'Only the leader or the sender can cancel this invite.');
                    this.setInviteStatus(inv, 'cancelled');
                    return json(204);
                }
            }
            if (method === 'POST' && path === '/v1/party/chat') {
                const p = this.requireParty(me);
                const text = str(b.text, 300).trim();
                if (!text) throw new ApiError(400, 'empty', 'Say something first.');
                const packet = { type: 'PartyChat', party_id: p.id, from: this.lite(me), text, at: iso(Date.now()) };
                for (const m of this.memberIds(p.id)) this.send(m, packet);
                return json(204);
            }
            if (method === 'POST' && path === '/v1/party/launch') {
                const p = this.requireLeader(me);
                const packet = {
                    type: 'PartyLaunch',
                    party_id: p.id,
                    by: this.lite(me),
                    instance: b.instance && typeof b.instance === 'object'
                        ? { name: str(b.instance.name, 80), mc_version: str(b.instance.mc_version, 32), loader: str(b.instance.loader, 32) }
                        : null,
                    server: str(b.server, 255) || null,
                    world_host: b.world ? me : null,
                };
                for (const m of this.memberIds(p.id)) if (m !== me) this.send(m, packet);
                return json(204);
            }
        }

        // ---- world sharing
        if (method === 'POST' && parts[1] === 'worlds' && parts[3] === 'connect' && parts.length === 4) {
            return json(200, await this.connectWorld(me, decodeURIComponent(parts[2]), ip, request.cf));
        }

        throw new ApiError(404, 'not_found', 'Unknown endpoint.');
    }

    // ------------------------------------------------------------------ websocket lifecycle

    async webSocketMessage(ws, message) {
        // Launchers only send "ping", which the auto-response answers without waking us.
        if (message === 'ping') {
            ws.send('pong');
            return;
        }
        // Games send quickhacks and what became of them.
        const a = ws.deserializeAttachment();
        if (a && a.game) this.gameMessage(ws, a.game, message);
    }

    async webSocketClose(ws, code) {
        try {
            ws.close(code === 1005 || code === 1006 ? 1000 : code, 'bye');
        } catch {
            // already closed
        }
        this.socketGone(ws);
    }

    async webSocketError(ws) {
        this.socketGone(ws);
    }

    socketGone(ws) {
        const a = ws.deserializeAttachment();
        if (!a || !a.player) return;
        if (this.isOnline(a.player, ws)) return;
        this.wentOffline(a.player, ws);
    }

    wentOffline(id, except = null) {
        const t = Date.now();
        this.sql.exec('UPDATE players SET state = NULL, last_seen = ? WHERE id = ?', t, id);
        const party = this.partyOf(id);
        if (party) {
            this.sql.exec('UPDATE party_members SET offline_since = ? WHERE player = ?', t, id);
            if (!this.memberIds(party.id).some((m) => this.isOnline(m, except))) {
                this.sql.exec('UPDATE parties SET empty_since = ? WHERE id = ?', t, party.id);
            }
        }
        this.announceState(id, except);
    }

    // ------------------------------------------------------------------ housekeeping

    async ensureAlarm() {
        const at = await this.ctx.storage.getAlarm();
        if (at == null) {
            await this.ctx.storage.setAlarm(Date.now() + SWEEP_EVERY);
        }
    }

    async alarm() {
        const t = Date.now();

        // Connections that stopped pinging (sleep, network loss) count as offline.
        for (const ws of this.ctx.getWebSockets()) {
            const a = ws.deserializeAttachment() || {};
            const last = this.ctx.getWebSocketAutoResponseTimestamp(ws);
            const seen = Math.max(last ? last.getTime() : 0, a.since || 0);
            if (t - seen > STALE_SOCKET) {
                try {
                    ws.close(1001, 'timeout');
                } catch {
                    // ignore
                }
                if (a.player && !this.isOnline(a.player, ws)) {
                    this.wentOffline(a.player, ws);
                }
            }
        }

        for (const inv of this.rows("SELECT * FROM party_invites WHERE status = 'pending' AND expires <= ?", t)) {
            this.setInviteStatus(inv, 'expired');
        }
        this.sql.exec("DELETE FROM party_invites WHERE status != 'pending' AND created < ?", t - 3600 * 1000);

        for (const m of this.rows('SELECT * FROM party_members WHERE offline_since IS NOT NULL AND offline_since < ?', t - OFFLINE_MEMBER_TTL)) {
            if (!this.isOnline(m.player)) this.removeMember(m.party, m.player, 'expired');
        }
        for (const p of this.rows('SELECT id FROM parties WHERE empty_since IS NOT NULL AND empty_since < ?', t - EMPTY_PARTY_TTL)) {
            this.closeParty(p.id, 'expired');
        }
        this.sql.exec('DELETE FROM sessions WHERE expires < ?', t);
        this.sql.exec('DELETE FROM messages WHERE at < ?', t - MESSAGE_TTL);
        this.sql.exec('DELETE FROM challenges WHERE expires < ?', t);
        this.sql.exec('DELETE FROM game_tickets WHERE expires < ?', t);
        this.sql.exec('DELETE FROM quickhacks WHERE at < ?', t - HACK_COOLDOWN);

        const busy =
            this.ctx.getWebSockets().length > 0 ||
            this.row("SELECT 1 AS x FROM party_invites WHERE status = 'pending' LIMIT 1") ||
            this.row('SELECT 1 AS x FROM parties LIMIT 1');
        if (busy) {
            await this.ctx.storage.setAlarm(t + SWEEP_EVERY);
        }
    }
}
