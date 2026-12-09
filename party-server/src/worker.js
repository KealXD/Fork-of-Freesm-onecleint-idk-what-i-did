// SPDX-License-Identifier: GPL-3.0-only
/*
 * BRTHRHD party server, made to run free on Cloudflare Workers.
 * Everything goes to the single party hub, except world relay connections, which get their own object.
 */

export { Hub } from './hub.js';
export { Relay } from './relay.js';

export default {
    async fetch(request, env) {
        const url = new URL(request.url);
        const parts = url.pathname.split('/').filter(Boolean);
        if (parts[0] === 'v1' && parts[1] === 'relay') {
            const conn = parts[2] || '';
            if (!/^[0-9a-f]{32}$/.test(conn)) {
                return new Response('bad connection id', { status: 400 });
            }
            return env.RELAY.get(env.RELAY.idFromName(conn)).fetch(request);
        }
        return env.HUB.get(env.HUB.idFromName('main')).fetch(request);
    },
};
