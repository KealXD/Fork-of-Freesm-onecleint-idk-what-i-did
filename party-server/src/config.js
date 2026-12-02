// SPDX-License-Identifier: GPL-3.0-only
'use strict';

const path = require('node:path');
const { buildProviders } = require('./auth');

function int(value, fallback) {
    const n = Number.parseInt(value, 10);
    return Number.isFinite(n) ? n : fallback;
}

function bool(value, fallback) {
    if (value === undefined || value === '') {
        return fallback;
    }
    return ['1', 'true', 'yes', 'on'].includes(String(value).toLowerCase());
}

function list(value) {
    return value
        ? String(value)
              .split(',')
              .map((s) => s.trim())
              .filter(Boolean)
        : [];
}

function loadConfig(env = process.env) {
    const port = int(env.PARTY_PORT || env.PORT, 8787);
    const relayPort = int(env.PARTY_RELAY_PORT, 8788);
    return {
        host: env.PARTY_HOST || '0.0.0.0',
        port,
        relayPort,
        relayEnabled: bool(env.PARTY_RELAY_ENABLED, true),
        // What launchers should connect to for world tunnels. Empty host = same host as the API URL.
        publicRelayHost: env.PARTY_PUBLIC_RELAY_HOST || '',
        publicRelayPort: int(env.PARTY_PUBLIC_RELAY_PORT, relayPort),
        dataDir: env.PARTY_DATA_DIR || path.join(process.cwd(), 'data'),
        serverName: env.PARTY_SERVER_NAME || 'BRTHRHD Party Server',
        allowOffline: bool(env.PARTY_ALLOW_OFFLINE, false),
        maxPartySize: int(env.PARTY_MAX_SIZE, 8),
        maxTunnelsPerHost: int(env.PARTY_MAX_TUNNELS_PER_HOST, 16),
        trustProxy: bool(env.PARTY_TRUST_PROXY, false),
        providers: buildProviders(env.PARTY_PROVIDERS_JSON || '', list(env.PARTY_ENABLED_PROVIDERS)),
    };
}

module.exports = { loadConfig };
