// SPDX-License-Identifier: GPL-3.0-only
/*
 * Identity verification for the party server.
 *
 * We never see a player's access token. Instead we reuse the standard Minecraft
 * "server authorization" handshake:
 *   1. the server hands out a random serverId (a challenge),
 *   2. the launcher calls <session server>/join with its own access token and that serverId,
 *   3. the server asks <session server>/hasJoined?username=..&serverId=.. who joined.
 * If the session server confirms, the player really owns that profile.
 *
 * Mojang doesn't answer Cloudflare, so Microsoft accounts bring a signed proof instead: see mojang.js.
 */

export const PROVIDERS = {
    elyby: {
        name: 'Ely.by',
        // Ely.by exposes the same session store through its authlib-injector adapter and the classic authserver.
        hasJoined: [
            'https://account.ely.by/api/authlib-injector/sessionserver/session/minecraft/hasJoined',
            'https://authserver.ely.by/session/hasJoined',
        ],
    },
    msa: {
        name: 'Microsoft',
        // tells the launcher to bring the proof that mojang.js checks
        proof: 'mojang-certificate',
        hasJoined: ['https://sessionserver.mojang.com/session/minecraft/hasJoined'],
    },
};

/** Builds the provider table, optionally limited to a comma separated list ("elyby,msa"). */
export function providersFor(enabled) {
    const list = String(enabled || '')
        .split(',')
        .map((s) => s.trim())
        .filter(Boolean);
    const out = {};
    for (const [id, p] of Object.entries(PROVIDERS)) {
        if (!list.length || list.includes(id)) {
            out[id] = p;
        }
    }
    return out;
}

export function normalizeUuid(id) {
    if (typeof id !== 'string') {
        return null;
    }
    const hex = id.replace(/-/g, '').toLowerCase();
    return /^[0-9a-f]{32}$/.test(hex) ? hex : null;
}

function base64ToText(b64) {
    const bin = atob(b64);
    const bytes = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) {
        bytes[i] = bin.charCodeAt(i);
    }
    return new TextDecoder().decode(bytes);
}

/** Extracts the skin URL and model from a signed Yggdrasil profile property list. */
export function decodeTextures(properties) {
    const out = { skinUrl: null, slim: false };
    if (!Array.isArray(properties)) {
        return out;
    }
    const prop = properties.find((p) => p && p.name === 'textures' && typeof p.value === 'string');
    if (!prop) {
        return out;
    }
    try {
        const textures = JSON.parse(base64ToText(prop.value)).textures || {};
        if (textures.SKIN && typeof textures.SKIN.url === 'string') {
            out.skinUrl = textures.SKIN.url;
            out.slim = !!(textures.SKIN.metadata && textures.SKIN.metadata.model === 'slim');
        }
    } catch {
        // malformed property, ignore
    }
    return out;
}

/**
 * Asks the provider's session server whether `username` joined `serverId`.
 * Returns { uuid, name, skinUrl, slim }, or { refused } if it didn't: whether the session server won't talk to us at all.
 */
export async function verifyHasJoined(provider, username, serverId, fetchImpl = fetch) {
    let refused = false;
    for (const base of provider.hasJoined) {
        const url = `${base}?username=${encodeURIComponent(username)}&serverId=${encodeURIComponent(serverId)}`;
        try {
            const res = await fetchImpl(url, {
                headers: { 'User-Agent': 'brthrhd-party/2.0', Accept: 'application/json' },
                signal: AbortSignal.timeout(10000),
            });
            refused ||= res.status === 403;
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
    return { refused };
}

/** Same algorithm as Java's UUID.nameUUIDFromBytes("OfflinePlayer:" + name). */
export async function offlineUuid(name) {
    const digest = new Uint8Array(await crypto.subtle.digest('MD5', new TextEncoder().encode(`OfflinePlayer:${name}`)));
    digest[6] = (digest[6] & 0x0f) | 0x30;
    digest[8] = (digest[8] & 0x3f) | 0x80;
    return [...digest].map((b) => b.toString(16).padStart(2, '0')).join('');
}

export function isValidOfflineName(name) {
    return typeof name === 'string' && /^[A-Za-z0-9_]{1,16}$/.test(name);
}

export function isPlausibleUsername(name) {
    return typeof name === 'string' && name.length >= 1 && name.length <= 32 && /^[^\s\u0000-\u001f]+$/.test(name);
}

export function randomHex(bytes) {
    const b = crypto.getRandomValues(new Uint8Array(bytes));
    return [...b].map((x) => x.toString(16).padStart(2, '0')).join('');
}

export async function sha256Hex(text) {
    const d = new Uint8Array(await crypto.subtle.digest('SHA-256', new TextEncoder().encode(text)));
    return [...d].map((x) => x.toString(16).padStart(2, '0')).join('');
}

/** What an activation code is compared by. Upper or lower case, dashes and spaces make no difference. */
export function premiumHash(code) {
    return sha256Hex('BRTHRHD-PREMIUM:' + String(code).toUpperCase().replace(/[^A-Z0-9]/g, ''));
}
