// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.Status;
import net.fabricmc.api.ClientModInitializer;
import net.fabricmc.loader.api.FabricLoader;

public final class BrthrhdCosmetics implements ClientModInitializer {
    @Override
    public void onInitializeClient() {
        BrthrhdCosmeticsCommon.init(FabricLoader.getInstance().getConfigDir());
        BrthrhdCosmeticsCommon.chat = Notice::chat;
        FabricLoader loader = FabricLoader.getInstance();
        Status.versions(loader.getModContainer("minecraft").map(m -> m.getMetadata().getVersion().getFriendlyString()).orElse(""),
                        loader.getModContainer(BrthrhdCosmeticsCommon.MOD_ID).map(m -> m.getMetadata().getVersion().getFriendlyString()).orElse(""));
        if (loader.isModLoaded("oneconfig")) {
            try {
                // its own class, so the mod still loads without V Config
                Class.forName("net.brthrhd.cosmetics.vconfig.CosmeticsVConfig").getMethod("register").invoke(null);
            } catch (Throwable t) {
                BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: no V Config page ({})", t.toString());
            }
        }
    }
}
