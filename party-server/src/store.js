// SPDX-License-Identifier: GPL-3.0-only
'use strict';

const fs = require('node:fs');
const path = require('node:path');

/**
 * Tiny JSON file store for the data that must survive restarts:
 * known users (so friends can be found by name), friendships and pending friend requests.
 * Everything else (sessions, parties, presence) lives in memory.
 */
class JsonStore {
    constructor(file) {
        this.file = file || null;
        this.data = { users: {}, friends: {}, requests: {} };
        this.timer = null;
    }

    load() {
        if (!this.file) {
            return this;
        }
        try {
            const parsed = JSON.parse(fs.readFileSync(this.file, 'utf8'));
            this.data.users = parsed.users || {};
            this.data.friends = parsed.friends || {};
            this.data.requests = parsed.requests || {};
        } catch (e) {
            if (e.code !== 'ENOENT') {
                console.warn(`[store] could not read ${this.file}: ${e.message}`);
            }
        }
        return this;
    }

    scheduleSave() {
        if (!this.file || this.timer) {
            return;
        }
        this.timer = setTimeout(() => {
            this.timer = null;
            this.saveNow();
        }, 500);
        this.timer.unref();
    }

    saveNow() {
        if (!this.file) {
            return;
        }
        if (this.timer) {
            clearTimeout(this.timer);
            this.timer = null;
        }
        try {
            fs.mkdirSync(path.dirname(this.file), { recursive: true });
            const tmp = `${this.file}.tmp`;
            fs.writeFileSync(tmp, JSON.stringify(this.data));
            fs.renameSync(tmp, this.file);
        } catch (e) {
            console.warn(`[store] could not save ${this.file}: ${e.message}`);
        }
    }
}

module.exports = { JsonStore };
