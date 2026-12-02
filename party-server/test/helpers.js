// SPDX-License-Identifier: GPL-3.0-only
'use strict';

const http = require('node:http');

/** A fake Yggdrasil session server implementing /join and /hasJoined. */
async function startMockSessionServer() {
    const accounts = new Map(); // accessToken -> { uuid, name }
    const joins = new Map(); // serverId -> { uuid, name }
    const server = http.createServer((req, res) => {
        const url = new URL(req.url, 'http://localhost');
        if (req.method === 'POST' && url.pathname === '/join') {
            let raw = '';
            req.on('data', (c) => (raw += c));
            req.on('end', () => {
                const body = JSON.parse(raw || '{}');
                const acc = accounts.get(body.accessToken);
                if (!acc || acc.uuid !== body.selectedProfile) {
                    res.writeHead(403, { 'Content-Type': 'application/json' });
                    res.end(JSON.stringify({ error: 'ForbiddenOperationException', errorMessage: 'Invalid token.' }));
                    return;
                }
                joins.set(body.serverId, acc);
                res.writeHead(204);
                res.end();
            });
            return;
        }
        if (req.method === 'GET' && url.pathname === '/hasJoined') {
            const acc = joins.get(url.searchParams.get('serverId'));
            if (!acc || acc.name.toLowerCase() !== String(url.searchParams.get('username')).toLowerCase()) {
                res.writeHead(204);
                res.end();
                return;
            }
            const textures = Buffer.from(
                JSON.stringify({ textures: { SKIN: { url: `http://skins.test/${acc.name}.png`, metadata: { model: 'slim' } } } }),
            ).toString('base64');
            res.writeHead(200, { 'Content-Type': 'application/json' });
            res.end(JSON.stringify({ id: acc.uuid, name: acc.name, properties: [{ name: 'textures', value: textures }] }));
            return;
        }
        res.writeHead(404);
        res.end();
    });
    await new Promise((r) => server.listen(0, '127.0.0.1', r));
    const base = `http://127.0.0.1:${server.address().port}`;
    return {
        base,
        addAccount(name, uuid, accessToken) {
            accounts.set(accessToken, { uuid, name });
        },
        close: () => new Promise((r) => server.close(r)),
    };
}

/** Minimal SSE reader on top of fetch. */
function openEvents(url, token) {
    const controller = new AbortController();
    const events = [];
    const waiters = [];
    let buffer = '';

    function dispatch(evt) {
        events.push(evt);
        for (let i = waiters.length - 1; i >= 0; i--) {
            const w = waiters[i];
            if (w.match(evt)) {
                waiters.splice(i, 1);
                clearTimeout(w.timer);
                w.resolve(evt);
            }
        }
    }

    const ready = fetch(url, { headers: { Authorization: `Bearer ${token}` }, signal: controller.signal }).then(async (res) => {
        if (res.status !== 200) {
            throw new Error(`events: HTTP ${res.status}`);
        }
        const reader = res.body.getReader();
        const decoder = new TextDecoder();
        (async () => {
            try {
                for (;;) {
                    const { value, done } = await reader.read();
                    if (done) break;
                    buffer += decoder.decode(value, { stream: true });
                    let idx;
                    while ((idx = buffer.indexOf('\n\n')) >= 0) {
                        const block = buffer.slice(0, idx);
                        buffer = buffer.slice(idx + 2);
                        let event = 'message';
                        const data = [];
                        for (const line of block.split('\n')) {
                            if (line.startsWith('event: ')) event = line.slice(7);
                            else if (line.startsWith('data: ')) data.push(line.slice(6));
                        }
                        if (data.length) dispatch({ event, data: JSON.parse(data.join('\n')) });
                    }
                }
            } catch {
                // aborted
            }
        })();
    });

    return {
        ready,
        events,
        waitFor(event, predicate = () => true, timeoutMs = 3000) {
            const match = (e) => e.event === event && predicate(e.data);
            const found = events.find(match);
            if (found) return Promise.resolve(found);
            return new Promise((resolve, reject) => {
                const w = { match, resolve };
                w.timer = setTimeout(() => {
                    waiters.splice(waiters.indexOf(w), 1);
                    reject(new Error(`timed out waiting for ${event}`));
                }, timeoutMs);
                waiters.push(w);
            });
        },
        clear() {
            events.length = 0;
        },
        close() {
            controller.abort();
        },
    };
}

module.exports = { startMockSessionServer, openEvents };
