// SPDX-License-Identifier: GPL-3.0-only
'use strict';

/*
 * Identity verification for the party server.
 *
 * We never see a player's access token. Instead we reuse the standard Minecraft
 * "server authorization" handshake:
 *   1. the server hands out a random serverId (a challenge),
 *   2. the launcher calls <session server>/join with its own access token and that serverId,
 *   3. the server asks <session server>/hasJoined?username=..&serverId=.. who joined.
 * If the session server confirms, the player really owns that profile.
 */

const crypto = require('node:crypto');

const DEFAULT_PROVIDERS = {
    elyby: {
        name: 'Ely.by',
        // Ely.by exposes the same session store through its authlib-injector adapter and the classic authserver.
        hasJoined: [
            'https://account.ely.by/api/authlib-injector/sessionserver/session/minecraft/hasJoined',
            'https://authserver.ely.by/session/hasJoined',
        ],
        authlibInjector: 'https://account.ely.by/api/authlib-injector',
    },
    msa: {
        name: 'Microsoft',
        hasJoined: ['https://sessionserver.mojang.com/session/minecraft/hasJoined'],
    },
};

/**
 * Builds the provider table. `overridesJson` may add authlib-injector servers, e.g.
 * {"myauth": {"name": "My Auth", "authlibInjector": "https://auth.example.com/api/yggdrasil"}}
 * `enabled` optionally restricts which providers are accepted ("elyby,msa").
 */
function buildProviders(overridesJson, enabled) {
    const providers = JSON.parse(JSON.stringify(DEFAULT_PROVIDERS));
    if (overridesJson) {
        const extra = typeof overridesJson === 'string' ? JSON.parse(overridesJson) : overridesJson;
        for (const [id, def] of Object.entries(extra)) {
            if (!/^[a-z0-9_-]{1,32}$/.test(id)) {
                throw new Error(`Invalid provider id "${id}"`);
            }
            const p = { name: String(def.name || id) };
            if (def.authlibInjector) {
                p.authlibInjector = String(def.authlibInjector).replace(/\/+$/, '');
            }
            let hasJoined = def.hasJoined;
            if (!hasJoined && p.authlibInjector) {
                hasJoined = `${p.authlibInjector}/sessionserver/session/minecraft/hasJoined`;
            }
            if (!hasJoined) {
                throw new Error(`Provider "${id}" needs "hasJoined" or "authlibInjector"`);
            }
            p.hasJoined = Array.isArray(hasJoined) ? hasJoined.map(String) : [String(hasJoined)];
            providers[id] = p;
        }
    }
    if (enabled && enabled.length) {
        for (const id of Object.keys(providers)) {
            if (!enabled.includes(id)) {
                delete providers[id];
            }
        }
    }
    return providers;
}

function normalizeUuid(id) {
    if (typeof id !== 'string') {
        return null;
    }
    const hex = id.replace(/-/g, '').toLowerCase();
    return /^[0-9a-f]{32}$/.test(hex) ? hex : null;
}

/** Extracts the skin/cape URLs from a signed Yggdrasil profile property list. */
function decodeTextures(properties) {
    const out = { skinUrl: null, skinModel: 'classic', capeUrl: null };
    if (!Array.isArray(properties)) {
        return out;
    }
    const prop = properties.find((p) => p && p.name === 'textures' && typeof p.value === 'string');
    if (!prop) {
        return out;
    }
    try {
        const decoded = JSON.parse(Buffer.from(prop.value, 'base64').toString('utf8'));
        const textures = decoded && decoded.textures ? decoded.textures : {};
        if (textures.SKIN && typeof textures.SKIN.url === 'string') {
            out.skinUrl = textures.SKIN.url;
            if (textures.SKIN.metadata && textures.SKIN.metadata.model === 'slim') {
                out.skinModel = 'slim';
            }
        }
        if (textures.CAPE && typeof textures.CAPE.url === 'string') {
            out.capeUrl = textures.CAPE.url;
        }
    } catch {
        // malformed property, ignore
    }
    return out;
}

/**
 * Asks the provider's session server whether `username` joined `serverId`.
 * Returns { uuid, name, skinUrl, skinModel, capeUrl } or null.
 */
async function verifyHasJoined(provider, username, serverId, { fetchImpl = globalThis.fetch, timeoutMs = 10000 } = {}) {
    for (const base of provider.hasJoined) {
        const url = `${base}?username=${encodeURIComponent(username)}&serverId=${encodeURIComponent(serverId)}`;
        try {
            const res = await fetchImpl(url, {
                headers: { 'User-Agent': 'freesm-party-server/1.0', Accept: 'application/json' },
                signal: AbortSignal.timeout(timeoutMs),
            });
            if (res.status !== 200) {
                continue;
            }
            const body = await res.json();
            const uuid = normalizeUuid(body && body.id);
            if (!uuid || typeof body.name !== 'string') {
                continue;
            }
            if (body.name.toLowerCase() !== String(username).toLowerCase()) {
                continue;
            }
            return { uuid, name: body.name, ...decodeTextures(body.properties) };
        } catch {
            // network error or bad JSON: try the next endpoint
        }
    }
    return null;
}

/** Same algorithm as Java's UUID.nameUUIDFromBytes("OfflinePlayer:" + name). */
function offlineUuid(name) {
    const hash = crypto.createHash('md5').update(`OfflinePlayer:${name}`, 'utf8').digest();
    hash[6] = (hash[6] & 0x0f) | 0x30;
    hash[8] = (hash[8] & 0x3f) | 0x80;
    return hash.toString('hex');
}

function isValidOfflineName(name) {
    return typeof name === 'string' && /^[A-Za-z0-9_]{1,16}$/.test(name);
}

function isPlausibleUsername(name) {
    return typeof name === 'string' && name.length >= 1 && name.length <= 32 && /^[^\s\u0000-\u001f]+$/.test(name);
}

module.exports = {
    DEFAULT_PROVIDERS,
    buildProviders,
    normalizeUuid,
    decodeTextures,
    verifyHasJoined,
    offlineUuid,
    isValidOfflineName,
    isPlausibleUsername,
};
