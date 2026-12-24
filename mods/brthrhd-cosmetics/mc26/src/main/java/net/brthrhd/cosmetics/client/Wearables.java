// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import com.google.gson.JsonArray;
import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.CustomCapes;
import net.brthrhd.cosmetics.WingBeat;
import net.minecraft.client.model.geom.ModelPart;
import net.minecraft.client.model.geom.PartPose;
import net.minecraft.client.model.geom.builders.CubeDeformation;
import net.minecraft.client.model.geom.builders.CubeListBuilder;
import net.minecraft.client.model.geom.builders.LayerDefinition;
import net.minecraft.client.model.geom.builders.MeshDefinition;
import net.minecraft.client.model.geom.builders.PartDefinition;
import net.minecraft.client.model.player.PlayerModel;
import net.minecraft.client.renderer.entity.state.AvatarRenderState;
import net.minecraft.core.ClientAsset;
import net.minecraft.core.component.DataComponents;
import net.minecraft.resources.Identifier;
import net.minecraft.util.Mth;

/** Builds the wearable models from assets/brthrhd_cosmetics/wearables.json. */
public final class Wearables {
    /** glowModel, if not null, holds the parts marked "glow" (drawn at full brightness); model then leaves them out. */
    public record Wearable(WearableModel model, Identifier texture, boolean glow, WearableModel glowModel) {}

    private static final Map<String, Wearable> HEAD = new HashMap<>();
    private static final Map<String, Wearable> BACK = new HashMap<>();
    private static final Map<String, Wearable> ARMS = new HashMap<>();
    private static final Map<String, Wearable> LEGS = new HashMap<>();
    /** Back wearables that leave afterimages when their wearer sprints (the Chrono Spine). */
    private static final java.util.Set<String> AFTERIMAGE = new java.util.HashSet<>();
    private static final Map<String, ClientAsset.Texture> CAPES = new HashMap<>();
    private static boolean loaded;

    private Wearables() {}

    /** These are called on the render thread, which is also where textures are registered. */
    public static Wearable head(String id) {
        load();
        Wearable w = HEAD.get(id);
        if (w != null) ModTextures.ensure(w.texture());
        return w;
    }

    public static Wearable back(String id) {
        load();
        Wearable w = BACK.get(id);
        if (w != null) ModTextures.ensure(w.texture());
        return w;
    }

    public static boolean afterimage(String backId) {
        load();
        return AFTERIMAGE.contains(backId);
    }

    public static Wearable arms(String id) {
        load();
        Wearable w = ARMS.get(id);
        if (w != null) ModTextures.ensure(w.texture());
        return w;
    }

    public static Wearable legs(String id) {
        load();
        Wearable w = LEGS.get(id);
        if (w != null) ModTextures.ensure(w.texture());
        return w;
    }

    private static final Map<String, ClientAsset.Texture> CUSTOM = new HashMap<>();
    private static final Map<String, String> NAMES = new HashMap<>();

    /** "Crown", "Ember cape"... for the in-game notice. */
    public static String name(String kind, String id) {
        load();
        if (kind.equals("cape") && CustomCapes.isCustom(id)) return "your own cape";
        return NAMES.getOrDefault(kind + ":" + id, id);
    }

    public static ClientAsset.Texture cape(String id) {
        load();
        if (CustomCapes.isCustom(id)) return customCape(id);
        ClientAsset.Texture t = CAPES.get(id);
        if (t != null) ModTextures.ensure(t.texturePath());
        return t;
    }

    private static ClientAsset.Texture customCape(String id) {
        ClientAsset.Texture t = CUSTOM.get(id);
        if (t != null) return t;
        CustomCapes capes = BrthrhdCosmeticsCommon.store().capes();
        byte[] png = capes.get(id);
        if (png == null) return null;
        ClientAsset.ResourceTexture tex = new ClientAsset.ResourceTexture(Identifier.fromNamespaceAndPath(BrthrhdCosmeticsCommon.MOD_ID, "cape/" + id));
        if (!ModTextures.ensureCape(tex.texturePath(), png)) {
            capes.reject(id);
            return null;
        }
        CUSTOM.put(id, tex);
        return tex;
    }

    private static synchronized void load() {
        if (loaded) return;
        loaded = true;
        try (InputStream in = Wearables.class.getResourceAsStream("/assets/brthrhd_cosmetics/wearables.json")) {
            JsonObject spec = JsonParser.parseReader(new InputStreamReader(in, StandardCharsets.UTF_8)).getAsJsonObject();
            for (String id : spec.getAsJsonObject("capes").keySet()) {
                NAMES.put("cape:" + id, spec.getAsJsonObject("capes").get(id).getAsString() + " cape");
                CAPES.put(id, new ClientAsset.ResourceTexture(Identifier.fromNamespaceAndPath(BrthrhdCosmeticsCommon.MOD_ID, "cape/" + id)));
            }
            for (String g : new String[] { "head", "back", "arms", "legs" })
                if (spec.has(g)) for (Map.Entry<String, JsonElement> e : spec.getAsJsonObject(g).entrySet())
                    if (e.getValue().isJsonObject() && e.getValue().getAsJsonObject().has("name"))
                        NAMES.put(g + ":" + e.getKey(), e.getValue().getAsJsonObject().get("name").getAsString());
            build(spec.getAsJsonObject("head"), "head", HEAD);
            build(spec.getAsJsonObject("back"), "back", BACK);
            for (Map.Entry<String, JsonElement> e : spec.getAsJsonObject("back").entrySet()) {
                JsonObject w = e.getValue().getAsJsonObject();
                if (w.has("afterimage") && w.get("afterimage").getAsBoolean()) AFTERIMAGE.add(e.getKey());
            }
            if (spec.has("arms")) build(spec.getAsJsonObject("arms"), "arms", ARMS);
            if (spec.has("legs")) build(spec.getAsJsonObject("legs"), "legs", LEGS);
        } catch (Exception e) {
            BrthrhdCosmeticsCommon.LOG.error("BRTHRHD Cosmetics: couldn't load wearables", e);
        }
    }

    /** Body parts a wearable's pieces can sit on (the player model's own part names). */
    private static final List<String> LIMBS = List.of("head", "body", "right_arm", "left_arm", "right_leg", "left_leg");

    private static void build(JsonObject group, String kind, Map<String, Wearable> out) {
        String defaultAttach = kind.equals("head") ? "head" : "body";
        for (Map.Entry<String, JsonElement> e : group.entrySet()) {
            try {
                JsonObject w = e.getValue().getAsJsonObject();
                int size = w.has("texture") ? w.get("texture").getAsInt() : 64;
                MeshDefinition mesh = PlayerModel.createMesh(CubeDeformation.NONE, false);
                PartDefinition root = mesh.getRoot().clearRecursively();
                List<PartDefinition> defs = new ArrayList<>();
                List<Integer> parents = new ArrayList<>();
                List<String> attaches = new ArrayList<>();
                List<Boolean> glows = new ArrayList<>();
                List<Boolean> unders = new ArrayList<>();
                List<Anim> anims = new ArrayList<>();
                JsonArray parts = w.getAsJsonArray("parts");
                for (int i = 0; i < parts.size(); i++) {
                    JsonObject p = parts.get(i).getAsJsonObject();
                    CubeListBuilder cubes = CubeListBuilder.create();
                    for (JsonElement ce : p.getAsJsonArray("cubes")) {
                        JsonObject c = ce.getAsJsonObject();
                        JsonArray uv = c.getAsJsonArray("uv");
                        JsonArray b = c.getAsJsonArray("box");
                        cubes.texOffs(uv.get(0).getAsInt(), uv.get(1).getAsInt())
                            .addBox(f(b, 0), f(b, 1), f(b, 2), f(b, 3), f(b, 4), f(b, 5), inflate(c.get("inflate")));
                    }
                    JsonArray pv = p.has("pivot") ? p.getAsJsonArray("pivot") : null;
                    JsonArray rt = p.has("rot") ? p.getAsJsonArray("rot") : null;
                    PartPose pose = PartPose.offsetAndRotation(pv == null ? 0 : f(pv, 0), pv == null ? 0 : f(pv, 1), pv == null ? 0 : f(pv, 2),
                                                               rt == null ? 0 : f(rt, 0) * Mth.DEG_TO_RAD, rt == null ? 0 : f(rt, 1) * Mth.DEG_TO_RAD,
                                                               rt == null ? 0 : f(rt, 2) * Mth.DEG_TO_RAD);
                    // jointed pieces (a wing's forearm, its tip...) hang off an earlier part and move with it
                    int parent = p.has("parent") ? p.get("parent").getAsInt() : -1;
                    if (parent >= i) throw new IllegalArgumentException("part " + i + " must come after its parent");
                    // limb pieces (arm blades, leg struts) hang off that limb and so swing with it
                    String attach = parent >= 0 ? attaches.get(parent) : p.has("attach") ? p.get("attach").getAsString() : defaultAttach;
                    if (!LIMBS.contains(attach)) throw new IllegalArgumentException("part " + i + " can't attach to " + attach);
                    PartDefinition on = parent < 0 ? root.getChild(attach) : defs.get(parent);
                    defs.add(on.addOrReplaceChild("brthrhd_" + i, cubes, pose));
                    parents.add(parent);
                    attaches.add(attach);
                    glows.add(p.has("glow") && p.get("glow").getAsBoolean());
                    unders.add(p.has("under") && p.get("under").getAsBoolean());
                    anims.add(Anim.parse(p.get("anim")));
                }
                LayerDefinition layer = LayerDefinition.create(mesh, size, size);
                float beat = w.has("beat") ? w.get("beat").getAsFloat() : 1.6f;
                boolean anyGlow = glows.contains(true);
                // with glowing parts, the same model is baked twice: once without them, once with only them
                WearableModel model = new WearableModel(layer.bakeRoot(), attaches, parents, anims, beat, glows, unders, anyGlow ? 1 : 0);
                WearableModel glowModel = anyGlow ? new WearableModel(layer.bakeRoot(), attaches, parents, anims, beat, glows, unders, 2) : null;
                boolean glow = w.has("glow") && w.get("glow").getAsBoolean();
                String folder = kind.equals("head") ? "head" : kind;
                out.put(e.getKey(), new Wearable(model, Identifier.fromNamespaceAndPath(BrthrhdCosmeticsCommon.MOD_ID, "textures/" + folder + "/" + e.getKey() + ".png"), glow, glowModel));
            } catch (Exception ex) {
                BrthrhdCosmeticsCommon.LOG.error("BRTHRHD Cosmetics: bad wearable {}", e.getKey(), ex);
            }
        }
    }

    /** How much bigger a box is drawn than its texture: one number, or one for each direction. */
    private static CubeDeformation inflate(JsonElement e) {
        if (e == null) return CubeDeformation.NONE;
        if (e.isJsonArray()) return new CubeDeformation(f(e.getAsJsonArray(), 0), f(e.getAsJsonArray(), 1), f(e.getAsJsonArray(), 2));
        return new CubeDeformation(e.getAsFloat());
    }

    private static float f(JsonArray a, int i) {
        return a.get(i).getAsFloat();
    }

    /** How one part moves. Flaps follow the shared {@link WingBeat}; lag delays a part behind its parent. */
    record Anim(String type, float x, float y, float z, float lag) {
        static final Anim NONE = new Anim("", 0, 0, 0, 0);

        static Anim parse(JsonElement e) {
            if (e == null || e.isJsonNull()) return NONE;
            if (e.isJsonPrimitive()) return new Anim(e.getAsString(), 0, 0, 0, 0);
            JsonObject o = e.getAsJsonObject();
            return new Anim(o.has("type") ? o.get("type").getAsString() : "flap", num(o, "x"), num(o, "y"), num(o, "z"), num(o, "lag"));
        }

        private static float num(JsonObject o, String k) {
            return o.has(k) ? o.get(k).getAsFloat() : 0f;
        }
    }

    /** A player model with only the wearable's cubes, so it bends with the head and body. */
    public static final class WearableModel extends PlayerModel {
        private final List<ModelPart> parts = new ArrayList<>();
        private final List<Anim> anims;
        /** The plates of a vest, which a chestplate would stick through: not drawn with one on. */
        private final List<Boolean> unders;
        private final boolean vest;
        private final float beatTicks;
        /** For each part: +1 for a right-wing root, -1 for a left-wing root, 0 for anything else. */
        private final float[] side;
        /** The wing's bones (parts that flap), which straighten out when gliding. Feathers and membranes just follow. */
        private final boolean[] bone;
        private final boolean wings;
        /** -1 for parts on the left arm or leg, which swing opposite to the right ones. */
        private final float[] limbSign;

        /** drawMode: 0 every part, 1 all but the glowing parts, 2 only the glowing parts. */
        WearableModel(ModelPart root, List<String> attaches, List<Integer> parents, List<Anim> anims, float beatSeconds, List<Boolean> glows,
                      List<Boolean> unders, int drawMode) {
            super(root, false);
            this.anims = anims;
            this.unders = unders;
            this.vest = unders.contains(true);
            this.beatTicks = Math.max(2f, beatSeconds * 20f);
            for (int i = 0; i < anims.size(); i++) {
                int parent = parents.get(i);
                ModelPart part = (parent < 0 ? root.getChild(attaches.get(i)) : parts.get(parent)).getChild("brthrhd_" + i);
                // a skipped part still carries its children
                part.skipDraw = drawMode == 1 ? glows.get(i) : drawMode == 2 && !glows.get(i);
                parts.add(part);
            }
            limbSign = new float[parts.size()];
            for (int i = 0; i < parts.size(); i++) limbSign[i] = attaches.get(i).startsWith("left_") ? -1f : 1f;
            side = new float[parts.size()];
            bone = new boolean[parts.size()];
            boolean any = false;
            for (int i = 0; i < parts.size(); i++) {
                String type = anims.get(i).type();
                boolean flaps = type.equals("flap") || type.startsWith("flutter");
                any |= flaps;
                bone[i] = flaps;
                // wings are built reaching out along -x (the player's right) and mirrored to +x
                if (flaps && parents.get(i) < 0) side[i] = parts.get(i).x <= 0 ? 1f : -1f;
            }
            wings = any;
        }

        /** Flapping wings stand in for the elytra; other back wearables (a backpack...) don't. */
        public boolean isWings() {
            return wings;
        }

        /** Whether anything of it shows with an elytra on: wings take its place, and a vest keeps its plates. */
        public boolean fitsElytra() {
            return wings || vest;
        }

        @Override
        public void setupAnim(AvatarRenderState state) {
            super.setupAnim(state);
            // Only our own parts draw. The skin overlay parts must stay hidden: 3D Skin Layers puts its 3D skin
            // on every player model's overlay parts, which would then be drawn with this wearable's texture.
            hat.visible = false;
            jacket.visible = false;
            leftSleeve.visible = false;
            rightSleeve.visible = false;
            leftPants.visible = false;
            rightPants.visible = false;
            float t = state.ageInTicks;
            float moving = Math.min(1f, state.walkAnimationSpeed * 2f);
            float beat = t / beatTicks;
            float deploy = state instanceof CosmeticsHolder h ? h.brthrhd$deploy() : 0f;
            // leg struts pump with the stride
            float stride = Mth.sin(state.walkAnimationPos * 0.6662f) * Math.min(1f, state.walkAnimationSpeed * 1.5f);
            // With an elytra on, the wings are the elytra: they follow vanilla's elytra animation, which eases
            // between rest, gliding (wide open), diving (folding shut) and crouching.
            float spread = 0f, fold = 0f, tuck = 0f;
            if (wings && state.chestEquipment.has(DataComponents.GLIDER)) {
                // vanilla's elytra zRot runs from -15 degrees at rest to -90 when gliding level
                float open = Math.clamp((-state.elytraRotZ - Mth.PI / 12f) / (Mth.HALF_PI - Mth.PI / 12f), 0f, 1f);
                if (state.isCrouching) tuck = 1f;
                else if (state.isFallFlying) {
                    spread = open;
                    fold = 1f - open;
                } else spread = open;
            }
            boolean elytra = state.chestEquipment.has(DataComponents.GLIDER);
            // gliding wings hold still and only ripple; folded ones barely move
            float amp = Math.max(0.12f, 1f - 0.85f * spread - 0.8f * fold - 0.7f * tuck);
            for (int i = 0; i < parts.size(); i++) {
                ModelPart p = parts.get(i);
                // a chestplate goes over the plates; an elytra only takes the place of what the vest carries on its back
                if (vest) p.visible = unders.get(i) ? elytra || state.chestEquipment.isEmpty() : !elytra;
                Anim a = anims.get(i);
                float s = side[i];
                if (bone[i] && (spread > 0f || fold > 0f || tuck > 0f)) {
                    // spread: straighten every joint so the wing lies out flat to the side, like an open elytra;
                    // fold (diving) and tuck (crouching): sweep it back along the body
                    float straight = 1f - 0.9f * spread;
                    p.zRot *= straight * (1f - 0.5f * fold - 0.6f * tuck);
                    p.yRot *= straight;
                    p.xRot *= straight;
                    if (s != 0f) {
                        p.yRot += s * (fold * 60f + tuck * 45f) * Mth.DEG_TO_RAD;
                        p.zRot += s * spread * (4f + Mth.sin(t * 0.15f) * 2.5f) * Mth.DEG_TO_RAD;
                    }
                }
                switch (a.type()) {
                    case "flap" -> {
                        // the same steady rhythm all the time; the strokes get deeper while moving
                        float k = WingBeat.wave(beat - a.lag()) * (1f + 0.35f * moving) * amp * Mth.DEG_TO_RAD;
                        p.xRot += a.x() * k;
                        p.yRot += a.y() * k;
                        p.zRot += a.z() * k;
                    }
                    case "sway" -> {
                        float k = Mth.sin((beat - a.lag()) * Mth.TWO_PI) * Mth.DEG_TO_RAD;
                        p.xRot += a.x() * k;
                        p.yRot += a.y() * k;
                        p.zRot += a.z() * k;
                    }
                    case "spin" -> p.yRot += t * (a.y() == 0 ? 0.6f : a.y() * Mth.DEG_TO_RAD);
                    case "blade" -> {
                        p.xRot += a.x() * deploy * Mth.DEG_TO_RAD;
                        p.yRot += a.y() * deploy * Mth.DEG_TO_RAD;
                        p.zRot += a.z() * deploy * Mth.DEG_TO_RAD;
                    }
                    case "pump" -> {
                        float k = (stride * limbSign[i] + 0.15f * Mth.sin(t * 0.1f + i)) * Mth.DEG_TO_RAD;
                        p.xRot += a.x() * k;
                        p.yRot += a.y() * k;
                        p.zRot += a.z() * k;
                    }
                    case "halo" -> {
                        p.y += Mth.sin(t * 0.08f) * 0.6f;
                        p.yRot += t * 0.03f;
                    }
                    case "twitch" -> p.zRot += (float) Math.pow(Math.max(0, Mth.sin(t * 0.05f + i)), 24) * 0.25f * (i == 0 ? -1 : 1);
                    case "flap_right" -> p.yRot -= (0.15f + 0.25f * moving) * (0.5f + 0.5f * Mth.sin(t * (0.12f + 0.2f * moving)));
                    case "flap_left" -> p.yRot += (0.15f + 0.25f * moving) * (0.5f + 0.5f * Mth.sin(t * (0.12f + 0.2f * moving)));
                    case "flutter_right" -> p.yRot -= 0.35f * amp * (0.5f + 0.5f * Mth.sin(t * 0.45f));
                    case "flutter_left" -> p.yRot += 0.35f * amp * (0.5f + 0.5f * Mth.sin(t * 0.45f));
                    default -> {}
                }
            }
        }
    }
}
