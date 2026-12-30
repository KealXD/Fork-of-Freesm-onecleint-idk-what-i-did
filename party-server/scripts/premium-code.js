// SPDX-License-Identifier: GPL-3.0-only
// Makes a new activation code for the premium badge and the hash to put in PREMIUM_CODES (wrangler.toml).
import { randomInt } from 'node:crypto';
import { premiumHash } from '../src/auth.js';

const letters = 'ABCDEFGHJKMNPQRSTVWXYZ23456789';
const part = () => Array.from({ length: 4 }, () => letters[randomInt(letters.length)]).join('');
const code = `BRTHRHD-${part()}-${part()}-${part()}-${part()}`;
console.log(`code (keep it to yourself): ${code}`);
console.log(`hash (for PREMIUM_CODES):   ${await premiumHash(code)}`);
