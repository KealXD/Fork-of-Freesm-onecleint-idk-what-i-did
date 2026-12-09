// SPDX-License-Identifier: GPL-3.0-only
/*
 * World relay: one Durable Object per joining connection.
 *
 * The host's launcher and the guest's launcher each open a WebSocket to /v1/relay/<conn>, proving who
 * they are with the secret the hub gave them. Binary messages are passed straight to the other side,
 * so the Minecraft connection runs end to end (encryption and login checks included) through it.
 */

import { DurableObject } from 'cloudflare:workers';

const PAIR_TIMEOUT = 60 * 1000; // both sides must arrive within a minute
const MAX_BUFFER = 8 * 1024 * 1024;

export class Relay extends DurableObject {
    constructor(ctx, env) {
        super(ctx, env);
        this.pending = { host: [], guest: [] };
        this.pendingBytes = 0;
    }

    async fetch(request) {
        const url = new URL(request.url);
        if (url.pathname === '/internal/setup' && request.method === 'POST') {
            const b = await request.json();
            await this.ctx.storage.put('secrets', { host: String(b.host), guest: String(b.guest) });
            await this.ctx.storage.setAlarm(Date.now() + PAIR_TIMEOUT);
            return new Response('ok');
        }

        if ((request.headers.get('Upgrade') || '').toLowerCase() !== 'websocket') {
            return new Response('expected websocket', { status: 426 });
        }
        const secrets = await this.ctx.storage.get('secrets');
        const role = url.searchParams.get('role');
        const secret = url.searchParams.get('secret') || '';
        if (!secrets || (role !== 'host' && role !== 'guest') || secrets[role] !== secret) {
            return new Response('unknown connection', { status: 403 });
        }
        if (this.ctx.getWebSockets(role).length) {
            return new Response('already connected', { status: 409 });
        }
        const pair = new WebSocketPair();
        const [client, server] = Object.values(pair);
        this.ctx.acceptWebSocket(server, [role]);
        const other = this.peer(role);
        if (other) {
            server.send('paired');
            other.send('paired');
            await this.ctx.storage.deleteAlarm();
            // Deliver anything the other side sent while we were connecting.
            for (const m of this.pending[role === 'host' ? 'guest' : 'host']) server.send(m);
            this.pending = { host: [], guest: [] };
            this.pendingBytes = 0;
        }
        return new Response(null, { status: 101, webSocket: client });
    }

    peer(role) {
        const list = this.ctx.getWebSockets(role === 'host' ? 'guest' : 'host').filter((w) => w.readyState === 1);
        return list.length ? list[0] : null;
    }

    roleOf(ws) {
        const tags = this.ctx.getTags(ws);
        return tags.includes('host') ? 'host' : 'guest';
    }

    async webSocketMessage(ws, message) {
        if (typeof message === 'string') {
            return; // control text ("ping") needs no forwarding
        }
        const role = this.roleOf(ws);
        const other = this.peer(role);
        if (other) {
            other.send(message);
            return;
        }
        this.pendingBytes += message.byteLength;
        if (this.pendingBytes > MAX_BUFFER) {
            this.closeAll(1011, 'peer too slow');
            return;
        }
        this.pending[role].push(message);
    }

    async webSocketClose(ws, code, reason) {
        this.closeAll(1000, reason || 'closed');
    }

    async webSocketError() {
        this.closeAll(1011, 'error');
    }

    closeAll(code, reason) {
        for (const w of this.ctx.getWebSockets()) {
            try {
                w.close(code, String(reason).slice(0, 100));
            } catch {
                // already closed
            }
        }
        this.ctx.storage.deleteAll();
    }

    async alarm() {
        // Nobody paired in time: forget this connection.
        this.closeAll(1000, 'timeout');
    }
}
