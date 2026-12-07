// SPDX-License-Identifier: GPL-3.0-only
'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const { PartyState, sanitizeServer } = require('../src/state');
const { JsonStore } = require('../src/store');

function setup(opts = {}) {
    const state = new PartyState({ store: new JsonStore(null), offlineGraceMs: 10, partyOfflineKickMs: 20, ...opts });
    const inbox = new Map();
    function connect(name, provider = 'elyby') {
        const uuid = Buffer.from(name.padEnd(16, '_')).toString('hex').slice(0, 32);
        const user = state.upsertUser({ provider, uuid, name });
        const box = [];
        inbox.set(user.id, box);
        const stream = { send: (event, data) => box.push({ event, data }), close() {} };
        state.attachStream(user.id, stream);
        return { id: user.id, box, stream, last: (ev) => [...box].reverse().find((e) => e.event === ev) };
    }
    return { state, connect };
}

test('friend requests become friendships when both sides ask', (t) => {
    const { state, connect } = setup();
    t.after(() => state.dispose());
    const a = connect('Alice');
    const b = connect('Bob');

    const r1 = state.requestFriend(a.id, { name: 'bob' });
    assert.equal(r1.status, 'requested');
    assert.equal(b.last('friends').data.incoming[0].name, 'Alice');
    assert.equal(a.last('friends').data.outgoing[0].name, 'Bob');

    const r2 = state.requestFriend(b.id, { name: 'Alice' });
    assert.equal(r2.status, 'friends');
    assert.ok(state.areFriends(a.id, b.id) && state.areFriends(b.id, a.id));
    assert.equal(a.last('friends').data.friends[0].name, 'Bob');
    assert.equal(a.last('friends').data.friends[0].online, true);

    assert.throws(() => state.requestFriend(a.id, { name: 'Bob' }), /already friends/);
    assert.throws(() => state.requestFriend(a.id, { name: 'Nobody' }), /Nobody/);
    assert.throws(() => state.requestFriend(a.id, { name: 'Alice' }), /you/);

    state.removeFriend(b.id, a.id);
    assert.equal(state.areFriends(a.id, b.id), false);
});

test('party lifecycle: invite, accept, chat, promote, leave', (t) => {
    const { state, connect } = setup();
    t.after(() => state.dispose());
    const a = connect('Alice');
    const b = connect('Bob');
    const c = connect('Carol');

    const { invite } = state.inviteToParty(a.id, { name: 'Bob' });
    const party = state.partyOf(a.id);
    assert.equal(party.leaderId, a.id);
    assert.equal(b.last('invites').data[0].from.name, 'Alice');

    state.acceptInvite(b.id, invite.id);
    assert.deepEqual(state.partyOf(b.id).members, [a.id, b.id]);
    assert.equal(b.last('party').data.members.length, 2);

    // closed party, not a friend, no invite -> refused
    assert.throws(() => state.joinByCode(c.id, party.code), /invite-only/);
    state.updatePartySettings(a.id, { open: true });
    state.joinByCode(c.id, party.code.toLowerCase());
    assert.equal(state.partyOf(c.id).members.length, 3);

    state.chat(b.id, '  hello   world ');
    assert.equal(c.last('chat').data.text, 'hello world');
    assert.equal(c.last('chat').data.from.name, 'Bob');

    assert.throws(() => state.kick(b.id, c.id), /leader/);
    state.promote(a.id, b.id);
    assert.equal(party.leaderId, b.id);

    state.leaveParty(b.id);
    assert.equal(party.leaderId, a.id, 'leadership passes to the next member');
    assert.equal(b.last('party').data, null);

    state.kick(a.id, c.id);
    assert.equal(state.partyOf(c.id), null);
    state.leaveParty(a.id);
    assert.equal(state.parties.size, 0);
});

test('party launch reaches the other members only', (t) => {
    const { state, connect } = setup();
    t.after(() => state.dispose());
    const a = connect('Alice');
    const b = connect('Bob');
    const { invite } = state.inviteToParty(a.id, { id: b.id });
    state.acceptInvite(b.id, invite.id);
    const res = state.partyLaunch(a.id, { instance: { name: 'Fabric 1.21', mcVersion: '1.21.1', loader: 'Fabric' }, server: 'play.example.net' });
    assert.equal(res.notified, 1);
    const evt = b.last('party_launch').data;
    assert.equal(evt.server, 'play.example.net');
    assert.equal(evt.instance.mcVersion, '1.21.1');
    assert.equal(a.last('party_launch'), undefined);
    assert.throws(() => state.partyLaunch(b.id, {}), /leader/);
});

test('chat is rate limited', (t) => {
    const { state, connect } = setup({ chatBurst: 3 });
    t.after(() => state.dispose());
    const a = connect('Alice');
    state.createParty(a.id);
    state.chat(a.id, '1');
    state.chat(a.id, '2');
    state.chat(a.id, '3');
    assert.throws(() => state.chat(a.id, '4'), /Slow down/);
});

test('presence privacy: server address only for friends when shared, always for party', (t) => {
    const { state, connect } = setup();
    t.after(() => state.dispose());
    const a = connect('Alice');
    const b = connect('Bob');
    const c = connect('Carol');
    state.makeFriends(a.id, b.id);
    state.makeFriends(a.id, c.id);
    state.setPresence(a.id, { state: 'playing', instance: { name: 'Vanilla' }, server: 'mc.example.org:25565', shareServer: false });
    assert.equal(b.last('friends').data.friends[0].status.server, undefined);
    assert.equal(b.last('friends').data.friends[0].status.state, 'playing');

    const { invite } = state.inviteToParty(a.id, { id: c.id });
    state.acceptInvite(c.id, invite.id);
    const view = state.partyView(c.id, state.partyOf(c.id));
    assert.equal(view.members.find((m) => m.id === a.id).status.server, 'mc.example.org:25565');

    state.setPresence(a.id, { state: 'playing', server: 'mc.example.org', shareServer: true });
    assert.equal(b.last('friends').data.friends[0].status.server, 'mc.example.org');
    state.setPresence(a.id, { state: 'playing', server: '127.0.0.1:5555' });
    assert.equal(state.presence.get(a.id).server, null, 'loopback addresses are never shared');
});

test('world hosting permissions', (t) => {
    const { state, connect } = setup();
    t.after(() => state.dispose());
    const host = connect('Host');
    const friend = connect('Friend');
    const stranger = connect('Stranger');
    state.makeFriends(host.id, friend.id);
    state.relayInfo = { enabled: true, host: null, port: 1 };

    assert.throws(() => state.connectWorld(friend.id, host.id), /aren't hosting/);
    state.hostWorld(host.id, { name: 'Survival', access: 'friends', port: 54321 });
    assert.equal(friend.last('friends').data.friends[0].status.world.name, 'Survival');

    const conn = state.connectWorld(friend.id, host.id);
    assert.ok(conn.connId && conn.token);
    const hostEvt = host.last('world_connect').data;
    assert.equal(hostEvt.connId, conn.connId);
    assert.notEqual(hostEvt.token, conn.token);
    assert.throws(() => state.connectWorld(stranger.id, host.id), /not allowed/);

    state.hostWorld(host.id, { name: 'Survival', access: 'party' });
    assert.throws(() => state.connectWorld(friend.id, host.id), /not allowed/);
    const { invite } = state.inviteToParty(host.id, { id: stranger.id });
    state.acceptInvite(stranger.id, invite.id);
    assert.ok(state.connectWorld(stranger.id, host.id).connId);

    state.stopWorld(host.id);
    assert.equal(state.conns.size, 0);
});

test('going offline clears presence and eventually leaves the party', async (t) => {
    const { state, connect } = setup();
    t.after(() => state.dispose());
    const a = connect('Alice');
    const b = connect('Bob');
    const { invite } = state.inviteToParty(a.id, { id: b.id });
    state.acceptInvite(b.id, invite.id);
    state.setPresence(b.id, { state: 'playing' });
    state.detachStream(b.id, b.stream);
    await new Promise((r) => setTimeout(r, 15));
    assert.equal(state.isOnline(b.id), false);
    assert.equal(state.presence.has(b.id), false);
    assert.equal(a.last('party').data.members.find((m) => m.id === b.id).online, false);
    await new Promise((r) => setTimeout(r, 30));
    assert.equal(state.partyOf(b.id), null);
    assert.equal(state.partyOf(a.id).members.length, 1);
});

test('sanitizeServer', () => {
    assert.equal(sanitizeServer('play.example.com:25565'), 'play.example.com:25565');
    assert.equal(sanitizeServer('[2001:db8::1]:25565'), '[2001:db8::1]:25565');
    assert.equal(sanitizeServer('localhost'), null);
    assert.equal(sanitizeServer('evil host'), null);
    assert.equal(sanitizeServer(42), null);
});

test('direct routes: LAN only behind the same address, public only when mapped', (t) => {
    const { state, connect } = setup();
    t.after(() => state.dispose());
    const host = connect('Host');
    const friend = connect('Friend');
    state.requestFriend(host.id, { name: 'Friend' });
    state.requestFriend(friend.id, { name: 'Host' });

    state.hostWorld(host.id, { name: 'W', access: 'friends', port: 50000, lan: ['192.168.1.20', '8.8.8.8', 'bad'] }, '::ffff:81.2.3.4');
    // same public address: LAN route, public addresses never offered as LAN
    let c = state.connectWorld(friend.id, host.id, '81.2.3.4');
    assert.deepEqual(c.direct, [{ host: '192.168.1.20', port: 50000, kind: 'lan' }]);
    // elsewhere and no port mapped: relay only, and the host's addresses are not shared
    c = state.connectWorld(friend.id, host.id, '90.1.1.1');
    assert.deepEqual(c.direct, []);

    state.hostWorld(host.id, { name: 'W', access: 'friends', port: 50000, lan: ['192.168.1.20'], directPort: 41000 }, '81.2.3.4');
    c = state.connectWorld(friend.id, host.id, '90.1.1.1');
    assert.deepEqual(c.direct, [{ host: '81.2.3.4', port: 41000, kind: 'public' }]);

    // the guest went direct: the unused relay connection is dropped
    assert.ok(state.conns.has(c.connId));
    state.directJoined(friend.id, c.connId);
    assert.ok(!state.conns.has(c.connId));

    // never shown in views
    assert.equal(JSON.stringify(state.snapshot(friend.id)).includes('192.168'), false);
    assert.equal(JSON.stringify(state.snapshot(host.id)).includes('41000'), false);

    state.stopWorld(host.id);
    assert.equal(state.worldDirect.has(host.id), false);
});
