// SPDX-License-Identifier: GPL-3.0-only
'use strict';

const crypto = require('node:crypto');

const CODE_ALPHABET = 'ABCDEFGHJKLMNPQRSTUVWXYZ23456789';
const PRESENCE_STATES = new Set(['online', 'launching', 'playing', 'away']);
const WORLD_ACCESS = new Set(['friends', 'party']);

class PartyError extends Error {
    constructor(status, code, message) {
        super(message);
        this.status = status;
        this.code = code;
    }
}

function randomToken(bytes = 32) {
    return crypto.randomBytes(bytes).toString('hex');
}

function cleanString(value, max) {
    if (typeof value !== 'string') {
        return '';
    }
    // strip control characters, collapse whitespace
    return value.replace(/[\u0000-\u001f\u007f]/g, ' ').replace(/\s+/g, ' ').trim().slice(0, max);
}

function sanitizeInstance(instance) {
    if (!instance || typeof instance !== 'object') {
        return null;
    }
    const out = {
        name: cleanString(instance.name, 64),
        mcVersion: cleanString(instance.mcVersion, 32),
        loader: cleanString(instance.loader, 32),
    };
    if (!out.name && !out.mcVersion) {
        return null;
    }
    return out;
}

function isLoopbackHost(host) {
    const h = host.toLowerCase().replace(/^\[|\]$/g, '');
    return h === 'localhost' || h === '0.0.0.0' || h === '::1' || h.startsWith('127.');
}

function sanitizeServer(server) {
    if (typeof server !== 'string') {
        return null;
    }
    const s = server.trim();
    if (!s || s.length > 255 || !/^[A-Za-z0-9.\-_:[\]]+$/.test(s)) {
        return null;
    }
    const host = s.startsWith('[') ? s.slice(0, s.indexOf(']') + 1) : s.split(':')[0];
    if (isLoopbackHost(host)) {
        return null;
    }
    return s;
}

class PartyState {
    constructor({
        store,
        maxPartySize = 8,
        offlineGraceMs = 15000,
        partyOfflineKickMs = 5 * 60 * 1000,
        inviteTtlMs = 10 * 60 * 1000,
        sessionTtlMs = 7 * 24 * 3600 * 1000,
        connPairTimeoutMs = 30000,
        maxTunnelsPerHost = 16,
        chatBurst = 6,
        chatWindowMs = 10000,
        now = () => Date.now(),
        log = () => {},
    } = {}) {
        this.store = store;
        this.maxPartySize = maxPartySize;
        this.offlineGraceMs = offlineGraceMs;
        this.partyOfflineKickMs = partyOfflineKickMs;
        this.inviteTtlMs = inviteTtlMs;
        this.sessionTtlMs = sessionTtlMs;
        this.connPairTimeoutMs = connPairTimeoutMs;
        this.maxTunnelsPerHost = maxTunnelsPerHost;
        this.chatBurst = chatBurst;
        this.chatWindowMs = chatWindowMs;
        this.now = now;
        this.log = log;
        this.relayInfo = null;

        this.sessions = new Map(); // token -> { userId, created, lastUsed }
        this.streams = new Map(); // userId -> Set<stream>
        this.online = new Set(); // userIds currently online (or in grace period)
        this.presence = new Map(); // userId -> presence
        this.parties = new Map(); // partyId -> party
        this.memberParty = new Map(); // userId -> partyId
        this.invites = new Map(); // inviteId -> invite
        this.worlds = new Map(); // userId -> hosted world
        this.conns = new Map(); // connId -> relay connection
        this.worldDirect = new Map(); // hostId -> { ip, lan, lanPort, publicPort }
        this.offlineTimers = new Map(); // userId -> timeout
        this.kickTimers = new Map(); // userId -> timeout
        this.chatTimes = new Map(); // userId -> number[]

        this.sweeper = setInterval(() => this.sweep(), 30000);
        this.sweeper.unref();
    }

    dispose() {
        clearInterval(this.sweeper);
        for (const t of this.offlineTimers.values()) clearTimeout(t);
        for (const t of this.kickTimers.values()) clearTimeout(t);
        for (const id of [...this.conns.keys()]) this.closeConn(id);
        for (const set of this.streams.values()) {
            for (const s of set) s.close();
        }
        this.streams.clear();
    }

    // ---------------------------------------------------------------- users & sessions

    get users() {
        return this.store.data.users;
    }

    user(id) {
        return this.users[id] || null;
    }

    requireUser(id) {
        const u = this.user(id);
        if (!u) {
            throw new PartyError(404, 'user_not_found', 'Unknown user');
        }
        return u;
    }

    upsertUser({ provider, uuid, name, skinUrl = null, skinModel = 'classic', verified = true }) {
        const id = `${provider}:${uuid}`;
        const existing = this.users[id] || {};
        this.users[id] = {
            ...existing,
            id,
            provider,
            uuid,
            name,
            skinUrl: skinUrl || null,
            skinModel: skinModel === 'slim' ? 'slim' : 'classic',
            verified: !!verified,
            lastSeen: this.now(),
        };
        this.store.scheduleSave();
        return this.users[id];
    }

    createSession(userId) {
        const token = randomToken(32);
        this.sessions.set(token, { userId, created: this.now(), lastUsed: this.now() });
        return token;
    }

    resolveSession(token) {
        if (typeof token !== 'string' || !token) {
            return null;
        }
        const s = this.sessions.get(token);
        if (!s) {
            return null;
        }
        if (this.now() - s.lastUsed > this.sessionTtlMs) {
            this.sessions.delete(token);
            return null;
        }
        s.lastUsed = this.now();
        return s.userId;
    }

    deleteSession(token) {
        this.sessions.delete(token);
    }

    publicProfile(user) {
        if (!user) {
            return null;
        }
        return {
            id: user.id,
            provider: user.provider,
            uuid: user.uuid,
            name: user.name,
            skinUrl: user.skinUrl || null,
            skinModel: user.skinModel || 'classic',
            verified: !!user.verified,
        };
    }

    findUserByName(name, preferredProvider) {
        const lower = String(name || '').trim().toLowerCase();
        if (!lower) {
            return null;
        }
        let match = null;
        for (const u of Object.values(this.users)) {
            if (u.name.toLowerCase() !== lower) {
                continue;
            }
            if (preferredProvider && u.provider === preferredProvider) {
                return u;
            }
            if (!match || (u.verified && !match.verified)) {
                match = u;
            }
        }
        return match;
    }

    resolveTarget(fromUser, { id, name } = {}) {
        let target = null;
        if (typeof id === 'string' && id) {
            target = this.user(id);
        } else if (typeof name === 'string' && name.trim()) {
            target = this.findUserByName(name, fromUser.provider);
        }
        if (!target) {
            throw new PartyError(404, 'user_not_found', `Nobody called "${cleanString(name || id || '', 40)}" has used this party server yet.`);
        }
        if (target.id === fromUser.id) {
            throw new PartyError(400, 'self', "That's you!");
        }
        return target;
    }

    // ---------------------------------------------------------------- streams & online state

    isOnline(userId) {
        return this.online.has(userId);
    }

    sendTo(userId, event, data) {
        const set = this.streams.get(userId);
        if (!set) {
            return;
        }
        for (const s of set) {
            try {
                s.send(event, data);
            } catch (e) {
                this.log(`[stream] send failed: ${e.message}`);
            }
        }
    }

    attachStream(userId, stream) {
        let set = this.streams.get(userId);
        if (!set) {
            set = new Set();
            this.streams.set(userId, set);
        }
        set.add(stream);
        clearTimeout(this.offlineTimers.get(userId));
        this.offlineTimers.delete(userId);
        clearTimeout(this.kickTimers.get(userId));
        this.kickTimers.delete(userId);

        const wasOnline = this.online.has(userId);
        this.online.add(userId);
        const u = this.user(userId);
        if (u) {
            u.lastSeen = this.now();
            this.store.scheduleSave();
        }
        stream.send('snapshot', this.snapshot(userId));
        if (!wasOnline) {
            this.notifyFriendsAndParty(userId);
        }
    }

    detachStream(userId, stream) {
        const set = this.streams.get(userId);
        if (!set) {
            return;
        }
        set.delete(stream);
        if (set.size > 0) {
            return;
        }
        this.streams.delete(userId);
        clearTimeout(this.offlineTimers.get(userId));
        const t = setTimeout(() => this.goOffline(userId), this.offlineGraceMs);
        t.unref();
        this.offlineTimers.set(userId, t);
    }

    goOffline(userId) {
        this.offlineTimers.delete(userId);
        if (this.streams.has(userId) || !this.online.has(userId)) {
            return;
        }
        this.online.delete(userId);
        this.presence.delete(userId);
        this.stopWorld(userId, { notify: false });
        this.notifyFriendsAndParty(userId);
        if (this.memberParty.has(userId)) {
            const t = setTimeout(() => {
                this.kickTimers.delete(userId);
                if (!this.online.has(userId)) {
                    this.leaveParty(userId, { reason: 'offline' });
                }
            }, this.partyOfflineKickMs);
            t.unref();
            this.kickTimers.set(userId, t);
        }
    }

    // ---------------------------------------------------------------- views

    areFriends(a, b) {
        const list = this.store.data.friends[a];
        return Array.isArray(list) && list.includes(b);
    }

    sameParty(a, b) {
        const pa = this.memberParty.get(a);
        return !!pa && pa === this.memberParty.get(b);
    }

    canJoinWorld(guestId, hostId) {
        const w = this.worlds.get(hostId);
        if (!w || guestId === hostId) {
            return false;
        }
        if (this.sameParty(guestId, hostId)) {
            return true;
        }
        return w.access === 'friends' && this.areFriends(hostId, guestId);
    }

    statusFor(viewerId, userId) {
        if (!this.isOnline(userId)) {
            return null;
        }
        const p = this.presence.get(userId);
        const out = p ? { state: p.state, instance: p.instance, since: p.since } : { state: 'online', instance: null, since: null };
        if (p && p.server && (p.shareServer || viewerId === userId || this.sameParty(viewerId, userId))) {
            out.server = p.server;
        }
        const w = this.worlds.get(userId);
        if (w && (viewerId === userId || this.canJoinWorld(viewerId, userId))) {
            out.world = { name: w.name, since: w.since, access: w.access };
        }
        return out;
    }

    personView(viewerId, userId) {
        return { ...this.publicProfile(this.user(userId)), online: this.isOnline(userId), status: this.statusFor(viewerId, userId) };
    }

    friendsView(userId) {
        const ids = this.store.data.friends[userId] || [];
        const friends = ids
            .filter((id) => this.user(id))
            .map((id) => this.personView(userId, id))
            .sort((a, b) => Number(b.online) - Number(a.online) || a.name.localeCompare(b.name));
        const incoming = (this.store.data.requests[userId] || []).map((id) => this.publicProfile(this.user(id))).filter(Boolean);
        const outgoing = [];
        for (const [to, froms] of Object.entries(this.store.data.requests)) {
            if (froms.includes(userId) && this.user(to)) {
                outgoing.push(this.publicProfile(this.user(to)));
            }
        }
        return { friends, incoming, outgoing };
    }

    partyView(viewerId, party) {
        if (!party) {
            return null;
        }
        return {
            id: party.id,
            code: party.code,
            leaderId: party.leaderId,
            open: party.open,
            target: party.target,
            createdAt: party.createdAt,
            maxSize: this.maxPartySize,
            members: party.members.map((id) => ({
                ...this.personView(viewerId, id),
                leader: id === party.leaderId,
                ready: party.ready.has(id),
            })),
        };
    }

    invitesView(userId) {
        const out = [];
        for (const inv of this.invites.values()) {
            if (inv.toId !== userId || !this.parties.has(inv.partyId)) {
                continue;
            }
            const party = this.parties.get(inv.partyId);
            out.push({
                id: inv.id,
                from: this.publicProfile(this.user(inv.fromId)),
                partyId: inv.partyId,
                code: party.code,
                members: party.members.length,
                ts: inv.ts,
            });
        }
        return out.sort((a, b) => b.ts - a.ts);
    }

    snapshot(userId) {
        const party = this.partyOf(userId);
        return {
            me: this.publicProfile(this.user(userId)),
            ...this.friendsView(userId),
            party: this.partyView(userId, party),
            invites: this.invitesView(userId),
            world: this.worlds.get(userId) || null,
            limits: { maxPartySize: this.maxPartySize },
        };
    }

    notifyFriends(userId) {
        for (const fid of this.store.data.friends[userId] || []) {
            if (this.streams.has(fid)) {
                this.sendTo(fid, 'friends', this.friendsView(fid));
            }
        }
    }

    notifyParty(party) {
        if (!party) {
            return;
        }
        for (const id of party.members) {
            this.sendTo(id, 'party', this.partyView(id, party));
        }
    }

    notifyFriendsAndParty(userId) {
        this.notifyFriends(userId);
        this.notifyParty(this.partyOf(userId));
    }

    notice(userId, text, extra = {}) {
        this.sendTo(userId, 'notice', { text, ts: this.now(), ...extra });
    }

    // ---------------------------------------------------------------- friends

    friendList(userId) {
        if (!Array.isArray(this.store.data.friends[userId])) {
            this.store.data.friends[userId] = [];
        }
        return this.store.data.friends[userId];
    }

    removeRequest(toId, fromId) {
        const list = this.store.data.requests[toId];
        if (!list) {
            return false;
        }
        const idx = list.indexOf(fromId);
        if (idx < 0) {
            return false;
        }
        list.splice(idx, 1);
        if (list.length === 0) {
            delete this.store.data.requests[toId];
        }
        return true;
    }

    makeFriends(a, b) {
        const la = this.friendList(a);
        const lb = this.friendList(b);
        if (!la.includes(b)) la.push(b);
        if (!lb.includes(a)) lb.push(a);
        this.removeRequest(a, b);
        this.removeRequest(b, a);
        this.store.scheduleSave();
        this.sendTo(a, 'friends', this.friendsView(a));
        this.sendTo(b, 'friends', this.friendsView(b));
    }

    requestFriend(fromId, args) {
        const from = this.requireUser(fromId);
        const target = this.resolveTarget(from, args);
        if (this.areFriends(fromId, target.id)) {
            throw new PartyError(409, 'already_friends', `You're already friends with ${target.name}.`);
        }
        const theirRequests = this.store.data.requests[fromId] || [];
        if (theirRequests.includes(target.id)) {
            // they already asked us: that's a yes
            this.makeFriends(fromId, target.id);
            this.notice(target.id, `${from.name} accepted your friend request.`, { kind: 'friend_accepted', from: this.publicProfile(from) });
            return { status: 'friends', user: this.publicProfile(target) };
        }
        const list = this.store.data.requests[target.id] || (this.store.data.requests[target.id] = []);
        if (!list.includes(fromId)) {
            list.push(fromId);
            this.store.scheduleSave();
            this.notice(target.id, `${from.name} sent you a friend request.`, { kind: 'friend_request', from: this.publicProfile(from) });
        }
        this.sendTo(target.id, 'friends', this.friendsView(target.id));
        this.sendTo(fromId, 'friends', this.friendsView(fromId));
        return { status: 'requested', user: this.publicProfile(target) };
    }

    acceptFriend(userId, fromId) {
        const list = this.store.data.requests[userId] || [];
        if (!list.includes(fromId)) {
            throw new PartyError(404, 'no_request', 'That friend request no longer exists.');
        }
        this.makeFriends(userId, fromId);
        const me = this.user(userId);
        this.notice(fromId, `${me.name} accepted your friend request.`, { kind: 'friend_accepted', from: this.publicProfile(me) });
    }

    declineFriend(userId, otherId) {
        const a = this.removeRequest(userId, otherId);
        const b = this.removeRequest(otherId, userId);
        if (a || b) {
            this.store.scheduleSave();
        }
        this.sendTo(userId, 'friends', this.friendsView(userId));
        this.sendTo(otherId, 'friends', this.friendsView(otherId));
    }

    removeFriend(userId, otherId) {
        const la = this.friendList(userId);
        const lb = this.friendList(otherId);
        const ia = la.indexOf(otherId);
        if (ia >= 0) la.splice(ia, 1);
        const ib = lb.indexOf(userId);
        if (ib >= 0) lb.splice(ib, 1);
        this.removeRequest(userId, otherId);
        this.removeRequest(otherId, userId);
        this.store.scheduleSave();
        this.sendTo(userId, 'friends', this.friendsView(userId));
        this.sendTo(otherId, 'friends', this.friendsView(otherId));
    }

    // ---------------------------------------------------------------- parties

    partyOf(userId) {
        const pid = this.memberParty.get(userId);
        return pid ? this.parties.get(pid) || null : null;
    }

    requireParty(userId) {
        const p = this.partyOf(userId);
        if (!p) {
            throw new PartyError(409, 'not_in_party', "You're not in a party.");
        }
        return p;
    }

    requireLeader(userId) {
        const p = this.requireParty(userId);
        if (p.leaderId !== userId) {
            throw new PartyError(403, 'not_leader', 'Only the party leader can do that.');
        }
        return p;
    }

    uniqueCode() {
        const used = new Set([...this.parties.values()].map((p) => p.code));
        for (;;) {
            let code = '';
            const bytes = crypto.randomBytes(6);
            for (let i = 0; i < 6; i++) {
                code += CODE_ALPHABET[bytes[i] % CODE_ALPHABET.length];
            }
            if (!used.has(code)) {
                return code;
            }
        }
    }

    createParty(userId) {
        const existing = this.partyOf(userId);
        if (existing) {
            return existing;
        }
        const party = {
            id: randomToken(8),
            code: this.uniqueCode(),
            leaderId: userId,
            members: [userId],
            ready: new Set(),
            open: false,
            target: { instance: null, server: null },
            createdAt: this.now(),
        };
        this.parties.set(party.id, party);
        this.memberParty.set(userId, party.id);
        this.notifyParty(party);
        return party;
    }

    addMember(party, userId) {
        if (party.members.includes(userId)) {
            return;
        }
        if (party.members.length >= this.maxPartySize) {
            throw new PartyError(409, 'party_full', 'That party is full.');
        }
        const current = this.partyOf(userId);
        if (current && current.id !== party.id) {
            this.leaveParty(userId, { reason: 'switched' });
        }
        party.members.push(userId);
        this.memberParty.set(userId, party.id);
        for (const [id, inv] of this.invites) {
            if (inv.toId === userId && inv.partyId === party.id) {
                this.invites.delete(id);
            }
        }
        const u = this.user(userId);
        for (const id of party.members) {
            if (id !== userId) {
                this.notice(id, `${u.name} joined the party.`, { kind: 'party_join', from: this.publicProfile(u) });
            }
        }
        this.notifyParty(party);
        this.sendTo(userId, 'invites', this.invitesView(userId));
        // membership changes who may see each other's server/world
        this.notifyFriends(userId);
    }

    inviteToParty(fromId, args) {
        const from = this.requireUser(fromId);
        const target = this.resolveTarget(from, args);
        const party = this.createParty(fromId);
        if (party.members.includes(target.id)) {
            throw new PartyError(409, 'already_member', `${target.name} is already in your party.`);
        }
        if (party.members.length >= this.maxPartySize) {
            throw new PartyError(409, 'party_full', 'Your party is full.');
        }
        for (const [id, inv] of this.invites) {
            if (inv.toId === target.id && inv.partyId === party.id) {
                this.invites.delete(id);
            }
        }
        const invite = { id: randomToken(8), fromId, toId: target.id, partyId: party.id, ts: this.now() };
        this.invites.set(invite.id, invite);
        this.sendTo(target.id, 'invites', this.invitesView(target.id));
        this.notice(target.id, `${from.name} invited you to their party.`, {
            kind: 'party_invite',
            inviteId: invite.id,
            from: this.publicProfile(from),
        });
        return { invite: { id: invite.id, to: this.publicProfile(target) }, online: this.isOnline(target.id) };
    }

    acceptInvite(userId, inviteId) {
        const inv = this.invites.get(inviteId);
        if (!inv || inv.toId !== userId) {
            throw new PartyError(404, 'no_invite', 'That invite has expired.');
        }
        const party = this.parties.get(inv.partyId);
        this.invites.delete(inviteId);
        if (!party) {
            this.sendTo(userId, 'invites', this.invitesView(userId));
            throw new PartyError(404, 'party_gone', 'That party no longer exists.');
        }
        this.addMember(party, userId);
        return party;
    }

    declineInvite(userId, inviteId) {
        const inv = this.invites.get(inviteId);
        if (!inv || inv.toId !== userId) {
            return;
        }
        this.invites.delete(inviteId);
        this.sendTo(userId, 'invites', this.invitesView(userId));
        const me = this.user(userId);
        this.notice(inv.fromId, `${me.name} declined your party invite.`, { kind: 'party_decline', from: this.publicProfile(me) });
    }

    joinByCode(userId, code) {
        const wanted = String(code || '').trim().toUpperCase();
        const party = [...this.parties.values()].find((p) => p.code === wanted);
        if (!party) {
            throw new PartyError(404, 'party_not_found', 'No party with that code.');
        }
        const invited = [...this.invites.values()].some((i) => i.toId === userId && i.partyId === party.id);
        if (!party.open && !invited && !this.areFriends(party.leaderId, userId)) {
            throw new PartyError(403, 'party_closed', 'That party is invite-only. Ask the leader to invite you or open the party.');
        }
        this.addMember(party, userId);
        return party;
    }

    leaveParty(userId, { reason = 'left' } = {}) {
        const party = this.partyOf(userId);
        if (!party) {
            return;
        }
        party.members = party.members.filter((id) => id !== userId);
        party.ready.delete(userId);
        this.memberParty.delete(userId);
        clearTimeout(this.kickTimers.get(userId));
        this.kickTimers.delete(userId);
        this.sendTo(userId, 'party', null);
        // tunnels into a world that is no longer shared through the party
        for (const [id, c] of this.conns) {
            if ((c.guestId === userId || c.hostId === userId) && !this.canJoinWorld(c.guestId, c.hostId)) {
                this.closeConn(id);
            }
        }
        if (party.members.length === 0) {
            this.parties.delete(party.id);
            for (const [id, inv] of this.invites) {
                if (inv.partyId === party.id) {
                    this.invites.delete(id);
                    this.sendTo(inv.toId, 'invites', this.invitesView(inv.toId));
                }
            }
            this.notifyFriends(userId);
            return;
        }
        if (party.leaderId === userId) {
            party.leaderId = party.members.find((id) => this.isOnline(id)) || party.members[0];
        }
        const u = this.user(userId);
        const text = reason === 'kicked' ? `${u.name} was removed from the party.` : `${u.name} left the party.`;
        for (const id of party.members) {
            this.notice(id, text, { kind: 'party_leave', from: this.publicProfile(u) });
        }
        this.notifyParty(party);
        this.notifyFriends(userId);
    }

    kick(leaderId, targetId) {
        const party = this.requireLeader(leaderId);
        if (!party.members.includes(targetId) || targetId === leaderId) {
            throw new PartyError(404, 'not_member', "They aren't in your party.");
        }
        this.leaveParty(targetId, { reason: 'kicked' });
        this.notice(targetId, 'You were removed from the party.', { kind: 'party_kicked' });
    }

    promote(leaderId, targetId) {
        const party = this.requireLeader(leaderId);
        if (!party.members.includes(targetId)) {
            throw new PartyError(404, 'not_member', "They aren't in your party.");
        }
        party.leaderId = targetId;
        const u = this.user(targetId);
        for (const id of party.members) {
            this.notice(id, `${u.name} is now the party leader.`, { kind: 'party_leader' });
        }
        this.notifyParty(party);
    }

    updatePartySettings(leaderId, { open, target } = {}) {
        const party = this.requireLeader(leaderId);
        if (typeof open === 'boolean') {
            party.open = open;
        }
        if (target !== undefined) {
            party.target = {
                instance: sanitizeInstance(target && target.instance),
                server: sanitizeServer(target && target.server),
            };
        }
        this.notifyParty(party);
        return party;
    }

    setReady(userId, ready) {
        const party = this.requireParty(userId);
        if (ready) {
            party.ready.add(userId);
        } else {
            party.ready.delete(userId);
        }
        this.notifyParty(party);
    }

    chat(userId, text) {
        const party = this.requireParty(userId);
        const clean = cleanString(text, 500);
        if (!clean) {
            throw new PartyError(400, 'empty', 'Message is empty.');
        }
        const t = this.now();
        const times = (this.chatTimes.get(userId) || []).filter((x) => t - x < this.chatWindowMs);
        if (times.length >= this.chatBurst) {
            throw new PartyError(429, 'slow_down', 'Slow down a little!');
        }
        times.push(t);
        this.chatTimes.set(userId, times);
        const msg = { from: this.publicProfile(this.user(userId)), text: clean, ts: t };
        for (const id of party.members) {
            this.sendTo(id, 'chat', msg);
        }
        return msg;
    }

    partyLaunch(leaderId, { instance, server, world } = {}) {
        const party = this.requireLeader(leaderId);
        party.target = { instance: sanitizeInstance(instance), server: sanitizeServer(server) };
        const hostingWorld = !!world && this.worlds.has(leaderId);
        const payload = {
            by: this.publicProfile(this.user(leaderId)),
            instance: party.target.instance,
            server: party.target.server,
            world: hostingWorld ? { hostId: leaderId, name: this.worlds.get(leaderId).name } : null,
            ts: this.now(),
        };
        party.ready.clear();
        let notified = 0;
        for (const id of party.members) {
            if (id !== leaderId) {
                this.sendTo(id, 'party_launch', payload);
                notified++;
            }
        }
        this.notifyParty(party);
        return { notified };
    }

    // ---------------------------------------------------------------- presence

    setPresence(userId, p = {}) {
        const prev = this.presence.get(userId);
        const state = PRESENCE_STATES.has(p.state) ? p.state : 'online';
        const instance = sanitizeInstance(p.instance);
        const server = sanitizeServer(p.server);
        const same = prev && prev.state === state && JSON.stringify(prev.instance) === JSON.stringify(instance) && prev.server === server;
        this.presence.set(userId, {
            state,
            instance,
            server,
            shareServer: p.shareServer !== false,
            since: same ? prev.since : this.now(),
        });
        this.notifyFriendsAndParty(userId);
    }

    // ---------------------------------------------------------------- hosted worlds & tunnels

    hostWorld(userId, { name, access, port, lan, directPort } = {}, ip = null) {
        const u = this.requireUser(userId);
        const prev = this.worlds.get(userId);
        // How guests can reach the world without the relay. Kept apart from the world itself so it never
        // shows up in views: LAN addresses are only handed to a guest behind the same public address,
        // the public address only when the host opted in and mapped a port (UPnP).
        const lanPort = Number.isInteger(port) && port > 0 && port < 65536 ? port : null;
        const addrs = Array.isArray(lan) ? lan.filter((a) => typeof a === 'string' && isPrivateIPv4(a)).slice(0, 4) : [];
        this.worldDirect.set(userId, {
            ip: normalizeIp(ip),
            lan: lanPort ? addrs : [],
            lanPort,
            publicPort: Number.isInteger(directPort) && directPort > 0 && directPort < 65536 ? directPort : null,
        });
        this.worlds.set(userId, {
            name: cleanString(name, 64) || `${u.name}'s world`,
            access: WORLD_ACCESS.has(access) ? access : 'friends',
            port: Number.isInteger(port) && port > 0 && port < 65536 ? port : null,
            since: prev ? prev.since : this.now(),
        });
        this.notifyFriendsAndParty(userId);
        return this.worlds.get(userId);
    }

    stopWorld(userId, { notify = true } = {}) {
        const had = this.worlds.delete(userId);
        this.worldDirect.delete(userId);
        for (const [id, c] of this.conns) {
            if (c.hostId === userId) {
                this.closeConn(id);
            }
        }
        if (had && notify) {
            this.notifyFriendsAndParty(userId);
        }
    }

    /** Direct routes from this guest to the host's world, best first. */
    directRoutes(guestId, hostId, guestIp) {
        const d = this.worldDirect.get(hostId);
        const ip = normalizeIp(guestIp);
        if (!d || !ip) return [];
        const out = [];
        if (d.ip && d.ip === ip && d.lanPort) {
            for (const a of d.lan) out.push({ host: a, port: d.lanPort, kind: 'lan' });
        } else if (d.ip && d.publicPort && isPublicIPv4(d.ip)) {
            out.push({ host: d.ip, port: d.publicPort, kind: 'public' });
        }
        return out;
    }

    directJoined(guestId, connId) {
        const c = this.conns.get(String(connId || ''));
        if (c && c.guestId === guestId && !c.paired) {
            this.closeConn(c.id);
        }
    }

    connectWorld(guestId, hostId, guestIp = null) {
        if (!this.worlds.has(hostId)) {
            throw new PartyError(404, 'no_world', "They aren't hosting a world right now.");
        }
        if (!this.canJoinWorld(guestId, hostId)) {
            throw new PartyError(403, 'world_forbidden', "You're not allowed to join that world.");
        }
        if (!this.isOnline(hostId) || !this.streams.has(hostId)) {
            throw new PartyError(409, 'host_offline', 'The host is offline.');
        }
        let count = 0;
        for (const c of this.conns.values()) {
            if (c.hostId === hostId) count++;
        }
        if (count >= this.maxTunnelsPerHost) {
            throw new PartyError(429, 'too_many_tunnels', 'Too many people are connecting to that world.');
        }
        const conn = {
            id: randomToken(12),
            hostId,
            guestId,
            hostToken: randomToken(16),
            guestToken: randomToken(16),
            created: this.now(),
            host: null,
            guest: null,
            paired: false,
        };
        conn.expireTimer = setTimeout(() => {
            if (!conn.paired) {
                this.closeConn(conn.id);
            }
        }, this.connPairTimeoutMs);
        conn.expireTimer.unref();
        this.conns.set(conn.id, conn);
        this.sendTo(hostId, 'world_connect', {
            connId: conn.id,
            token: conn.hostToken,
            guest: this.publicProfile(this.user(guestId)),
            relay: this.relayInfo,
        });
        return { connId: conn.id, token: conn.guestToken, relay: this.relayInfo, direct: this.directRoutes(guestId, hostId, guestIp) };
    }

    closeConn(connId) {
        const c = this.conns.get(connId);
        if (!c) {
            return;
        }
        this.conns.delete(connId);
        clearTimeout(c.expireTimer);
        if (c.host) c.host.destroy();
        if (c.guest) c.guest.destroy();
    }

    // ---------------------------------------------------------------- housekeeping

    sweep() {
        const t = this.now();
        for (const [id, inv] of this.invites) {
            if (t - inv.ts > this.inviteTtlMs) {
                this.invites.delete(id);
                this.sendTo(inv.toId, 'invites', this.invitesView(inv.toId));
            }
        }
        for (const [token, s] of this.sessions) {
            if (t - s.lastUsed > this.sessionTtlMs) {
                this.sessions.delete(token);
            }
        }
        for (const [userId, times] of this.chatTimes) {
            if (!times.some((x) => t - x < this.chatWindowMs)) {
                this.chatTimes.delete(userId);
            }
        }
    }
}

function normalizeIp(ip) {
    if (typeof ip !== 'string') return null;
    const v = ip.trim().replace(/^::ffff:/i, '');
    return /^\d{1,3}(\.\d{1,3}){3}$/.test(v) ? v : v || null;
}

function ipv4Parts(a) {
    const m = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/.exec(String(a));
    if (!m) return null;
    const p = m.slice(1).map(Number);
    return p.every((x) => x <= 255) ? p : null;
}

function isPrivateIPv4(a) {
    const p = ipv4Parts(a);
    if (!p) return false;
    return p[0] === 10 || (p[0] === 172 && p[1] >= 16 && p[1] <= 31) || (p[0] === 192 && p[1] === 168);
}

function isPublicIPv4(a) {
    const p = ipv4Parts(a);
    if (!p) return false;
    if (isPrivateIPv4(a) || p[0] === 127 || p[0] === 0 || p[0] >= 224) return false;
    if (p[0] === 100 && p[1] >= 64 && p[1] <= 127) return false; // carrier-grade NAT
    if (p[0] === 169 && p[1] === 254) return false;
    return true;
}

module.exports = { PartyState, PartyError, sanitizeServer, sanitizeInstance, cleanString, randomToken, isPrivateIPv4, isPublicIPv4 };
