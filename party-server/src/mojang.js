// SPDX-License-Identifier: GPL-3.0-only
/*
 * Proof of a Microsoft account that needs no answer from Mojang.
 *
 * Mojang refuses every request that comes from Cloudflare Workers (403), so "hasJoined" can't be asked from here. The launcher
 * brings what Mojang has signed instead:
 *   - the player certificate (what the game signs chat with): a key pair of the account, whose public half Mojang signs
 *     together with the account's UUID and the time it ends. The launcher signs our challenge with the private half.
 *   - the profile's "textures" property, signed by Mojang too: it has the name and the skin.
 * Neither the access token nor the private key ever gets here.
 */
import { decodeTextures, normalizeUuid } from './auth.js';

/**
 * Mojang's public keys, from https://api.minecraftservices.com/publickeys (2027-01-01). If Mojang ever changes them, set the
 * variable MOJANG_KEYS to what that address answers, or renew them here.
 */
const KEYS = {
    playerCertificateKeys: [
        'MIICIjANBgkqhkiG9w0BAQEFAAOCAg8AMIICCgKCAgEAylB4B6m5lz7jwrcFz6Fd/fnfUhcvlxsTSn5kIK/2aGG1C3kMy4VjhwlxF6BFUSnfxhNswPjh3ZitkBxEAFY25uzkJFRwHwVA9mdwjashXILtR6OqdLXXFVyUPIURLOSWqGNBtb08EN5fMnG8iFLgEJIBMxs9BvF3s3/FhuHyPKiVTZmXY0WY4ZyYqvoKR+XjaTRPPvBsDa4WI2u1zxXMeHlodT3lnCzVvyOYBLXL6CJgByuOxccJ8hnXfF9yY4F0aeL080Jz/3+EBNG8RO4ByhtBf4Ny8NQ6stWsjfeUIvH7bU/4zCYcYOq4WrInXHqS8qruDmIl7P5XXGcabuzQstPf/h2CRAUpP/PlHXcMlvewjmGU6MfDK+lifScNYwjPxRo4nKTGFZf/0aqHCh/EAsQyLKrOIYRE0lDG3bzBh8ogIMLAugsAfBb6M3mqCqKaTMAf/VAjh5FFJnjS+7bE+bZEV0qwax1CEoPPJL1fIQjOS8zj086gjpGRCtSy9+bTPTfTR/SJ+VUB5G2IeCItkNHpJX2ygojFZ9n5Fnj7R9ZnOM+L8nyIjPu3aePvtcrXlyLhH/hvOfIOjPxOlqW+O5QwSFP4OEcyLAUgDdUgyW36Z5mB285uKW/ighzZsOTevVUG2QwDItObIV6i8RCxFbN2oDHyPaO5j1tTaBNyVt8CAwEAAQ==',
        'MIICIjANBgkqhkiG9w0BAQEFAAOCAg8AMIICCgKCAgEAt4t9NPuu7cktclnaH7eZj0omkLcJHeLz5MKsyJEntHZ0INtuBjSSul3Pp3pBeJN8k3ADdcdBLUN90bcAi7WsQqTx3Ft363q3W7TbM8j2iTEdp/0uVspoRt/DP1tkaWFs/w2WwUv9jbVoBUzfUc4pSTIxRwdjmqjZQfvjwKNDbOx3IhP2H0WXodbISejPi1wBZqNW4m1rnZAXp/EpUguxA8mobCa4vUCBkyFDyXdl69/wUSJHyCPmgcMJ364OlAhIqtwVPShBZObvrK/f0BYk6ShJD3N7TFDatSYsIIdcTKRknaIm91s+EsMrdB9U4Yw+ZJ/pyCB4S3vk8zfDCnb0DWIxYH3/EMzaxl77djmTmMzi/JDITup5z3jfWtRZmrAhU2/+W5IO5hEpo3/bCS9PXIY5xb41Lmp2ZO8dXKtyD66Chchy0W129n8vPl2GIruOdrxsjZAHnneyAb9jm0uaGaphwnEnuecX/qgHY6ZMtayvLLsPst8PO6R1vufMy8WqjK+j7LnC1krL7CPDg0NEhyQTmw5l+NCNjSlvB1juM9V4PARg0bYCOkGXm7ydRCjSSH8CJXZpwnd5cBB5WKAX3KPzutRgMi/LFwNSMZzFuUyXaYOZPpD259yqph1LmGqegEdDriACVU+dVEONFMm8eIuBofe7ljmsAFKW9BINwK0CAwEAAQ==',
    ],
    profilePropertyKeys: [
        'MIICIjANBgkqhkiG9w0BAQEFAAOCAg8AMIICCgKCAgEAylB4B6m5lz7jwrcFz6Fd/fnfUhcvlxsTSn5kIK/2aGG1C3kMy4VjhwlxF6BFUSnfxhNswPjh3ZitkBxEAFY25uzkJFRwHwVA9mdwjashXILtR6OqdLXXFVyUPIURLOSWqGNBtb08EN5fMnG8iFLgEJIBMxs9BvF3s3/FhuHyPKiVTZmXY0WY4ZyYqvoKR+XjaTRPPvBsDa4WI2u1zxXMeHlodT3lnCzVvyOYBLXL6CJgByuOxccJ8hnXfF9yY4F0aeL080Jz/3+EBNG8RO4ByhtBf4Ny8NQ6stWsjfeUIvH7bU/4zCYcYOq4WrInXHqS8qruDmIl7P5XXGcabuzQstPf/h2CRAUpP/PlHXcMlvewjmGU6MfDK+lifScNYwjPxRo4nKTGFZf/0aqHCh/EAsQyLKrOIYRE0lDG3bzBh8ogIMLAugsAfBb6M3mqCqKaTMAf/VAjh5FFJnjS+7bE+bZEV0qwax1CEoPPJL1fIQjOS8zj086gjpGRCtSy9+bTPTfTR/SJ+VUB5G2IeCItkNHpJX2ygojFZ9n5Fnj7R9ZnOM+L8nyIjPu3aePvtcrXlyLhH/hvOfIOjPxOlqW+O5QwSFP4OEcyLAUgDdUgyW36Z5mB285uKW/ighzZsOTevVUG2QwDItObIV6i8RCxFbN2oDHyPaO5j1tTaBNyVt8CAwEAAQ==',
        'MIICIjANBgkqhkiG9w0BAQEFAAOCAg8AMIICCgKCAgEAra4Y2wu3rWEW7cDTDRRd4IvUD140Y12SaG3k4V3UwT/pDnnX5itOcYiZA0qf4VCpJDp2PifOL+Pr/ph/G9/6ZoIxkBeGENo+S7i9BqizJy9cmZocpyx+RkZaw9+frCGNLuYLrxziNWiXFACJSg2mHACR7+6NkGN8d/16/3PxMnvGSyLT7JKGUgqj1Q3oW7k+NLXR9sw6oRELOcnUvZVa2bcglv8vlcyPqqnBhydLfHI85Z5WnIYZviZ3Bb4dv5Fme726BGOtEY7kz40RfiwjT3xYKYKPJUS3/crPX6eugmWyrWdddKaePrW88bp17Z5NIStlJ5KJJk4coha8O+P7onDqmbHwLqPTeR51njkgZ+DJWT6fz8ku9OWQn6I/FxqN14iYIghDJijmKvEwsI7FJ5X2ttPXEvBYLmpj2j0lQQcUIqH7hkiZ+mCW0GYawJgbAeNAraM9sP+76MyAGITtAsXv1IQmah+7OeDJOToG2Kb1Dl0Va+HiP9MPpcnO7kbn6dqAyhNvRNmHnsUOiEcLhW9Rk7xz87IBV/cGKbUDgxu8cYY0P512DWt5+Jmr8W10FDFdLmkJt1taWxNxApM2CiFPCimk02koyLZDW9nqpWNw6qS/TOYPdz438qEuamtYUJ+u6WhBjK8xAJEAt5k3gDKX+nlTiG3N6se09D62fS8CAwEAAQ==',
    ],
};

/** How old the signed profile may be: it is fetched during the sign-in, but clocks differ */
const PROFILE_MAX_AGE = 24 * 3600 * 1000;
const CLOCK_SLACK = 10 * 60 * 1000;

const RSA = 'RSASSA-PKCS1-v1_5';

/** The keys to check with; `text` is the variable MOJANG_KEYS, if there is one. */
export function mojangKeys(text) {
    if (!text) return KEYS;
    const given = JSON.parse(text);
    const keys = (name) => given[name].map((k) => (typeof k === 'string' ? k : k.publicKey));
    return { playerCertificateKeys: keys('playerCertificateKeys'), profilePropertyKeys: keys('profilePropertyKeys') };
}

/** What the launcher signs: only good for this server and this challenge, and nothing like a chat message. */
export function signInText(host, serverId) {
    return `brthrhd-party sign-in\n${host}\n${serverId}`;
}

function bytesOf(base64) {
    return Uint8Array.from(atob(base64), (c) => c.charCodeAt(0));
}

/** Mojang labels it "RSA PUBLIC KEY", but it is a SubjectPublicKeyInfo. */
function keyBytes(pem) {
    return bytesOf(pem.replace(/-----[A-Z ]+-----/g, '').replace(/\s+/g, ''));
}

async function signedBy(keys, signature, data) {
    for (const key of keys) {
        const k = await crypto.subtle.importKey('spki', bytesOf(key), { name: RSA, hash: 'SHA-1' }, false, ['verify']);
        if (await crypto.subtle.verify(RSA, k, signature, data)) return true;
    }
    return false;
}

/**
 * Returns { uuid, name, skinUrl, slim }, or null if anything about the proof isn't right.
 * proof: { uuid, public_key, expires_at, key_signature, signature, profile, profile_signature }
 */
export async function verifyProof(proof, host, serverId, keys, now = Date.now()) {
    try {
        const uuid = normalizeUuid(proof.uuid);
        // Java's Instant.toEpochMilli(): anything finer than a millisecond is cut off
        const expires = Date.parse(String(proof.expires_at).replace(/(\.\d{3})\d+/, '$1'));
        if (!uuid || !(expires > now)) return null;

        const publicKey = keyBytes(proof.public_key);
        const payload = new Uint8Array(24 + publicKey.length);
        for (let i = 0; i < 16; i++) payload[i] = parseInt(uuid.slice(2 * i, 2 * i + 2), 16);
        new DataView(payload.buffer).setBigInt64(16, BigInt(expires));
        payload.set(publicKey, 24);
        if (!(await signedBy(keys.playerCertificateKeys, bytesOf(proof.key_signature), payload))) return null;

        const own = await crypto.subtle.importKey('spki', publicKey, { name: RSA, hash: 'SHA-256' }, false, ['verify']);
        const text = new TextEncoder().encode(signInText(host, serverId));
        if (!(await crypto.subtle.verify(RSA, own, bytesOf(proof.signature), text))) return null;

        if (!(await signedBy(keys.profilePropertyKeys, bytesOf(proof.profile_signature), new TextEncoder().encode(proof.profile)))) return null;
        const profile = JSON.parse(new TextDecoder().decode(bytesOf(proof.profile)));
        const age = now - profile.timestamp;
        if (normalizeUuid(profile.profileId) !== uuid || typeof profile.profileName !== 'string') return null;
        if (!(age < PROFILE_MAX_AGE && age > -CLOCK_SLACK)) return null;
        return { uuid, name: profile.profileName, ...decodeTextures([{ name: 'textures', value: proof.profile }]) };
    } catch {
        return null; // something in it isn't what it should be
    }
}
