// SPDX-License-Identifier: GPL-3.0-only
// End-to-end test: starts `wrangler dev` with offline sign-in allowed and plays through the party flows.
import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { generateKeyPairSync, sign } from 'node:crypto';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { premiumHash, PROVIDERS, verifyHasJoined } from '../src/auth.js';
import { mojangKeys, signInText, verifyProof } from '../src/mojang.js';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const PORT = 8790 + Math.floor(Math.random() * 100);
const BASE = process.env.PARTY_TEST_URL || `http://127.0.0.1:${PORT}`;
const CODE = 'BRTHRHD-TEST-TEST-TEST-TEST';
// stands in for Mojang
const rsa = (bits) => generateKeyPairSync('rsa', { modulusLength: bits });
const spki = (pair) => pair.publicKey.export({ type: 'spki', format: 'der' }).toString('base64');
const MOJANG = { certificates: rsa(2048), profiles: rsa(2048) };
const MOJANG_KEYS = JSON.stringify({ playerCertificateKeys: [{ publicKey: spki(MOJANG.certificates) }], profilePropertyKeys: [{ publicKey: spki(MOJANG.profiles) }] });
let proc;
let stateDir;

before(async () => {
    if (process.env.PARTY_TEST_URL) return;
    stateDir = mkdtempSync(join(tmpdir(), 'party-test-'));
    proc = spawn(
        'npx',
        ['wrangler', 'dev', 'test/worker.js', '--port', String(PORT), '--ip', '127.0.0.1', '--var', 'ALLOW_OFFLINE:true', '--var', `PREMIUM_CODES:${await premiumHash(CODE)}`, '--var', `MOJANG_KEYS:${MOJANG_KEYS}`, '--persist-to', stateDir, '--log-level', 'warn'],
        { cwd: root, detached: true, stdio: ['ignore', 'pipe', 'pipe'], env: { ...process.env, NO_PROXY: '127.0.0.1,localhost', WRANGLER_SEND_METRICS: 'false' } },
    );
    proc.stderr.on('data', (d) => process.env.DEBUG && process.stderr.write(d));
    for (let i = 0; i < 120; i++) {
        try {
            const r = await fetch(`${BASE}/v1/info`);
            if (r.ok) return;
        } catch {
            // not up yet
        }
        await new Promise((r) => setTimeout(r, 500));
    }
    throw new Error('wrangler dev did not start');
});

after(() => {
    if (proc) {
        try {
            process.kill(-proc.pid, 'SIGTERM');
        } catch {
            proc.kill('SIGTERM');
        }
    }
    if (stateDir) rmSync(stateDir, { recursive: true, force: true });
});

async function api(token, method, path, body) {
    const res = await fetch(BASE + path, {
        method,
        headers: { 'Content-Type': 'application/json', ...(token ? { Authorization: `Bearer ${token}` } : {}) },
        body: body === undefined ? undefined : JSON.stringify(body),
    });
    const text = await res.text();
    return { status: res.status, body: text ? JSON.parse(text) : null };
}

/** A signed-in player with a live connection that records packets. */
async function player(name) {
    const r = await api(null, 'POST', '/v1/auth/offline', { username: name });
    assert.equal(r.status, 200, JSON.stringify(r.body));
    const p = { name, token: r.body.token, id: r.body.player.id, packets: [], waiters: [] };
    p.ws = new WebSocket(`${BASE.replace('http', 'ws')}/v1/ws?token=${p.token}`);
    p.ws.onmessage = (e) => {
        if (e.data === 'pong') return;
        const packet = JSON.parse(e.data);
        p.packets.push(packet);
        p.waiters = p.waiters.filter((w) => !w(packet));
    };
    p.next = (type, pred = () => true, ms = 5000) => {
        const found = p.packets.findIndex((x) => x.type === type && pred(x));
        if (found >= 0) return Promise.resolve(p.packets.splice(found, 1)[0]);
        return new Promise((resolve, reject) => {
            const timer = setTimeout(() => reject(new Error(`${name}: no ${type} packet`)), ms);
            p.waiters.push((x) => {
                if (x.type === type && pred(x)) {
                    p.packets.splice(p.packets.indexOf(x), 1);
                    clearTimeout(timer);
                    resolve(x);
                    return true;
                }
                return false;
            });
        });
    };
    p.call = (method, path, body) => api(p.token, method, path, body);
    const hello = await p.next('Hello');
    assert.equal(hello.me.name, name);
    return p;
}

async function befriend(a, b) {
    const r = await a.call('POST', '/v1/friends/requests', { name: b.name });
    assert.equal(r.status, 200, JSON.stringify(r.body));
    await b.next('FriendRequestReceived', (x) => x.player.id === a.id);
    const acc = await b.call('POST', `/v1/friends/requests/${encodeURIComponent(a.id)}/accept`);
    assert.equal(acc.status, 200);
    await a.next('FriendAdded', (x) => x.player.id === b.id);
}

test('info is public, everything else needs a sign-in', async () => {
    const info = await api(null, 'GET', '/v1/info');
    assert.equal(info.body.service, 'brthrhd-party');
    assert.equal(info.body.max_party_size, 8);
    assert.equal((await api(null, 'GET', '/v1/party')).status, 401);
    assert.equal((await api('nope', 'GET', '/v1/party')).status, 401);
});

test('friends, invites, leader, kick, leave and disband', async () => {
    const alice = await player('Alice');
    const bob = await player('Bob');
    const carol = await player('Carol');

    // Not friends yet: can't invite.
    let r = await alice.call('POST', '/v1/party/invites', { player: bob.id });
    assert.equal(r.status, 403);
    // That auto-created a party for Alice.
    assert.equal((await alice.call('GET', '/v1/party')).status, 200);
    await alice.call('DELETE', '/v1/party');
    assert.equal((await alice.call('GET', '/v1/party')).status, 204);

    await befriend(alice, bob);
    await befriend(alice, carol);
    await befriend(bob, carol);

    // Friend list shows Bob online.
    const fl = await alice.call('GET', '/v1/friends');
    assert.ok(fl.body.friends.find((f) => f.id === bob.id && f.online));

    // Create, invite, accept.
    r = await alice.call('POST', '/v1/party');
    assert.equal(r.status, 200);
    assert.equal(r.body.leader, alice.id);
    r = await alice.call('POST', '/v1/party/invites', { player: bob.id });
    assert.equal(r.status, 200);
    const inv = (await bob.next('PartyInviteReceived')).invite;
    assert.equal(inv.sender, alice.id);
    assert.equal(inv.party_size, 1);
    assert.equal((await bob.call('GET', '/v1/party/invites/incoming')).body.length, 1);
    assert.equal((await alice.call('GET', '/v1/party/invites/outgoing')).body.length, 1);
    r = await bob.call('POST', `/v1/party/invites/${inv.id}/accept`, { leave_current: false });
    assert.equal(r.status, 200);
    assert.equal(r.body.members.length, 2);
    const upd = await alice.next('PartyUpdated', (x) => x.party.members.length === 2);
    assert.ok(upd.party.members.every((m) => m.online));

    // Presence reaches the party.
    await bob.call('PUT', '/v1/presence', { location: { kind: 'server', display: 'Hypixel', server: 'mc.hypixel.net' }, instance: { name: 'Pack', mc_version: '1.21.1', loader: 'Fabric' } });
    const st = await alice.next('PartyMemberStateChanged', (x) => x.player === bob.id);
    assert.equal(st.state.location.kind, 'server');
    assert.equal(st.state.location.server, 'mc.hypixel.net');

    // Members may invite by default; Carol is in her own party and must choose to leave it.
    await carol.call('POST', '/v1/party');
    r = await bob.call('POST', '/v1/party/invites', { player: carol.id });
    assert.equal(r.status, 200);
    const inv2 = (await carol.next('PartyInviteReceived')).invite;
    r = await carol.call('POST', `/v1/party/invites/${inv2.id}/accept`, { leave_current: false });
    assert.equal(r.status, 409);
    assert.equal(r.body.error, 'in_party');
    r = await carol.call('POST', `/v1/party/invites/${inv2.id}/accept`, { leave_current: true });
    assert.equal(r.status, 200);
    assert.equal(r.body.members.length, 3);

    // Leader-only invites.
    r = await alice.call('PATCH', '/v1/party/settings', { invite_policy: 'leader' });
    assert.equal(r.body.settings.invite_policy, 'leader');
    r = await bob.call('POST', '/v1/party/invites', { player: carol.id });
    assert.equal(r.status, 403);

    // Transfer leadership, then the new leader kicks Carol.
    r = await bob.call('POST', '/v1/party/leader', { player: bob.id });
    assert.equal(r.status, 403);
    r = await alice.call('POST', '/v1/party/leader', { player: bob.id });
    assert.equal(r.body.leader, bob.id);
    r = await bob.call('DELETE', `/v1/party/members/${encodeURIComponent(carol.id)}`);
    assert.equal(r.status, 204);
    const left = await carol.next('PartyLeft', (x) => x.reason === 'kicked');
    assert.ok(left);

    // Chat.
    await alice.call('POST', '/v1/party/chat', { text: 'gg' });
    assert.equal((await bob.next('PartyChat')).text, 'gg');

    // Leader leaves: leadership passes to Alice.
    r = await bob.call('POST', '/v1/party/leave');
    assert.equal(r.status, 204);
    const after = await alice.next('PartyUpdated', (x) => x.party.members.length === 1);
    assert.equal(after.party.leader, alice.id);

    // Cancel an invite, then disband.
    r = await alice.call('POST', '/v1/party/invites', { player: bob.id });
    const inv3 = (await bob.next('PartyInviteReceived')).invite;
    r = await alice.call('DELETE', `/v1/party/invites/${inv3.id}`);
    assert.equal(r.status, 204);
    assert.equal((await bob.next('PartyInviteUpdated', (x) => x.invite_id === inv3.id)).status, 'cancelled');
    r = await alice.call('DELETE', '/v1/party');
    assert.equal(r.status, 204);
    assert.equal((await alice.call('GET', '/v1/party')).status, 204);

    // Carol is a friend outside the party: a private server address stays hidden from her.
    await alice.call('PUT', '/v1/presence', { location: { kind: 'server', display: 'secret.example', server: 'secret.example' }, share_server: false });
    const hidden = await carol.next('FriendStateChanged', (x) => x.player.id === alice.id && x.player.state?.location.kind === 'server');
    assert.equal(hidden.player.state.location.server, undefined);
    assert.equal(hidden.player.state.location.display, null);

    // Going offline is seen by friends.
    bob.ws.close();
    const off = await alice.next('FriendStateChanged', (x) => x.player.id === bob.id && !x.player.online);
    assert.equal(off.player.state, null);

    // Unfriend.
    r = await alice.call('DELETE', `/v1/friends/${encodeURIComponent(carol.id)}`);
    assert.equal(r.status, 204);
    assert.ok(await carol.next('FriendRemoved', (x) => x.player === alice.id));
    alice.ws.close();
    carol.ws.close();
});

test('world sharing goes through the relay', async () => {
    const host = await player('Host');
    const guest = await player('Guest');
    const stranger = await player('Stranger');
    await befriend(host, guest);

    await host.call('PUT', '/v1/presence', { location: { kind: 'singleplayer' }, world: { name: 'My World', lan: ['192.168.1.5'], lan_port: 51234 } });
    const seen = await guest.next('FriendStateChanged', (x) => x.player.id === host.id && x.player.state?.world);
    assert.equal(seen.player.state.location.kind, 'hosted_world');
    assert.equal(seen.player.state.world.name, 'My World');
    assert.equal(seen.player.state.world.lan, undefined, 'network details stay private');

    assert.equal((await stranger.call('POST', `/v1/worlds/${encodeURIComponent(host.id)}/connect`)).status, 403);
    const r = await guest.call('POST', `/v1/worlds/${encodeURIComponent(host.id)}/connect`);
    assert.equal(r.status, 200, JSON.stringify(r.body));
    const ticket = await host.next('WorldConnect');
    assert.equal(ticket.conn, r.body.conn);
    assert.equal(ticket.guest.name, 'Guest');

    const wsUrl = (role, secret) => `${BASE.replace('http', 'ws')}/v1/relay/${r.body.conn}?role=${role}&secret=${secret}`;
    const open = (url) =>
        new Promise((resolve, reject) => {
            const ws = new WebSocket(url);
            ws.binaryType = 'arraybuffer';
            ws.got = [];
            ws.onmessage = (e) => ws.got.push(e.data);
            ws.onopen = () => resolve(ws);
            ws.onerror = () => reject(new Error('relay socket failed'));
        });
    // Wrong secret is refused.
    await assert.rejects(open(wsUrl('guest', 'x'.repeat(32))));
    const g = await open(wsUrl('guest', r.body.secret));
    g.send(new Uint8Array([1, 2, 3])); // before the host is there: buffered
    const h = await open(wsUrl('host', ticket.secret));
    const until = async (ws, pred) => {
        for (let i = 0; i < 50; i++) {
            if (pred(ws.got)) return;
            await new Promise((r) => setTimeout(r, 100));
        }
        throw new Error('relay data missing');
    };
    await until(h, (got) => got.some((d) => d instanceof ArrayBuffer && new Uint8Array(d).join() === '1,2,3'));
    h.send(new Uint8Array([9, 8]));
    await until(g, (got) => got.some((d) => d instanceof ArrayBuffer && new Uint8Array(d).join() === '9,8'));
    assert.ok(g.got.includes('paired'));
    g.close();
    h.close();
    host.ws.close();
    guest.ws.close();
    stranger.ws.close();
});

test('resumable relay links: a dropped side reconnects, old launchers still pair', async () => {
    const host = await player('RHost');
    const guest = await player('RGuest');
    await befriend(host, guest);
    await host.call('PUT', '/v1/presence', { location: { kind: 'singleplayer' }, world: { name: 'W', lan: ['10.0.0.9'], lan_port: 4 } });
    await guest.next('FriendStateChanged', (x) => x.player.id === host.id && x.player.state?.world);
    const ticket = async () => {
        const r = await guest.call('POST', `/v1/worlds/${encodeURIComponent(host.id)}/connect`);
        assert.equal(r.status, 200, JSON.stringify(r.body));
        const t = await host.next('WorldConnect', (x) => x.conn === r.body.conn);
        return { conn: r.body.conn, guest: r.body.secret, host: t.secret };
    };
    const url = (t, role, v2) => `${BASE.replace('http', 'ws')}/v1/relay/${t.conn}?role=${role}&secret=${t[role]}${v2 ? '&v=2' : ''}`;
    const open = (u) =>
        new Promise((resolve, reject) => {
            const ws = new WebSocket(u);
            ws.binaryType = 'arraybuffer';
            ws.got = [];
            ws.closedWith = null;
            ws.onmessage = (e) => ws.got.push(e.data);
            ws.onclose = (e) => (ws.closedWith = e.code);
            ws.onopen = () => resolve(ws);
            ws.onerror = () => reject(new Error('relay socket failed'));
        });
    const until = async (pred, what) => {
        for (let i = 0; i < 50; i++) {
            if (pred()) return;
            await new Promise((r) => setTimeout(r, 100));
        }
        throw new Error(`timed out waiting for ${what}`);
    };
    const bin = (ws, s) => ws.got.some((d) => d instanceof ArrayBuffer && new Uint8Array(d).join() === s);

    // a new launcher and an old one: plain pairing, nothing resumable
    let t = await ticket();
    let g = await open(url(t, 'guest', true));
    let h = await open(url(t, 'host', false));
    await until(() => g.got.includes('paired') && h.got.includes('paired'), 'mixed pairing');
    g.close();
    // the link is over: nobody can connect to it again
    await new Promise((r) => setTimeout(r, 500));
    await assert.rejects(open(url(t, 'guest', true)));

    // two new launchers: resumable
    t = await ticket();
    g = await open(url(t, 'guest', true));
    h = await open(url(t, 'host', true));
    await until(() => g.got.includes('paired v2') && h.got.includes('paired v2'), 'resumable pairing');
    g.send('resume 0');
    await until(() => h.got.includes('resume 0'), 'resume to be passed on');
    h.send('ping');
    await until(() => h.got.includes('pong'), 'ping answered');

    // the host's connection drops (not a clean close): the guest stays, the host comes back
    h.close(4001, 'network gone');
    await new Promise((r) => setTimeout(r, 500));
    assert.equal(g.closedWith, null, 'the guest is kept while the host reconnects');
    g.send(new Uint8Array([7, 7])); // nobody there: dropped, the guest sends it again after resuming
    const h2 = await open(url(t, 'host', true));
    await until(() => h2.got.includes('paired v2') && g.got.filter((x) => x === 'paired v2').length === 2, 're-pairing');
    assert.ok(!bin(h2, '7,7'), 'data for an absent side is not replayed by the relay');
    g.send(new Uint8Array([1, 2]));
    await until(() => bin(h2, '1,2'), 'data after the reconnect');
    h2.send('ack 2');
    await until(() => g.got.includes('ack 2'), 'ack to be passed on');

    // closing on purpose ends the link for both
    g.close(1000, 'done');
    await new Promise((r) => setTimeout(r, 500));
    await assert.rejects(open(url(t, 'host', true)), 'a link closed on purpose cannot be resumed');
    h.close();
    h2.close();
    host.ws.close();
    guest.ws.close();
});

test('cosmetics: players save their own picks, anyone can look them up by account UUID', async () => {
    const r = await api(null, 'POST', '/v1/auth/offline', { username: 'Dressy' });
    const token = r.body.token;
    const uuid = r.body.player.uuid;
    assert.match(uuid, /^[0-9a-f]{32}$/);

    let res = await api(token, 'PUT', '/v1/cosmetics/me', { cape: 'ember', head: 'tophat', back: 'angel_wings' });
    assert.equal(res.status, 200);
    assert.deepEqual(res.body.cosmetics, { cape: 'ember', head: 'tophat', back: 'angel_wings' });

    res = await api(token, 'PUT', '/v1/cosmetics/me', { cape: 'not_a_cape' });
    assert.equal(res.status, 400);
    res = await api(token, 'PUT', '/v1/cosmetics/me', { arms: 'not_an_implant' });
    assert.equal(res.status, 400);
    // cyberware sits on the arms and legs
    res = await api(token, 'PUT', '/v1/cosmetics/me', { cape: 'ember', head: 'tophat', back: 'chrono_spine', arms: 'arm_blades', legs: 'leaper_legs' });
    assert.deepEqual(res.body.cosmetics, { cape: 'ember', head: 'tophat', back: 'chrono_spine', arms: 'arm_blades', legs: 'leaper_legs' });
    // the wearer's afterimage style travels with their picks
    res = await api(token, 'PUT', '/v1/cosmetics/me', { back: 'chrono_spine', smear: 'surge', smear_fast: true });
    assert.deepEqual(res.body.cosmetics, { back: 'chrono_spine', smear: 'surge', smear_fast: true });
    res = await api(token, 'PUT', '/v1/cosmetics/me', { back: 'chrono_spine', smear: 'classic', smear_fast: 'yes' });
    assert.deepEqual(res.body.cosmetics, { back: 'chrono_spine' });
    res = await api(token, 'PUT', '/v1/cosmetics/me', { smear: 'surge' });
    assert.deepEqual(res.body.cosmetics, {});
    res = await api(token, 'PUT', '/v1/cosmetics/me', { cape: 'ember', head: 'tophat', back: 'angel_wings' });
    res = await api(null, 'PUT', '/v1/cosmetics/me', { cape: 'ember' });
    assert.equal(res.status, 401);

    const dashed = `${uuid.slice(0, 8)}-${uuid.slice(8, 12)}-${uuid.slice(12, 16)}-${uuid.slice(16, 20)}-${uuid.slice(20)}`;
    res = await api(null, 'GET', `/v1/cosmetics?uuids=${dashed},00000000000000000000000000000001`);
    assert.equal(res.status, 200);
    assert.deepEqual(res.body.cosmetics, { [uuid]: { cape: 'ember', head: 'tophat', back: 'angel_wings' } });
    // offline-mode worlds only know the player's name
    res = await api(null, 'GET', `/v1/cosmetics?uuids=00000000000000000000000000000002&names=dressy,Nobody`);
    assert.deepEqual(res.body.cosmetics, {});
    assert.deepEqual(res.body.by_name, { dressy: { cape: 'ember', head: 'tophat', back: 'angel_wings' } });

    res = await api(token, 'GET', '/v1/cosmetics/me');
    assert.equal(res.body.cosmetics.head, 'tophat');

    // taking everything off removes the entry
    res = await api(token, 'PUT', '/v1/cosmetics/me', { cape: '', head: null });
    assert.deepEqual(res.body.cosmetics, {});
    res = await api(null, 'GET', `/v1/cosmetics?uuids=${uuid}`);
    assert.deepEqual(res.body.cosmetics, {});

    res = await api(null, 'GET', `/v1/cosmetics?uuids=${Array.from({ length: 65 }, (_, i) => i.toString(16).padStart(32, '0')).join(',')}`);
    assert.equal(res.status, 400);
});

test('quickhacks: only with the implant, only between games, one at a time', async () => {
    // Node's WebSocket (undici) takes headers this way
    const game = async (token) => {
        const t = await api(token, 'POST', '/v1/game/ticket', {});
        assert.equal(t.status, 200, JSON.stringify(t.body));
        const ws = new WebSocket(`${BASE.replace('http', 'ws')}/v1/game/ws`, { headers: { Authorization: `Bearer ${t.body.ticket}` } });
        const g = { ws, ticket: t.body.ticket, got: [] };
        ws.onmessage = (e) => e.data !== 'pong' && g.got.push(JSON.parse(e.data));
        g.next = async (type) => {
            for (let i = 0; i < 100; i++) {
                const at = g.got.findIndex((x) => x.type === type);
                if (at >= 0) return g.got.splice(at, 1)[0];
                await new Promise((r) => setTimeout(r, 30));
            }
            throw new Error(`no ${type} packet`);
        };
        g.send = (packet) => ws.send(JSON.stringify(packet));
        await new Promise((resolve, reject) => {
            ws.onopen = resolve;
            ws.onerror = () => reject(new Error('refused'));
        });
        return g;
    };
    const runner = await player('NetRunner');
    const victim = await player('Victim');
    const uuids = (await Promise.all([runner, victim].map((p) => api(p.token, 'GET', '/v1/me')))).map((r) => r.body.me.uuid);

    // a sign-in isn't a game ticket, and a ticket isn't a sign-in
    await assert.rejects(new Promise((resolve, reject) => {
        const ws = new WebSocket(`${BASE.replace('http', 'ws')}/v1/game/ws`, { headers: { Authorization: `Bearer ${runner.token}` } });
        ws.onopen = resolve;
        ws.onerror = () => reject(new Error('refused'));
    }));
    assert.equal((await api(null, 'POST', '/v1/game/ticket', {})).status, 401);
    const a = await game(runner.token);
    const b = await game(victim.token);
    assert.equal((await api(a.ticket, 'GET', '/v1/me')).status, 401);

    const targets = [{ uuid: uuids[1], name: 'Victim' }];
    a.send({ type: 'Hack', targets, seconds: 3 });
    assert.equal((await a.next('HackRefused')).reason, 'no_implant');

    let res = await api(runner.token, 'PUT', '/v1/cosmetics/me', { neural: 'netrunner_implant', head: 'maxtac_helmet', back: 'maxtac_rig', arms: 'maxtac_arms', legs: 'maxtac_legs' });
    assert.equal(res.status, 200, JSON.stringify(res.body));
    // nobody can look up who has one
    res = await api(null, 'GET', `/v1/cosmetics?uuids=${uuids[0]}&names=netrunner`);
    assert.deepEqual(res.body.cosmetics[uuids[0]], { head: 'maxtac_helmet', back: 'maxtac_rig', arms: 'maxtac_arms', legs: 'maxtac_legs' });
    assert.equal(res.body.by_name.netrunner.neural, undefined);

    // reaching nobody (yourself doesn't count) costs nothing; then a hit, however long it asks for
    a.send({ type: 'Hack', targets: [{ uuid: uuids[0], name: 'NetRunner' }, { uuid: '00000000000000000000000000000009', name: 'Victim' }, null, 7], seconds: 3 });
    assert.deepEqual(await a.next('HackSent'), { type: 'HackSent', reached: 0, seconds: 3, wait_ms: 0 });
    a.send({ type: 'Hack', targets: [...targets, ...targets], seconds: 500 });
    assert.deepEqual(await b.next('Hacked'), { type: 'Hacked', by: { uuid: uuids[0], name: 'NetRunner' }, seconds: 10 });
    assert.equal((await a.next('HackSent')).reached, 1);
    b.send({ type: 'HackResult', result: 'hit' });
    assert.deepEqual(await a.next('HackResult'), { type: 'HackResult', name: 'Victim', result: 'hit' });
    // answering twice, or when nobody asked, goes nowhere
    b.send({ type: 'HackResult', result: 'blocked' });
    a.send({ type: 'HackResult', result: 'hit' });
    a.ws.send('not json');
    a.send({ type: 'Hack', targets, seconds: 1 });
    const refused = await a.next('HackRefused');
    assert.equal(refused.reason, 'cooldown');
    assert.ok(refused.wait_ms > 5000 && refused.wait_ms <= 15000);
    assert.deepEqual([a.got, b.got], [[], []]);

    // offline-mode worlds only know names
    const other = await player('OtherRunner');
    await api(other.token, 'PUT', '/v1/cosmetics/me', { neural: 'netrunner_implant' });
    const c = await game(other.token);
    c.send({ type: 'Hack', targets: [{ uuid: '00000000000030008000000000000009', name: 'victim', offline: true }], seconds: 2 });
    assert.equal((await b.next('Hacked')).seconds, 2);

    // a game alone doesn't make anyone look online
    victim.ws.close();
    await new Promise((r) => setTimeout(r, 300));
    assert.equal((await api(victim.token, 'GET', '/v1/me')).body.me.online, false);
    for (const g of [a, b, c]) g.ws.close();
    runner.ws.close();
    other.ws.close();
});

// a minimal valid PNG header of the given size (the server only reads the signature and IHDR)
function pngHeader(w, h) {
    const b = Buffer.alloc(64);
    Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]).copy(b, 0);
    b.writeUInt32BE(13, 8);
    b.write('IHDR', 12, 'latin1');
    b.writeUInt32BE(w, 16);
    b.writeUInt32BE(h, 20);
    b[24] = 8;
    b[25] = 6;
    return b;
}

test('badges: only while playing, the V only with the code', async () => {
    const [a, b] = [await player('BadgeStar'), await player('BadgeVee')];
    const uuids = (await Promise.all([a, b].map((p) => p.call('GET', '/v1/me')))).map((r) => r.body.me.uuid);
    const look = async () => (await api(null, 'GET', `/v1/cosmetics?uuids=${uuids.join(',')}&names=badgestar,badgevee,nobody`)).body;

    // the launcher being open isn't playing
    assert.deepEqual((await look()).badges, {});
    assert.deepEqual((await a.call('GET', '/v1/badge')).body.badge, { premium: false, style: 'star', stars: true, nametag: '' });

    // a game that says hello itself, and one the launcher watches
    const { ticket } = (await a.call('POST', '/v1/game/ticket', {})).body;
    const ws = new WebSocket(`${BASE.replace('http', 'ws')}/v1/game/ws`, { headers: { Authorization: `Bearer ${ticket}` } });
    await new Promise((resolve, reject) => {
        ws.onopen = resolve;
        ws.onerror = () => reject(new Error('refused'));
    });
    await b.call('PUT', '/v1/presence', { location: { kind: 'server', server: 'play.example.net' } });
    let seen = await look();
    assert.deepEqual(seen.badges, { [uuids[0]]: 'star', [uuids[1]]: 'star' });
    assert.deepEqual(seen.badges_by_name, { badgestar: 'star', badgevee: 'star' });

    // premium
    assert.equal((await b.call('PUT', '/v1/badge', { style: 'v' })).body.error, 'not_premium');
    assert.equal((await b.call('PUT', '/v1/badge', { nametag: 'ff8800' })).body.error, 'not_premium');
    assert.equal((await b.call('PUT', '/v1/badge', { style: 'crown' })).status, 400);
    assert.equal((await b.call('POST', '/v1/badge/activate', { code: 'nope' })).body.error, 'wrong_code');
    assert.equal((await b.call('POST', '/v1/badge/activate', {})).body.error, 'wrong_code');
    const on = await b.call('POST', '/v1/badge/activate', { code: ' brthrhd test-test testtest ' });
    assert.deepEqual(on.body.badge, { premium: true, style: 'v', stars: true, nametag: '' });
    assert.equal((await look()).badges[uuids[1]], 'v_stars');
    await b.call('PUT', '/v1/badge', { stars: false });
    assert.equal((await look()).badges[uuids[1]], 'v');
    assert.equal((await b.call('PUT', '/v1/badge', { style: 'star' })).body.badge.premium, true);
    assert.equal((await look()).badges[uuids[1]], 'star');

    // name colours
    const paint = async (nametag) => (await b.call('PUT', '/v1/badge', { nametag })).body.badge?.nametag;
    assert.deepEqual((await look()).nametags, {});
    assert.equal(await paint('#FF8800'), 'ff8800');
    assert.equal(await paint('ff8800~'), 'ff8800');
    assert.equal(await paint('rainbow~'), 'rainbow~');
    assert.equal(await paint('ff8800-00ffcc-ffffff~'), 'ff8800-00ffcc-ffffff~');
    seen = await look();
    assert.deepEqual(seen.nametags, { [uuids[1]]: 'ff8800-00ffcc-ffffff~' });
    assert.deepEqual(seen.nametags_by_name, { badgevee: 'ff8800-00ffcc-ffffff~' });
    // the badge can change without them, and the other way round
    assert.deepEqual((await b.call('PUT', '/v1/badge', { style: 'v' })).body.badge, { premium: true, style: 'v', stars: false, nametag: 'ff8800-00ffcc-ffffff~' });
    // too dark to read is made lighter
    assert.equal(await paint('000000'), '5a5a5a');
    for (const bad of ['red', 'ff88', 'ff8800-', 'ff8800-00ffcc-ffffff-000000', '~', 7, null, 'x'.repeat(5000)]) {
        assert.equal((await b.call('PUT', '/v1/badge', { nametag: bad })).body.error, 'unknown_nametag', String(bad).slice(0, 40));
    }
    assert.equal(await paint(''), '');
    assert.deepEqual((await look()).nametags, {});

    // guessing gets nowhere
    const tries = await Promise.all(Array.from({ length: 14 }, (_, i) => a.call('POST', '/v1/badge/activate', { code: `guess${i}` })));
    assert.equal(tries.filter((r) => r.status === 403).length, 10);
    assert.equal(tries.filter((r) => r.status === 429).length, 4);
    assert.equal((await a.call('POST', '/v1/badge/activate', { code: CODE })).status, 429);

    // gone again once the game is
    ws.close();
    await b.call('PUT', '/v1/presence', { location: { kind: 'launcher' } });
    for (let i = 0; i < 50 && Object.keys((seen = await look()).badges).length; i++) await new Promise((r) => setTimeout(r, 50));
    assert.deepEqual(seen.badges, {});
    a.ws.close();
    b.ws.close();
});

test('custom capes: upload, wear, anyone can download; bad images are refused', async () => {
    const r = await api(null, 'POST', '/v1/auth/offline', { username: 'Painter' });
    const token = r.body.token;
    const upload = (bytes) =>
        fetch(`${BASE}/v1/cosmetics/capes`, { method: 'PUT', headers: { Authorization: `Bearer ${token}`, 'Content-Type': 'image/png' }, body: bytes });

    let res = await upload(pngHeader(64, 32));
    assert.equal(res.status, 200);
    const { id } = await res.json();
    assert.match(id, /^c_[0-9a-f]{24}$/);
    // same picture, same id
    assert.equal((await (await upload(pngHeader(64, 32))).json()).id, id);

    assert.equal((await upload(pngHeader(64, 64))).status, 400);
    assert.equal((await upload(Buffer.from('not a png at all, just some text here....'))).status, 400);
    assert.equal((await upload(Buffer.alloc(13 * 1024 * 1024, 1))).status, 413);
    assert.equal((await upload(pngHeader(8192, 4096))).status, 400);

    // a "4K" cape bigger than one SQLite value comes back byte for byte
    const big = Buffer.concat([pngHeader(4096, 2048), Buffer.from(Array.from({ length: 3 * 1024 * 1024 + 77 }, (_, i) => (i * 31 + 7) & 0xff))]);
    res = await upload(big);
    assert.equal(res.status, 200);
    const bigId = (await res.json()).id;
    const back = await fetch(`${BASE}/v1/cosmetics/capes/${bigId}.png`);
    assert.equal(back.status, 200);
    assert.ok(Buffer.from(await back.arrayBuffer()).equals(big));

    let w = await api(token, 'PUT', '/v1/cosmetics/me', { cape: id, head: 'crown' });
    assert.equal(w.status, 200);
    assert.deepEqual(w.body.cosmetics, { cape: id, head: 'crown' });
    w = await api(token, 'PUT', '/v1/cosmetics/me', { cape: 'c_000000000000000000000000' });
    assert.equal(w.status, 400);

    const img = await fetch(`${BASE}/v1/cosmetics/capes/${id}.png`);
    assert.equal(img.status, 200);
    assert.equal(img.headers.get('content-type'), 'image/png');
    assert.deepEqual(Buffer.from(await img.arrayBuffer()), pngHeader(64, 32));
    assert.equal((await fetch(`${BASE}/v1/cosmetics/capes/c_000000000000000000000000.png`)).status, 404);

    // the removed capes are refused now
    assert.equal((await api(token, 'PUT', '/v1/cosmetics/me', { cape: 'galaxy' })).status, 400);
});

test('friend messages: live delivery, history, unread counts, read receipts', async () => {
    const dana = await player('Dana');
    const eli = await player('Eli');
    const stranger = await player('Fern');

    // only friends can message each other
    let r = await dana.call('POST', `/v1/friends/${encodeURIComponent(eli.id)}/messages`, { text: 'hi' });
    assert.equal(r.status, 403);
    await befriend(dana, eli);
    r = await stranger.call('POST', `/v1/friends/${encodeURIComponent(eli.id)}/messages`, { text: 'hi' });
    assert.equal(r.status, 403);

    // live: the recipient gets it at once, the sender's own launchers too
    r = await dana.call('POST', `/v1/friends/${encodeURIComponent(eli.id)}/messages`, { text: '  want to play?  ' });
    assert.equal(r.status, 200, JSON.stringify(r.body));
    assert.equal(r.body.message.text, 'want to play?');
    const got = await eli.next('FriendMessage');
    assert.equal(got.message.from, dana.id);
    assert.equal(got.message.to, eli.id);
    assert.equal(got.from.name, 'Dana');
    await dana.next('FriendMessage', (x) => x.message.id === r.body.message.id);

    // empty messages are refused, long ones are cut
    assert.equal((await dana.call('POST', `/v1/friends/${encodeURIComponent(eli.id)}/messages`, { text: '   ' })).status, 400);
    r = await dana.call('POST', `/v1/friends/${encodeURIComponent(eli.id)}/messages`, { text: 'x'.repeat(900) });
    assert.equal(r.body.message.text.length, 500);

    // unread count rides along with the friend list
    let fl = await eli.call('GET', '/v1/friends');
    assert.equal(fl.body.friends.find((f) => f.id === dana.id).unread, 2);

    // offline: messages wait in the history
    eli.ws.close();
    await dana.next('FriendStateChanged', (x) => x.player.id === eli.id && !x.player.online);
    await dana.call('POST', `/v1/friends/${encodeURIComponent(eli.id)}/messages`, { text: 'you there?' });
    const h = await eli.call('GET', `/v1/friends/${encodeURIComponent(dana.id)}/messages`);
    assert.deepEqual(h.body.messages.map((m) => m.text.slice(0, 13)), ['want to play?', 'xxxxxxxxxxxxx', 'you there?']);
    assert.equal(h.body.more, false);
    // older pages
    const older = await eli.call('GET', `/v1/friends/${encodeURIComponent(dana.id)}/messages?before=${h.body.messages[1].id}`);
    assert.deepEqual(older.body.messages.map((m) => m.text), ['want to play?']);

    // reading clears the badge
    assert.equal((await eli.call('POST', `/v1/friends/${encodeURIComponent(dana.id)}/messages/read`)).status, 204);
    fl = await eli.call('GET', '/v1/friends');
    assert.equal(fl.body.friends.find((f) => f.id === dana.id).unread, 0);

    // unfriending deletes the conversation
    await dana.call('DELETE', `/v1/friends/${encodeURIComponent(eli.id)}`);
    const eliAgain = await player('Eli');
    await befriend(dana, eliAgain);
    const after = await dana.call('GET', `/v1/friends/${encodeURIComponent(eli.id)}/messages`);
    assert.deepEqual(after.body.messages, []);
});

/** What a launcher brings for a Microsoft account; `o` changes parts of it. */
function microsoftProof(host, serverId, o = {}) {
    const uuid = o.uuid || '4a8003706787' + '4'.repeat(20);
    const pair = o.pair || rsa(2048);
    const expires = o.expires || '2099-01-02T03:04:05.678912Z';
    const time = Buffer.alloc(8);
    time.writeBigInt64BE(BigInt(Date.parse(expires.slice(0, 23) + 'Z')));
    const der = pair.publicKey.export({ type: 'spki', format: 'der' });
    const profile = Buffer.from(
        JSON.stringify({
            timestamp: o.timestamp || Date.now(),
            profileId: o.profileId || uuid,
            profileName: o.name || 'Kim',
            signatureRequired: true,
            textures: { SKIN: { url: 'http://textures.minecraft.net/texture/abc', metadata: { model: 'slim' } } },
        }),
    ).toString('base64');
    return {
        uuid,
        public_key: `-----BEGIN RSA PUBLIC KEY-----\n${der.toString('base64').replace(/(.{76})/g, '$1\n')}\n-----END RSA PUBLIC KEY-----\n`,
        expires_at: expires,
        key_signature: sign('sha1', Buffer.concat([Buffer.from(uuid, 'hex'), time, der]), (o.certificates || MOJANG.certificates).privateKey).toString('base64'),
        signature: sign('sha256', Buffer.from(signInText(host, serverId)), (o.signer || pair).privateKey).toString('base64'),
        profile,
        profile_signature: sign('sha1', Buffer.from(profile), (o.profiles || MOJANG.profiles).privateKey).toString('base64'),
    };
}

test('a Microsoft account signs in with what Mojang signed', async () => {
    const info = await api(null, 'GET', '/v1/info');
    assert.deepEqual(info.body.providers.map((p) => [p.id, p.proof]), [['elyby', undefined], ['msa', 'mojang-certificate']]);

    const host = new URL(BASE).host;
    const signIn = async (proof) => {
        const c = (await api(null, 'POST', '/v1/auth/challenge', { provider: 'msa' })).body;
        return api(null, 'POST', '/v1/auth/verify', { challenge_id: c.challenge_id, username: 'whatever', proof: proof(c.server_id) });
    };
    const r = await signIn((id) => microsoftProof(host, id));
    assert.equal(r.status, 200, JSON.stringify(r.body));
    const { player: me } = r.body;
    assert.deepEqual([me.name, me.uuid, me.provider, me.verified, me.slim], ['Kim', '4a8003706787' + '4'.repeat(20), 'msa', true, true]);
    assert.equal(me.skin_url, 'http://textures.minecraft.net/texture/abc');
    // and then everything that needs a verified account works: others see the name's colours and the badge
    const on = await api(r.body.token, 'POST', '/v1/badge/activate', { code: CODE });
    assert.equal(on.status, 200, JSON.stringify(on.body));
    assert.equal((await api(r.body.token, 'PUT', '/v1/badge', { style: 'v', stars: false, nametag: 'rainbow' })).status, 200);
    const ws = new WebSocket(`${BASE.replace('http', 'ws')}/v1/ws?token=${r.body.token}`);
    await new Promise((done) => (ws.onmessage = done));
    await api(r.body.token, 'PUT', '/v1/presence', { location: { kind: 'server', server: 'play.example.net' } });
    const seen = await api(null, 'GET', `/v1/cosmetics?uuids=${me.uuid}`);
    assert.match(JSON.stringify(seen.body), /rainbow/);
    ws.close();

    // another server's answer, or an old one, is no good
    assert.equal((await signIn((id) => microsoftProof('other.example', id))).status, 401);
    assert.equal((await signIn(() => microsoftProof(host, 'f'.repeat(40)))).status, 401);
    assert.equal((await signIn(() => 'nonsense')).status, 401);
});

test('a proof with any part made up is refused', async () => {
    const keys = mojangKeys(MOJANG_KEYS);
    const check = (o, more = {}) => verifyProof({ ...microsoftProof('a', 'b', o), ...more }, 'a', 'b', keys);
    const mine = rsa(2048);
    assert.equal((await check({})).name, 'Kim');
    assert.equal(await check({ signer: mine }), null, 'signed with a key that is not the certificate\'s');
    assert.equal(await check({ certificates: mine }), null, 'a certificate Mojang did not sign');
    assert.equal(await check({ profiles: mine }), null, 'a profile Mojang did not sign');
    assert.equal(await check({}, { uuid: '0'.repeat(32) }), null, 'somebody else\'s UUID');
    assert.equal(await check({ profileId: '0'.repeat(32) }), null, 'somebody else\'s profile');
    assert.equal(await check({ expires: '2020-01-01T00:00:00.000Z' }), null, 'a certificate that has ended');
    assert.equal(await check({}, { expires_at: '2100-01-01T00:00:00Z' }), null, 'a changed end');
    assert.equal(await check({ timestamp: Date.now() - 3 * 24 * 3600 * 1000 }), null, 'an old profile');
    assert.equal(await check({ timestamp: Date.now() + 3600 * 1000 }), null, 'a profile from the future');
    assert.equal(await verifyProof({}, 'a', 'b', keys), null);
});

test('the built-in keys are Mojang\'s', async () => {
    // a real profile with Mojang's signature: everything but the certificate can be checked with it
    const { value, signature } = JSON.parse(readFileSync(join(root, 'test/mojang-profile.json'), 'utf8'));
    const name = { name: 'RSASSA-PKCS1-v1_5', hash: 'SHA-1' };
    const good = [];
    for (const key of mojangKeys().profilePropertyKeys) {
        const k = await crypto.subtle.importKey('spki', Buffer.from(key, 'base64'), name, false, ['verify']);
        good.push(await crypto.subtle.verify(name, k, Buffer.from(signature, 'base64'), Buffer.from(value)));
    }
    assert.ok(good.includes(true));
    for (const key of mojangKeys().playerCertificateKeys) {
        await crypto.subtle.importKey('spki', Buffer.from(key, 'base64'), name, false, ['verify']);
    }
});

test('an older launcher is told to update when Mojang refuses the server', async () => {
    const answer = (status) => async () => new Response(null, { status });
    assert.deepEqual(await verifyHasJoined(PROVIDERS.msa, 'Kim', 'x', answer(403)), { refused: true });
    assert.deepEqual(await verifyHasJoined(PROVIDERS.msa, 'Kim', 'x', answer(204)), { refused: false });
});
