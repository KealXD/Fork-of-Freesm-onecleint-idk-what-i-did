// SPDX-License-Identifier: GPL-3.0-only
/*
 * World relay: one Durable Object per joining connection.
 *
 * The host's launcher and the guest's launcher each open a WebSocket to /v1/relay/<conn>, proving who
 * they are with the secret the hub gave them. Binary messages are passed straight to the other side,
 * so the Minecraft connection runs end to end (encryption and login checks included) through it.
 *
 * Resumable links (both launchers connect with v=2): if one side's connection drops, the other stays open for
 * RESUME_GRACE while the dropped side reconnects with the same secret. Each binary message then starts with its
 * 8-byte stream position and the launchers trade "ack N" / "resume N", so whatever was lost is sent again and the
 * game never notices. Data for a side that is away is dropped here: the sender still has it.
 */

import { DurableObject } from 'cloudflare:workers';

const PAIR_TIMEOUT = 60 * 1000; // both sides must arrive within a minute
const MAX_BUFFER = 8 * 1024 * 1024;
const RESUME_GRACE = 20 * 1000; // how long a resumable link waits for a dropped side to come back

export class Relay extends DurableObject {
    constructor(ctx, env) {
        super(ctx, env);
        // keep-alives are answered without waking the object
        this.ctx.setWebSocketAutoResponse(new WebSocketRequestResponsePair('ping', 'pong'));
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
        const v2 = url.searchParams.get('v') === '2';
        const state = (await this.ctx.storage.get('state')) || {};
        for (const old of this.ctx.getWebSockets(role)) {
            // a resumable side coming back while we still hold its dead connection: replace it
            if (!state.resumable || !v2) return new Response('already connected', { status: 409 });
            try {
                old.serializeAttachment({ replaced: true });
                old.close(4000, 'replaced');
            } catch {
                // already gone
            }
        }
        if (state.paired && !state.resumable) {
            return new Response('already connected', { status: 409 });
        }
        const pair = new WebSocketPair();
        const [client, server] = Object.values(pair);
        this.ctx.acceptWebSocket(server, v2 ? [role, 'v2'] : [role]);
        const other = this.peer(role);
        if (other) {
            const resumable = v2 && this.ctx.getTags(other).includes('v2');
            if (!state.paired) await this.ctx.storage.put('state', { paired: true, resumable });
            const hello = resumable ? 'paired v2' : 'paired';
            server.send(hello);
            other.send(hello);
            await this.ctx.storage.deleteAlarm();
            if (resumable && state.paired) return new Response(null, { status: 101, webSocket: client });
            // Deliver anything the other side sent while we were connecting.
            for (const m of this.pending[role === 'host' ? 'guest' : 'host']) server.send(m);
            this.pending = { host: [], guest: [] };
            this.pendingBytes = 0;
        }
        return new Response(null, { status: 101, webSocket: client });
    }

    peer(role) {
        const list = this.ctx
            .getWebSockets(role === 'host' ? 'guest' : 'host')
            .filter((w) => w.readyState === 1 && !(w.deserializeAttachment() || {}).replaced);
        return list.length ? list[0] : null;
    }

    roleOf(ws) {
        const tags = this.ctx.getTags(ws);
        return tags.includes('host') ? 'host' : 'guest';
    }

    async webSocketMessage(ws, message) {
        const role = this.roleOf(ws);
        const other = this.peer(role);
        if (typeof message === 'string') {
            // resumable links trade "ack N" and "resume N"; anything else is ours alone
            if (other && (message.startsWith('ack ') || message.startsWith('resume '))) other.send(message);
            return;
        }
        if (other) {
            other.send(message);
            return;
        }
        const state = (await this.ctx.storage.get('state')) || {};
        if (state.resumable) return; // the sender sends it again once the other side is back
        this.pendingBytes += message.byteLength;
        if (this.pendingBytes > MAX_BUFFER) {
            this.closeAll(1011, 'peer too slow');
            return;
        }
        this.pending[role].push(message);
    }

    async webSocketClose(ws, code, reason) {
        await this.lost(ws, code, reason || 'closed');
    }

    async webSocketError(ws) {
        await this.lost(ws, 1006, 'error');
    }

    async lost(ws, code, reason) {
        if ((ws.deserializeAttachment() || {}).replaced) return;
        const state = (await this.ctx.storage.get('state')) || {};
        if (state.resumable && code !== 1000) {
            // dropped, not closed on purpose: give that side a moment to reconnect
            await this.ctx.storage.setAlarm(Date.now() + RESUME_GRACE);
            return;
        }
        this.closeAll(code === 1000 ? 1000 : 1011, reason);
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
        // Nobody paired in time, or a dropped side never came back: forget this connection.
        if (this.peer('host') && this.peer('guest')) return;
        this.closeAll(1000, 'timeout');
    }
}
