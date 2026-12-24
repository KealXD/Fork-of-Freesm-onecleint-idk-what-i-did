// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics;

import java.net.URI;
import java.net.http.HttpClient;
import java.net.http.HttpRequest;
import java.net.http.HttpResponse;
import java.time.Duration;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.regex.Pattern;

/**
 * Capes players drew themselves in the launcher. Their id is "c_" plus the start of the image's SHA-256, so an id
 * always means the same picture. Your own comes from the file the launcher names in the config; everyone
 * else's is downloaded once from the party server.
 */
public final class CustomCapes {
    private static final Pattern ID = Pattern.compile("c_[0-9a-f]{24}");
    static final int MAX_BYTES = 12 * 1024 * 1024;  // up to 4096x2048 ("4K")
    private static final long RETRY_MS = 120_000;

    private final Map<String, byte[]> images = new ConcurrentHashMap<>();
    private final Map<String, Long> failed = new ConcurrentHashMap<>();
    private final Set<String> wanted = ConcurrentHashMap.newKeySet();

    public static boolean isCustom(String id) {
        return id != null && ID.matcher(id).matches();
    }

    /** PNG bytes, or null while it's still being fetched (or couldn't be). Cheap: render thread. */
    public byte[] get(String id) {
        byte[] png = images.get(id);
        if (png == null) {
            Long f = failed.get(id);
            if (f == null || System.currentTimeMillis() - f > RETRY_MS) wanted.add(id);
        }
        return png;
    }

    boolean has(String id) {
        return images.containsKey(id) || failed.getOrDefault(id, 0L) > System.currentTimeMillis();
    }

    /** The image turned out unusable (not 2:1, too big): don't ask again this session. */
    public void reject(String id) {
        images.remove(id);
        failed.put(id, Long.MAX_VALUE / 2);
    }

    void putLocal(String id, byte[] png) {
        if (isCustom(id) && isPng(png)) {
            images.put(id, png);
            failed.remove(id);
        }
    }

    static boolean isPng(byte[] b) {
        return b != null && b.length > 8 && b.length <= MAX_BYTES && (b[0] & 0xff) == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G';
    }

    /** Store thread: download whatever the render thread asked for. */
    void fetchWanted(HttpClient http, String server) {
        for (String id : wanted) {
            wanted.remove(id);
            if (images.containsKey(id)) continue;
            try {
                HttpRequest req = HttpRequest.newBuilder(URI.create(server + "/v1/cosmetics/capes/" + id + ".png"))
                                      .timeout(Duration.ofSeconds(90))
                                      .header("User-Agent", "BRTHRHD-Cosmetics/1")
                                      .GET()
                                      .build();
                HttpResponse<byte[]> res = http.send(req, HttpResponse.BodyHandlers.ofByteArray());
                if (res.statusCode() != 200 || !isPng(res.body())) throw new IllegalStateException("HTTP " + res.statusCode());
                images.put(id, res.body());
                failed.remove(id);
            } catch (Exception e) {
                failed.put(id, System.currentTimeMillis());
                BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: couldn't fetch cape {}: {}", id, e.toString());
            }
        }
    }
}
