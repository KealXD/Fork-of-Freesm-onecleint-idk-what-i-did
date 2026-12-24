// SPDX-License-Identifier: GPL-3.0-only
// What the tests run: the server, with each request read to its end first. An answer to a request that wasn't (a 401,
// say) breaks the connection inside `wrangler dev`, and up to 4.86, the last for Node 20, the next request is lost: a GET
// hangs for 5 minutes, others get a 503. Cloudflare itself doesn't have this problem.
import worker, { Hub, Relay } from '../src/worker.js';

export { Hub, Relay };

export default {
    async fetch(request, env, ctx) {
        const read = request.body ? new Request(request, { body: await request.arrayBuffer() }) : request;
        return worker.fetch(read, env, ctx);
    },
};
