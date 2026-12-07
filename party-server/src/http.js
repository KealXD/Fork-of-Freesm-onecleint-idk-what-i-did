// SPDX-License-Identifier: GPL-3.0-only
'use strict';

const http = require('node:http');
const crypto = require('node:crypto');
const { PartyError } = require('./state');
const auth = require('./auth');

const MAX_BODY = 16 * 1024;
const CHALLENGE_TTL_MS = 2 * 60 * 1000;
const HEARTBEAT_MS = 15000;

class RateLimiter {
    constructor(limit, windowMs) {
        this.limit = limit;
        this.windowMs = windowMs;
        this.hits = new Map();
        this.timer = setInterval(() => this.prune(), windowMs);
        this.timer.unref();
    }

    take(key) {
        const t = Date.now();
        const list = (this.hits.get(key) || []).filter((x) => t - x < this.windowMs);
        if (list.length >= this.limit) {
            this.hits.set(key, list);
            return false;
        }
        list.push(t);
        this.hits.set(key, list);
        return true;
    }

    prune() {
        const t = Date.now();
        for (const [k, list] of this.hits) {
            if (!list.some((x) => t - x < this.windowMs)) {
                this.hits.delete(k);
            }
        }
    }

    dispose() {
        clearInterval(this.timer);
    }
}

function sendJson(res, status, body) {
    const data = body === undefined ? '' : JSON.stringify(body);
    res.writeHead(status, {
        'Content-Type': 'application/json; charset=utf-8',
        'Cache-Control': 'no-store',
        'Content-Length': Buffer.byteLength(data),
    });
    res.end(data);
}

function readBody(req) {
    return new Promise((resolve, reject) => {
        let size = 0;
        const chunks = [];
        req.on('data', (c) => {
            size += c.length;
            if (size > MAX_BODY) {
                reject(new PartyError(413, 'too_large', 'Request body too large'));
                req.destroy();
                return;
            }
            chunks.push(c);
        });
        req.on('end', () => {
            if (!chunks.length) {
                resolve({});
                return;
            }
            try {
                const parsed = JSON.parse(Buffer.concat(chunks).toString('utf8'));
                resolve(parsed && typeof parsed === 'object' ? parsed : {});
            } catch {
                reject(new PartyError(400, 'bad_json', 'Body must be JSON'));
            }
        });
        req.on('error', reject);
    });
}

function createHttpServer(state, config, { fetchImpl = globalThis.fetch, log = console.log } = {}) {
    const challenges = new Map(); // challengeId -> { serverId, expires }
    const authLimiter = new RateLimiter(30, 60000);
    const apiLimiter = new RateLimiter(240, 60000);
    const providers = config.providers;

    const challengeSweeper = setInterval(() => {
        const t = Date.now();
        for (const [id, c] of challenges) {
            if (c.expires < t) challenges.delete(id);
        }
    }, 30000);
    challengeSweeper.unref();

    function clientIp(req) {
        if (config.trustProxy) {
            const fwd = req.headers['x-forwarded-for'];
            if (typeof fwd === 'string' && fwd) {
                return fwd.split(',')[0].trim();
            }
        }
        return req.socket.remoteAddress || 'unknown';
    }

    function bearer(req, url) {
        const h = req.headers.authorization;
        if (typeof h === 'string' && h.startsWith('Bearer ')) {
            return h.slice(7).trim();
        }
        return url.searchParams.get('token') || '';
    }

    function info() {
        return {
            name: config.serverName,
            version: 1,
            providers: Object.entries(providers).map(([id, p]) => ({ id, name: p.name, authlibInjector: p.authlibInjector || null })),
            allowOffline: !!config.allowOffline,
            maxPartySize: state.maxPartySize,
            relay: state.relayInfo,
        };
    }

    async function issueSession(res, profile) {
        const user = state.upsertUser(profile);
        const token = state.createSession(user.id);
        log(`[auth] ${user.name} (${user.provider}) signed in`);
        sendJson(res, 200, { token, me: state.publicProfile(user) });
    }

    // Routes that need a session receive (userId, body, url)
    const authed = {
        'GET /api/v1/state': (u) => state.snapshot(u),
        'POST /api/v1/auth/logout': (u, b, url, token) => {
            state.deleteSession(token);
            return { ok: true };
        },
        'POST /api/v1/presence': (u, b) => {
            state.setPresence(u, b);
            return { ok: true };
        },
        'POST /api/v1/friends/request': (u, b) => state.requestFriend(u, { id: b.id, name: b.name }),
        'POST /api/v1/friends/accept': (u, b) => {
            state.acceptFriend(u, String(b.id || ''));
            return { ok: true };
        },
        'POST /api/v1/friends/decline': (u, b) => {
            state.declineFriend(u, String(b.id || ''));
            return { ok: true };
        },
        'POST /api/v1/friends/remove': (u, b) => {
            state.removeFriend(u, String(b.id || ''));
            return { ok: true };
        },
        'POST /api/v1/party/create': (u) => state.partyView(u, state.createParty(u)),
        'POST /api/v1/party/invite': (u, b) => state.inviteToParty(u, { id: b.id, name: b.name }),
        'POST /api/v1/party/accept': (u, b) => state.partyView(u, state.acceptInvite(u, String(b.inviteId || ''))),
        'POST /api/v1/party/decline': (u, b) => {
            state.declineInvite(u, String(b.inviteId || ''));
            return { ok: true };
        },
        'POST /api/v1/party/join': (u, b) => state.partyView(u, state.joinByCode(u, b.code)),
        'POST /api/v1/party/leave': (u) => {
            state.leaveParty(u);
            return { ok: true };
        },
        'POST /api/v1/party/kick': (u, b) => {
            state.kick(u, String(b.id || ''));
            return { ok: true };
        },
        'POST /api/v1/party/promote': (u, b) => {
            state.promote(u, String(b.id || ''));
            return { ok: true };
        },
        'POST /api/v1/party/settings': (u, b) => state.partyView(u, state.updatePartySettings(u, { open: b.open, target: b.target })),
        'POST /api/v1/party/ready': (u, b) => {
            state.setReady(u, !!b.ready);
            return { ok: true };
        },
        'POST /api/v1/party/chat': (u, b) => state.chat(u, b.text),
        'POST /api/v1/party/launch': (u, b) => state.partyLaunch(u, b),
        'POST /api/v1/world/host': (u, b, url, token, ip) =>
            state.hostWorld(u, { name: b.name, access: b.access, port: b.port, lan: b.lan, directPort: b.directPort }, ip),
        'POST /api/v1/world/stop': (u) => {
            state.stopWorld(u);
            return { ok: true };
        },
        'POST /api/v1/world/connect': (u, b, url, token, ip) => {
            if (!state.relayInfo || !state.relayInfo.enabled) {
                throw new PartyError(503, 'relay_disabled', 'World hosting is disabled on this server.');
            }
            return state.connectWorld(u, String(b.hostId || ''), ip);
        },
        'POST /api/v1/world/direct': (u, b) => {
            state.directJoined(u, b.connId);
            return { ok: true };
        },
    };

    async function handle(req, res) {
        const url = new URL(req.url, 'http://localhost');
        const key = `${req.method} ${url.pathname}`;
        const ip = clientIp(req);

        if (key === 'GET /' || key === 'GET /healthz') {
            sendJson(res, 200, { ok: true, name: config.serverName, service: 'freesm-party-server' });
            return;
        }
        if (key === 'GET /api/v1/info') {
            sendJson(res, 200, info());
            return;
        }

        if (key.startsWith('POST /api/v1/auth/') && key !== 'POST /api/v1/auth/logout') {
            if (!authLimiter.take(ip)) {
                throw new PartyError(429, 'rate_limited', 'Too many sign-in attempts, try again in a minute.');
            }
            const body = await readBody(req);
            if (key === 'POST /api/v1/auth/challenge') {
                const challengeId = crypto.randomBytes(16).toString('hex');
                const serverId = crypto.randomBytes(20).toString('hex');
                challenges.set(challengeId, { serverId, expires: Date.now() + CHALLENGE_TTL_MS });
                sendJson(res, 200, { challengeId, serverId, expiresIn: CHALLENGE_TTL_MS / 1000 });
                return;
            }
            if (key === 'POST /api/v1/auth/verify') {
                const challenge = challenges.get(String(body.challengeId || ''));
                challenges.delete(String(body.challengeId || ''));
                if (!challenge || challenge.expires < Date.now()) {
                    throw new PartyError(400, 'bad_challenge', 'Challenge expired, please retry.');
                }
                const providerId = String(body.provider || '');
                const provider = providers[providerId];
                if (!provider) {
                    throw new PartyError(400, 'unknown_provider', `This server does not accept "${providerId}" accounts.`);
                }
                if (!auth.isPlausibleUsername(body.username)) {
                    throw new PartyError(400, 'bad_username', 'Invalid username.');
                }
                const profile = await auth.verifyHasJoined(provider, body.username, challenge.serverId, { fetchImpl });
                if (!profile) {
                    throw new PartyError(401, 'not_verified', `${provider.name} could not confirm that you own this account. Try refreshing the account.`);
                }
                await issueSession(res, { provider: providerId, ...profile, verified: true });
                return;
            }
            if (key === 'POST /api/v1/auth/offline') {
                if (!config.allowOffline) {
                    throw new PartyError(403, 'offline_disabled', 'This party server does not accept offline accounts.');
                }
                if (!auth.isValidOfflineName(body.username)) {
                    throw new PartyError(400, 'bad_username', 'Offline names must be 1-16 letters, digits or _.');
                }
                await issueSession(res, { provider: 'offline', uuid: auth.offlineUuid(body.username), name: body.username, verified: false });
                return;
            }
            throw new PartyError(404, 'not_found', 'Not found');
        }

        const token = bearer(req, url);
        const userId = state.resolveSession(token);

        if (key === 'GET /api/v1/events') {
            if (!userId) {
                throw new PartyError(401, 'unauthorized', 'Session expired');
            }
            openEventStream(req, res, userId);
            return;
        }

        const handler = authed[key];
        if (!handler) {
            throw new PartyError(404, 'not_found', 'Not found');
        }
        if (!userId) {
            throw new PartyError(401, 'unauthorized', 'Session expired');
        }
        if (!apiLimiter.take(userId)) {
            throw new PartyError(429, 'rate_limited', 'Too many requests.');
        }
        const body = req.method === 'POST' ? await readBody(req) : {};
        const result = await handler(userId, body, url, token, ip);
        sendJson(res, 200, result === undefined ? { ok: true } : result);
    }

    function openEventStream(req, res, userId) {
        req.socket.setKeepAlive(true, 30000);
        req.socket.setNoDelay(true);
        req.socket.setTimeout(0);
        res.writeHead(200, {
            'Content-Type': 'text/event-stream; charset=utf-8',
            'Cache-Control': 'no-cache, no-transform',
            Connection: 'keep-alive',
            'X-Accel-Buffering': 'no',
        });
        res.write('retry: 3000\n\n');
        const stream = {
            send(event, data) {
                res.write(`event: ${event}\ndata: ${JSON.stringify(data)}\n\n`);
            },
            close() {
                res.end();
            },
        };
        const heartbeat = setInterval(() => res.write(': ping\n\n'), HEARTBEAT_MS);
        heartbeat.unref();
        state.attachStream(userId, stream);
        const cleanup = () => {
            clearInterval(heartbeat);
            state.detachStream(userId, stream);
        };
        req.on('close', cleanup);
    }

    const server = http.createServer((req, res) => {
        handle(req, res).catch((e) => {
            if (res.headersSent) {
                res.end();
                return;
            }
            if (e instanceof PartyError) {
                sendJson(res, e.status, { error: e.code, message: e.message });
            } else {
                log(`[http] ${req.method} ${req.url} failed: ${e && e.stack ? e.stack : e}`);
                sendJson(res, 500, { error: 'internal', message: 'Internal server error' });
            }
        });
    });
    server.keepAliveTimeout = 65000;
    server.requestTimeout = 0; // event streams are long-lived
    server.on('close', () => {
        clearInterval(challengeSweeper);
        authLimiter.dispose();
        apiLimiter.dispose();
    });
    return server;
}

module.exports = { createHttpServer, RateLimiter };
