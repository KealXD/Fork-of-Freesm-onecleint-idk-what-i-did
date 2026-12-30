// SPDX-License-Identifier: GPL-3.0-only
// Makes a new activation code for premium, or takes your own (node scripts/premium-code.js "MY CODE"), and shows the hash to
// put in the server's secret PREMIUM_CODES (npx wrangler secret put PREMIUM_CODES). Capitals, spaces and dashes don't matter.
import { randomInt } from 'node:crypto';
import { premiumHash } from '../src/auth.js';

const letters = 'ABCDEFGHJKMNPQRSTVWXYZ23456789';
const part = () => Array.from({ length: 4 }, () => letters[randomInt(letters.length)]).join('');
const code = process.argv[2] || `BRTHRHD-${part()}-${part()}-${part()}-${part()}`;
console.log(`code (keep it to yourself): ${code}`);
console.log(`hash (for PREMIUM_CODES):   ${await premiumHash(code)}`);
