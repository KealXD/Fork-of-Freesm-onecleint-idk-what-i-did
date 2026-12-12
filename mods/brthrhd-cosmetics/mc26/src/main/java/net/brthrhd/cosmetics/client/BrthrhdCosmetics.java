// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.fabricmc.api.ClientModInitializer;
import net.fabricmc.loader.api.FabricLoader;

public final class BrthrhdCosmetics implements ClientModInitializer {
    @Override
    public void onInitializeClient() {
        BrthrhdCosmeticsCommon.init(FabricLoader.getInstance().getConfigDir());
    }
}
