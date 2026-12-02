// SPDX-License-Identifier: GPL-3.0-only
'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const auth = require('../src/auth');

test('offline uuid matches Java nameUUIDFromBytes', () => {
    assert.equal(auth.offlineUuid('Notch'), 'b50ad385829d3141a2167e7d7539ba7f');
});

test('normalizeUuid accepts dashed and plain uuids', () => {
    assert.equal(auth.normalizeUuid('069A79F4-44E9-4726-A5BE-FCA90E38AAF5'), '069a79f444e94726a5befca90e38aaf5');
    assert.equal(auth.normalizeUuid('nope'), null);
    assert.equal(auth.normalizeUuid(undefined), null);
});

test('decodeTextures extracts skin url and model', () => {
    const value = Buffer.from(JSON.stringify({ textures: { SKIN: { url: 'http://x/s.png', metadata: { model: 'slim' } }, CAPE: { url: 'http://x/c.png' } } })).toString(
        'base64',
    );
    assert.deepEqual(auth.decodeTextures([{ name: 'textures', value }]), { skinUrl: 'http://x/s.png', skinModel: 'slim', capeUrl: 'http://x/c.png' });
    assert.deepEqual(auth.decodeTextures(null), { skinUrl: null, skinModel: 'classic', capeUrl: null });
});

test('verifyHasJoined falls through endpoints and checks the name', async () => {
    const calls = [];
    const fetchImpl = async (url) => {
        calls.push(url);
        if (url.startsWith('https://a/')) return { status: 401, json: async () => ({}) };
        return { status: 200, json: async () => ({ id: '069a79f444e94726a5befca90e38aaf5', name: 'Steve', properties: [] }) };
    };
    const provider = { name: 'T', hasJoined: ['https://a/hasJoined', 'https://b/hasJoined'] };
    const ok = await auth.verifyHasJoined(provider, 'steve', 'abc', { fetchImpl });
    assert.equal(ok.uuid, '069a79f444e94726a5befca90e38aaf5');
    assert.equal(ok.name, 'Steve');
    assert.equal(calls.length, 2);
    assert.match(calls[1], /username=steve&serverId=abc$/);

    const bad = await auth.verifyHasJoined(provider, 'Alex', 'abc', { fetchImpl });
    assert.equal(bad, null);
});

test('buildProviders adds authlib-injector servers and filters enabled ones', () => {
    const p = auth.buildProviders(JSON.stringify({ mine: { name: 'Mine', authlibInjector: 'https://auth.example/api/yggdrasil/' } }), ['elyby', 'mine']);
    assert.deepEqual(Object.keys(p).sort(), ['elyby', 'mine']);
    assert.deepEqual(p.mine.hasJoined, ['https://auth.example/api/yggdrasil/sessionserver/session/minecraft/hasJoined']);
    assert.throws(() => auth.buildProviders(JSON.stringify({ 'Bad Id': { hasJoined: 'x' } })));
});
