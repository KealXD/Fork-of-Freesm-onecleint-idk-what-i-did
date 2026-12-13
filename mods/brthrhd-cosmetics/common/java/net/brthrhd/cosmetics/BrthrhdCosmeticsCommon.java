// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics;

import java.nio.file.Path;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

public final class BrthrhdCosmeticsCommon {
    public static final String MOD_ID = "brthrhd_cosmetics";
    public static final Logger LOG = LoggerFactory.getLogger("BRTHRHD Cosmetics");
    private static CosmeticsStore store;
    private static MessageInbox inbox;

    private BrthrhdCosmeticsCommon() {}

    public static void init(Path configDir) {
        Status.init(configDir);
        store = new CosmeticsStore(configDir.resolve("brthrhd-cosmetics.json"));
        inbox = new MessageInbox(configDir);
        LOG.info("BRTHRHD Cosmetics ready");
    }

    private static volatile boolean reported;
    /** Set by the game-version code: shows a line in chat (render thread). */
    public static volatile java.util.function.Consumer<String> chat = s -> {};

    /** Something went wrong while drawing cosmetics: log it once, the game carries on without them for that player. */
    public static void failedOnce(Throwable t) {
        if (reported) return;
        reported = true;
        Status.error(t);
        try {
            chat.accept("[BRTHRHD] Cosmetics couldn't be drawn (" + t.getClass().getSimpleName() + "). Details are in the launcher's Cosmetics tab.");
        } catch (Throwable ignored) {
        }
        LOG.error("BRTHRHD Cosmetics hit a problem and skips cosmetics where it happens (reported once)", t);
    }

    public static MessageInbox inbox() {
        return inbox;
    }

    public static CosmeticsStore store() {
        return store;
    }
}
