// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.vconfig;

import java.util.ArrayList;
import java.util.List;
import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.Catalogue;
import net.brthrhd.cosmetics.CosmeticsStore;
import net.brthrhd.cosmetics.Quickhacks;
import net.brthrhd.cosmetics.Selection;
import org.polyfrost.oneconfig.api.config.v1.Config;
import org.polyfrost.oneconfig.api.config.v1.Property;
import org.polyfrost.oneconfig.api.config.v1.Tree;
import org.polyfrost.oneconfig.api.config.v1.annotations.Dropdown;
import org.polyfrost.oneconfig.api.config.v1.annotations.Switch;

/**
 * The "BRTHRHD Cosmetics" page in V Config. Only loaded when V Config (or OneConfig) is installed.
 * It shows as a full screen wardrobe (CosmeticsWardrobe) where V Config has those, and as the options below elsewhere.
 * The values mirror the launcher's: a change here takes effect at once and is handed back to the launcher, which keeps
 * it, shows it in its Cosmetics tab and sends your picks to the server so other players see them.
 */
@SuppressWarnings("unused")
public final class CosmeticsVConfig extends Config {
    private static final String[] SLOTS = Catalogue.SLOTS;
    private static final String SPINE = "chrono_spine";
    private static final String[] TRAIL_OPTIONS = { "sprintSmear", "smearStyle", "smearFastOnly" };

    @Dropdown(title = "Cape", subcategory = "Wearing", options = { "None" })
    public static int cape = 0;
    @Dropdown(title = "Head", subcategory = "Wearing", options = { "None" })
    public static int head = 0;
    @Dropdown(title = "Back", description = "Wings also take the place of your elytra.", subcategory = "Wearing", options = { "None" })
    public static int back = 0;
    @Dropdown(title = "Arms", subcategory = "Wearing", options = { "None" })
    public static int arms = 0;
    @Dropdown(title = "Legs", subcategory = "Wearing", options = { "None" })
    public static int legs = 0;
    @Dropdown(title = "Neural", description = "Under the skin: nobody sees it. The Netrunner Implant lets you quickhack players near you.", subcategory = "Wearing",
              options = { "None" })
    public static int neural = 0;

    @Switch(title = "Show other players' cosmetics", subcategory = "Display")
    public static boolean showOthers = true;

    @Switch(title = "Sandevistan afterimages when sprinting", subcategory = "Sandevistan")
    public static boolean sprintSmear = true;
    @Dropdown(title = "Afterimage style", description = "Classic: short trail. Surge: long, bright trail.", subcategory = "Sandevistan",
              options = { "Classic", "Surge" })
    public static int smearStyle = 0;
    @Switch(title = "Only when sprinting fast (Speed II)", subcategory = "Sandevistan")
    public static boolean smearFastOnly = false;

    @Dropdown(title = "Your quickhacks last", description = "Set the key in the launcher's Cosmetics tab or on V Config's full page.", subcategory = "Quickhacks",
              options = { "1 second", "2 seconds", "3 seconds", "5 seconds", "8 seconds", "10 seconds" })
    public static int hackTime = 2;
    @Switch(title = "Quickhack HUD", description = "Who went dark and when you can go again, next to your crosshair. Off: your key just does it and shows nothing.",
            subcategory = "Quickhacks")
    public static boolean hackReadout = true;
    @Switch(title = "Quickhack sound", description = "A quiet ding for you when your quickhack hits somebody. Nobody else hears it.", subcategory = "Quickhacks")
    public static boolean hackSound = true;
    @Switch(title = "Others can quickhack you", description = "Off: your screen never goes black, whoever tries.", subcategory = "Quickhacks")
    public static boolean allowHacks = true;

    // read on the render thread, refreshed on the store thread when the launcher changes your capes
    private static final List<List<Catalogue.Item>> ITEMS = new java.util.concurrent.CopyOnWriteArrayList<>();
    /** Set while values are copied in from the launcher, so that isn't taken as a change made here. */
    private static volatile boolean syncing;
    private volatile Runnable refreshWardrobe = () -> {};

    public CosmeticsVConfig() {
        super("brthrhd-cosmetics-vconfig.json", "BRTHRHD Cosmetics", Category.VISUALS);
    }

    /** Called by the mod when V Config is present. */
    public static void register() {
        for (String slot : SLOTS) ITEMS.add(Catalogue.items(slot));
        new CosmeticsVConfig();
    }

    @Override
    protected void initialize(boolean byConfigManager) {
        super.initialize(byConfigManager);
        for (String option : new String[] { "cape", "head", "back", "arms", "legs", "neural", "showOthers", "sprintSmear", "smearStyle", "smearFastOnly",
                                            "hackTime", "hackReadout", "hackSound", "allowHacks" })
            addCallback(option, this::changed);
        addDependency("smearStyle", "sprintSmear");
        addDependency("smearFastOnly", "sprintSmear");
        try {
            // afterimages are only there to set up while you wear what leaves them
            for (String option : TRAIL_OPTIONS)
                getProperty(option).addDisplayCondition(() -> SPINE.equals(id(2, back, "")) ? Property.Display.SHOWN : Property.Display.HIDDEN);
            addCallback("back", this::showTrailOptions);
        } catch (Throwable t) { // another OneConfig: they just stay
            BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: V Config conditions: {}", t.toString());
        }
        CosmeticsStore store = BrthrhdCosmeticsCommon.store();
        if (store != null)
            store.onReload = () -> {
                pull();
                refreshWardrobe.run();
            };
    }

    @Override
    protected void onInitialized(Tree tree) {
        super.onInitialized(tree);
        pull();
        try {
            // the full screen page, which uses these options' values but not their looks
            Runnable[] refresh = new Runnable[1];
            tree.addMetadata("wardrobe", wardrobe(refresh));
            refreshWardrobe = refresh[0];
        } catch (Throwable t) { // an older V Config, or another OneConfig: it shows the options as a list
            BrthrhdCosmeticsCommon.LOG.info("BRTHRHD Cosmetics: this V Config shows cosmetics as a list ({})", t.toString());
        }
    }

    private Object wardrobe(Runnable[] refresh) throws Exception {
        CosmeticsWardrobe page = new CosmeticsWardrobe(this::pull);
        refresh[0] = page::refresh;
        return page;
    }

    /** The choices per slot: the catalogue, and for capes also your own drawn and imported ones. */
    private void refreshOptions(CosmeticsStore store) {
        List<Catalogue.Item> capes = new ArrayList<>(Catalogue.items("cape"));
        capes.addAll(store.customCapes());
        ITEMS.set(0, capes);
        for (int i = 0; i < SLOTS.length; i++) {
            List<String> names = new ArrayList<>();
            names.add("None");
            for (Catalogue.Item item : ITEMS.get(i)) names.add(item.name());
            Property<?> p = getProperty(SLOTS[i]);
            if (p != null) p.addMetadata("options", names);
        }
    }

    /** Copy the current settings in (at start and whenever the launcher changes them). */
    private void pull() {
        CosmeticsStore store = BrthrhdCosmeticsCommon.store();
        if (store == null || getTree() == null) return;
        syncing = true;
        try {
            refreshOptions(store);
            Selection s = store.selfPicks();
            String[] ids = { s.cape(), s.head(), s.back(), s.arms(), s.legs(), s.neural() };
            for (int i = 0; i < SLOTS.length; i++) quiet(SLOTS[i], index(i, ids[i]));
            quiet("showOthers", store.showOthers());
            quiet("sprintSmear", store.sprintSmearSetting());
            quiet("smearStyle", store.smearSurgeSetting() ? 1 : 0);
            quiet("smearFastOnly", store.smearFastOnlySetting());
            quiet("hackTime", hackIndex(store.quickhacks().settings().seconds()));
            quiet("hackReadout", store.quickhacks().settings().readout());
            quiet("hackSound", store.quickhacks().settings().sound());
            quiet("allowHacks", store.quickhacks().settings().allow());
            showTrailOptions();
        } catch (Throwable t) {
            BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: V Config sync: {}", t.toString());
        } finally {
            syncing = false;
        }
    }

    private void showTrailOptions() {
        for (String option : TRAIL_OPTIONS) {
            Property<?> p = getProperty(option);
            if (p != null) p.revaluateDisplay();
        }
    }

    private void quiet(String option, Object value) {
        Property<?> p = getProperty(option);
        if (p != null) p.setAsSilently(value);
    }

    /** The nearest of the choices. */
    private static int hackIndex(int seconds) {
        int best = 0;
        for (int i = 0; i < Quickhacks.SECONDS.length; i++)
            if (Math.abs(Quickhacks.SECONDS[i] - seconds) < Math.abs(Quickhacks.SECONDS[best] - seconds)) best = i;
        return best;
    }

    private static int index(int slot, String id) {
        if (id == null || id.isEmpty()) return 0;
        List<Catalogue.Item> items = ITEMS.get(slot);
        for (int i = 0; i < items.size(); i++)
            if (items.get(i).id().equals(id)) return i + 1;
        return 0; // something this mod doesn't list (e.g. a cape deleted in the launcher): shown as None, left alone unless changed
    }

    private static String id(int slot, int index, String current) {
        if (index <= 0) return "";
        List<Catalogue.Item> items = ITEMS.get(slot);
        return index - 1 < items.size() ? items.get(index - 1).id() : current;
    }

    private void changed() {
        if (syncing) return;
        CosmeticsStore store = BrthrhdCosmeticsCommon.store();
        if (store == null) return;
        Selection now = store.selfPicks();
        String[] cur = { now.cape(), now.head(), now.back(), now.arms(), now.legs(), now.neural() };
        int[] picked = { cape, head, back, arms, legs, neural };
        String[] ids = new String[SLOTS.length];
        for (int i = 0; i < SLOTS.length; i++)
            // keep an unlisted pick while its row still reads None
            ids[i] = picked[i] == 0 && index(i, cur[i]) == 0 ? cur[i] : id(i, picked[i], cur[i]);
        Quickhacks.Settings hacks = store.quickhacks().settings();
        store.applyInGame(new Selection(ids[0], ids[1], ids[2], ids[3], ids[4], ids[5]), showOthers, sprintSmear, smearStyle == 1, smearFastOnly,
                           new Quickhacks.Settings(hacks.key(), hackTime == hackIndex(hacks.seconds()) ? hacks.seconds() : Quickhacks.SECONDS[hackTime], allowHacks,
                                                   hackReadout, hackSound));
    }
}
