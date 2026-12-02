// SPDX-License-Identifier: GPL-3.0-only
'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const net = require('node:net');
const { startServer } = require('../src/index');
const { buildProviders } = require('../src/auth');
const { JsonStore } = require('../src/store');
const { startMockSessionServer, openEvents } = require('./helpers');

async function boot(t, extra = {}) {
    const session = await startMockSessionServer();
    const config = {
        host: '127.0.0.1',
        port: 0,
        relayPort: 0,
        relayEnabled: true,
        publicRelayHost: '',
        publicRelayPort: 0,
        serverName: 'Test',
        allowOffline: true,
        maxPartySize: 4,
        maxTunnelsPerHost: 4,
        trustProxy: false,
        offlineGraceMs: 50,
        providers: buildProviders({ test: { name: 'Test Auth', hasJoined: `${session.base}/hasJoined` } }, ['test']),
        ...extra,
    };
    const srv = await startServer(config, { log: () => {}, store: new JsonStore(null) });
    const base = `http://127.0.0.1:${srv.httpPort}`;
    t.after(async () => {
        await srv.close();
        await session.close();
    });
    return { srv, base, session };
}

async function api(base, path, token, body) {
    const res = await fetch(base + path, {
        method: body === undefined ? 'GET' : 'POST',
        headers: { 'Content-Type': 'application/json', ...(token ? { Authorization: `Bearer ${token}` } : {}) },
        body: body === undefined ? undefined : JSON.stringify(body),
    });
    const text = await res.text();
    return { status: res.status, body: text ? JSON.parse(text) : null };
}

/** Full launcher-side sign in: challenge -> session/join -> verify. */
async function signIn(base, session, name, uuid) {
    const accessToken = `tok-${name}`;
    session.addAccount(name, uuid, accessToken);
    const ch = await api(base, '/api/v1/auth/challenge', null, {});
    assert.equal(ch.status, 200);
    const join = await fetch(`${session.base}/join`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ accessToken, selectedProfile: uuid, serverId: ch.body.serverId }),
    });
    assert.equal(join.status, 204);
    const v = await api(base, '/api/v1/auth/verify', null, { challengeId: ch.body.challengeId, provider: 'test', username: name });
    assert.equal(v.status, 200, JSON.stringify(v.body));
    return v.body;
}

test('info endpoint describes providers and relay', async (t) => {
    const { base, srv } = await boot(t);
    const info = await api(base, '/api/v1/info');
    assert.equal(info.status, 200);
    assert.deepEqual(info.body.providers.map((p) => p.id), ['test']);
    assert.equal(info.body.relay.enabled, true);
    assert.equal(info.body.relay.port, srv.relayPort);
});

test('verification rejects people who did not join', async (t) => {
    const { base, session } = await boot(t);
    session.addAccount('Steve', 'a'.repeat(32), 'tok');
    const ch = await api(base, '/api/v1/auth/challenge', null, {});
    const v = await api(base, '/api/v1/auth/verify', null, { challengeId: ch.body.challengeId, provider: 'test', username: 'Steve' });
    assert.equal(v.status, 401);
    const again = await api(base, '/api/v1/auth/verify', null, { challengeId: ch.body.challengeId, provider: 'test', username: 'Steve' });
    assert.equal(again.status, 400, 'challenges are single use');
    const unauth = await api(base, '/api/v1/state', 'nope');
    assert.equal(unauth.status, 401);
});

test('two players befriend, party up, chat, launch together and tunnel into a hosted world', async (t) => {
    const { base, session, srv } = await boot(t);
    const alice = await signIn(base, session, 'Alice', '1'.repeat(32));
    const bob = await signIn(base, session, 'Bob', '2'.repeat(32));
    assert.equal(alice.me.id, `test:${'1'.repeat(32)}`);
    assert.equal(alice.me.skinUrl, 'http://skins.test/Alice.png');

    const ea = openEvents(`${base}/api/v1/events`, alice.token);
    const eb = openEvents(`${base}/api/v1/events`, bob.token);
    t.after(() => {
        ea.close();
        eb.close();
    });
    await ea.ready;
    await eb.ready;
    await ea.waitFor('snapshot');
    await eb.waitFor('snapshot');

    // friends
    assert.equal((await api(base, '/api/v1/friends/request', alice.token, { name: 'bob' })).status, 200);
    const req = await eb.waitFor('friends', (d) => d.incoming.length === 1);
    assert.equal(req.data.incoming[0].name, 'Alice');
    assert.equal((await api(base, '/api/v1/friends/accept', bob.token, { id: alice.me.id })).status, 200);
    await ea.waitFor('friends', (d) => d.friends.some((f) => f.name === 'Bob' && f.online));

    // party
    const inv = await api(base, '/api/v1/party/invite', alice.token, { id: bob.me.id });
    assert.equal(inv.status, 200);
    const invites = await eb.waitFor('invites', (d) => d.length === 1);
    const joined = await api(base, '/api/v1/party/accept', bob.token, { inviteId: invites.data[0].id });
    assert.equal(joined.status, 200);
    assert.equal(joined.body.members.length, 2);
    await ea.waitFor('party', (d) => d && d.members.length === 2);

    // chat
    await api(base, '/api/v1/party/chat', bob.token, { text: 'ready?' });
    const chat = await ea.waitFor('chat');
    assert.equal(chat.data.text, 'ready?');

    // presence is visible to party members
    await api(base, '/api/v1/presence', alice.token, { state: 'playing', instance: { name: 'Pack', mcVersion: '1.21.1', loader: 'Fabric' }, server: 'mc.example.net' });
    await eb.waitFor('party', (d) => d && d.members.some((m) => m.name === 'Alice' && m.status && m.status.server === 'mc.example.net'));

    // launch together
    const launch = await api(base, '/api/v1/party/launch', alice.token, { instance: { name: 'Pack', mcVersion: '1.21.1', loader: 'Fabric' }, server: 'mc.example.net' });
    assert.equal(launch.body.notified, 1);
    const pl = await eb.waitFor('party_launch');
    assert.equal(pl.data.by.name, 'Alice');
    assert.equal(pl.data.server, 'mc.example.net');

    // world hosting through the relay: Alice runs a fake "LAN world" echo server
    const lan = net.createServer((s) => s.pipe(s));
    await new Promise((r) => lan.listen(0, '127.0.0.1', r));
    t.after(() => lan.close());
    await api(base, '/api/v1/world/host', alice.token, { name: 'Alice world', port: lan.address().port, access: 'friends' });
    await eb.waitFor('party', (d) => d && d.members.some((m) => m.status && m.status.world && m.status.world.name === 'Alice world'));

    const conn = await api(base, '/api/v1/world/connect', bob.token, { hostId: alice.me.id });
    assert.equal(conn.status, 200, JSON.stringify(conn.body));
    const wc = await ea.waitFor('world_connect');
    assert.equal(wc.data.connId, conn.body.connId);
    assert.equal(wc.data.guest.name, 'Bob');

    const relayPort = srv.relayPort;
    // host side: relay <-> local LAN server
    const hostSock = net.connect(relayPort, '127.0.0.1');
    hostSock.write(`MCPARTY1 ${wc.data.connId} ${wc.data.token}\n`);
    // guest side
    const guestSock = net.connect(relayPort, '127.0.0.1');
    guestSock.write(`MCPARTY1 ${conn.body.connId} ${conn.body.token}\n`);

    const readLine = (sock) =>
        new Promise((resolve) => {
            let buf = '';
            const on = (c) => {
                buf += c.toString();
                const i = buf.indexOf('\n');
                if (i >= 0) {
                    sock.off('data', on);
                    resolve({ line: buf.slice(0, i), rest: buf.slice(i + 1) });
                }
            };
            sock.on('data', on);
        });
    const [h, g] = await Promise.all([readLine(hostSock), readLine(guestSock)]);
    assert.equal(h.line, 'OK');
    assert.equal(g.line, 'OK');

    // wire the host side to the LAN server like the launcher does
    const local = net.connect(lan.address().port, '127.0.0.1');
    hostSock.pipe(local);
    local.pipe(hostSock);

    const echoed = new Promise((resolve) => {
        let got = '';
        guestSock.on('data', (c) => {
            got += c.toString();
            if (got.includes('hello minecraft')) resolve(got);
        });
    });
    guestSock.write('hello minecraft');
    assert.match(await echoed, /hello minecraft/);
    guestSock.destroy();
    hostSock.destroy();
    local.destroy();

    // a wrong token is refused
    const bad = net.connect(relayPort, '127.0.0.1');
    bad.write(`MCPARTY1 ${conn.body.connId} wrong\n`);
    const refused = await readLine(bad);
    assert.match(refused.line, /^ERR/);
    bad.destroy();
});

test('offline accounts only when allowed', async (t) => {
    const { base } = await boot(t, { allowOffline: false });
    const r = await api(base, '/api/v1/auth/offline', null, { username: 'Steve' });
    assert.equal(r.status, 403);
});

test('offline accounts work when enabled and are marked unverified', async (t) => {
    const { base } = await boot(t);
    const r = await api(base, '/api/v1/auth/offline', null, { username: 'Steve' });
    assert.equal(r.status, 200);
    assert.equal(r.body.me.verified, false);
    assert.equal(r.body.me.id, 'offline:5627dd98e6be3c21b8a8e92344183641');
    const bad = await api(base, '/api/v1/auth/offline', null, { username: 'not valid!' });
    assert.equal(bad.status, 400);
});
