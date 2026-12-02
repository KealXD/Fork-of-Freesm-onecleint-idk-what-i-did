#!/usr/bin/env node
// SPDX-License-Identifier: GPL-3.0-only
'use strict';

const path = require('node:path');
const { loadConfig } = require('./config');
const { JsonStore } = require('./store');
const { PartyState } = require('./state');
const { createHttpServer } = require('./http');
const { createRelayServer } = require('./relay');

function listen(server, port, host) {
    return new Promise((resolve, reject) => {
        server.once('error', reject);
        server.listen(port, host, () => {
            server.off('error', reject);
            resolve(server.address().port);
        });
    });
}

/**
 * Starts the HTTP API and the TCP relay. Returns handles so tests can stop everything.
 */
async function startServer(config, { fetchImpl, log = console.log, store } = {}) {
    const dataStore = store || new JsonStore(config.dataDir ? path.join(config.dataDir, 'party-data.json') : null).load();
    const state = new PartyState({
        store: dataStore,
        maxPartySize: config.maxPartySize,
        maxTunnelsPerHost: config.maxTunnelsPerHost,
        offlineGraceMs: config.offlineGraceMs,
        log,
    });
    const httpServer = createHttpServer(state, config, { fetchImpl, log });
    const httpPort = await listen(httpServer, config.port, config.host);

    let relayServer = null;
    let relayPort = null;
    if (config.relayEnabled) {
        relayServer = createRelayServer(state, { log });
        relayPort = await listen(relayServer, config.relayPort, config.host);
    }
    state.relayInfo = {
        enabled: !!relayServer,
        host: config.publicRelayHost || null,
        port: config.publicRelayPort && config.relayPort !== 0 ? config.publicRelayPort : relayPort,
    };

    log(`[party] API listening on ${config.host}:${httpPort}` + (relayServer ? `, relay on ${config.host}:${relayPort}` : ' (relay disabled)'));
    log(`[party] accepting: ${Object.values(config.providers).map((p) => p.name).join(', ')}${config.allowOffline ? ', offline accounts' : ''}`);

    async function close() {
        state.dispose();
        dataStore.saveNow();
        await new Promise((r) => {
            httpServer.closeAllConnections?.();
            httpServer.close(() => r());
        });
        if (relayServer) {
            await new Promise((r) => relayServer.close(() => r()));
        }
    }

    return { state, httpServer, relayServer, httpPort, relayPort, close };
}

if (require.main === module) {
    const config = loadConfig();
    startServer(config)
        .then((handle) => {
            const shutdown = () => {
                console.log('[party] shutting down');
                handle.close().then(() => process.exit(0));
            };
            process.on('SIGINT', shutdown);
            process.on('SIGTERM', shutdown);
        })
        .catch((e) => {
            console.error(`[party] failed to start: ${e.message}`);
            process.exit(1);
        });
}

module.exports = { startServer };
