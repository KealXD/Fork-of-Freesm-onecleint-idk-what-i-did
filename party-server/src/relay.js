// SPDX-License-Identifier: GPL-3.0-only
'use strict';

const net = require('node:net');
const crypto = require('node:crypto');

/*
 * TCP relay used to join a friend's "Open to LAN" world without port forwarding.
 *
 * Both launchers connect here and send one header line:
 *     MCPARTY1 <connId> <token>\n
 * The guest's launcher received (connId, guestToken) from POST /world/connect, the host's launcher
 * received (connId, hostToken) through its event stream. Once both sides are present the relay answers
 * "OK\n" to each of them and then copies bytes in both directions. Minecraft's own encryption and
 * session checks run end to end, the relay only sees ciphertext after the login handshake.
 */

function safeEqual(a, b) {
    if (typeof a !== 'string' || typeof b !== 'string' || a.length !== b.length) {
        return false;
    }
    return crypto.timingSafeEqual(Buffer.from(a), Buffer.from(b));
}

function createRelayServer(state, { headerTimeoutMs = 10000, log = () => {} } = {}) {
    function pair(conn) {
        conn.paired = true;
        clearTimeout(conn.expireTimer);
        const { host, guest } = conn;
        host.write('OK\n');
        guest.write('OK\n');
        if (conn.hostRest && conn.hostRest.length) guest.write(conn.hostRest);
        if (conn.guestRest && conn.guestRest.length) host.write(conn.guestRest);
        host.pipe(guest);
        guest.pipe(host);
        host.resume();
        guest.resume();
        log(`[relay] tunnel ${conn.id.slice(0, 6)} opened (${conn.guestId} -> ${conn.hostId})`);
    }

    const server = net.createServer((socket) => {
        socket.setNoDelay(true);
        socket.setTimeout(headerTimeoutMs);
        socket.on('timeout', () => socket.destroy());
        socket.on('error', () => {});
        let buf = Buffer.alloc(0);

        const onData = (chunk) => {
            buf = Buffer.concat([buf, chunk]);
            const nl = buf.indexOf(0x0a);
            if (nl < 0) {
                if (buf.length > 512) socket.destroy();
                return;
            }
            socket.off('data', onData);
            socket.pause();
            socket.setTimeout(0);
            const [magic, connId, token] = buf.subarray(0, nl).toString('utf8').trim().split(' ');
            const rest = buf.subarray(nl + 1);
            const conn = magic === 'MCPARTY1' ? state.conns.get(connId) : null;
            if (!conn) {
                socket.end('ERR unknown\n');
                return;
            }
            let role = null;
            if (safeEqual(token, conn.hostToken)) role = 'host';
            else if (safeEqual(token, conn.guestToken)) role = 'guest';
            if (!role || conn[role]) {
                socket.end('ERR denied\n');
                return;
            }
            conn[role] = socket;
            conn[`${role}Rest`] = rest;
            const close = () => state.closeConn(connId);
            socket.on('close', close);
            socket.on('error', close);
            if (conn.host && conn.guest) {
                pair(conn);
            }
        };
        socket.on('data', onData);
    });
    return server;
}

module.exports = { createRelayServer };
