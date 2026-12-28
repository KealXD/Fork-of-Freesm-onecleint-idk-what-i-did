package org.polyfrost.oneconfig.api.config.v1;

import org.jetbrains.annotations.NotNull;
import org.jetbrains.annotations.Nullable;

import java.util.List;

/**
 * A config page shown as a full screen wardrobe instead of a list of options: the player stands in the middle with the
 * places they can wear something on laid out around them, and opening a place lists what fits there.
 * <p>
 * Put one on a config's tree as its {@link #METADATA} metadata. The config's options stay registered as usual (for
 * profiles, search and so on); this only replaces how the page looks. Everything here is called on the render thread.
 */
public interface WardrobePage {
    /** The tree metadata key a page is set as. */
    String METADATA = "wardrobe";

    /**
     * Where something can be worn. {@link #TRAIL} is the odd one out: it has settings, not items. What goes in
     * {@link #NEURAL} can't be seen on the player, and has the {@link Quickhack} settings with it.
     */
    enum Place {
        HEAD, NEURAL, ARMS, LEGS, BACK, TRAIL, CAPE
    }

    /** One thing to wear; {@code own} if the player made it themselves. */
    final class Item {
        public final @NotNull String id, name, type, about;
        public final @NotNull List<String> traits;
        public final boolean own;

        public Item(@NotNull String id, @NotNull String name, @NotNull String type, @NotNull String about, @NotNull List<String> traits, boolean own) {
            this.id = id;
            this.name = name;
            this.type = type;
            this.about = about;
            this.traits = traits;
            this.own = own;
        }
    }

    final class Settings {
        /** Whether other players' items are shown. */
        public final boolean showOthers;
        /** Whether sprinting leaves afterimages, in the long and bright style, and only on fast sprints. */
        public final boolean trail, surge, fastOnly;

        public Settings(boolean showOthers, boolean trail, boolean surge, boolean fastOnly) {
            this.showOthers = showOthers;
            this.trail = trail;
            this.surge = surge;
            this.fastOnly = fastOnly;
        }
    }

    /** Blacking out the screens of players nearby. */
    final class Quickhack {
        /** The key that does it, by Minecraft's name for it ({@code key.keyboard.h}). */
        public final @NotNull String key;
        /** How long it lasts. */
        public final int seconds;
        /** Whether other players can do it to you. */
        public final boolean allow;
        /** Whether yours show on your own HUD what became of them. */
        public final boolean readout;
        /** Whether you hear it when yours hit. */
        public final boolean sound;

        public Quickhack(@NotNull String key, int seconds, boolean allow) {
            this(key, seconds, allow, true);
        }

        public Quickhack(@NotNull String key, int seconds, boolean allow, boolean readout) {
            this(key, seconds, allow, readout, true);
        }

        public Quickhack(@NotNull String key, int seconds, boolean allow, boolean readout, boolean sound) {
            this.key = key;
            this.seconds = seconds;
            this.allow = allow;
            this.readout = readout;
            this.sound = sound;
        }
    }

    /** A light at the bottom of the page. Level 0 is off, 1 good, 2 a warning and 3 bad. */
    final class Status {
        public final @NotNull String title, text;
        public final int level;

        public Status(@NotNull String title, @NotNull String text, int level) {
            this.title = title;
            this.text = text;
            this.level = level;
        }
    }

    @NotNull String name(@NotNull Place place);

    @NotNull String caption(@NotNull Place place);

    @NotNull List<Item> items(@NotNull Place place);

    /** The id of what is worn there, empty for nothing. */
    @NotNull String worn(@NotNull Place place);

    void wear(@NotNull Place place, @NotNull String id);

    @NotNull Settings settings();

    void change(@NotNull Settings settings);

    @NotNull Quickhack quickhack();

    void change(@NotNull Quickhack quickhack);

    /** How long a quickhack can be set to last, in seconds. */
    int @NotNull [] quickhackSeconds();

    /** The item for {@link Place#BACK} that afterimages come from. */
    @NotNull String trailItem();

    @NotNull List<Status> statuses();

    /** Changes whenever anything above does other than through this page. */
    int revision();

    /** A square PNG of an item, or for {@link Place#TRAIL} of {@code icon}, {@code classic} and {@code surge}. */
    byte @Nullable [] picture(@NotNull Place place, @NotNull String id);

    /** The page's typeface as TrueType, at weight 500, 600 or 700. */
    byte @Nullable [] font(int weight);

    /** Draws the player as {@code figure} says each frame: a {@code ConfigPreview}, or null when there is none. */
    @Nullable Object figure(@NotNull Figure figure);

    /**
     * How the player is to be drawn, updated by the page every frame. Lengths are in model units (16 to a block, the
     * player's feet at 0 0 0, y up, facing z), angles in degrees and turned yaw first, seen without perspective.
     */
    final class Figure {
        /** Where the target lands on the page, as a share of its width and height. */
        public float x = 0.5f, y = 0.5f;
        /** One model unit as a share of the page's height. */
        public float scale = 0.02f;
        public float yaw, pitch;
        public float targetX, targetY, targetZ;
        public float headYaw, headPitch;
        /** Seconds, for everything that moves by itself. */
        public float time;
        /** 0 standing to 1 running, and how far into the stride in radians. */
        public float run, stride;
        /** 0 to 1, for items that fold out. */
        public float deploy;
        public boolean trail, surge;
        public @NotNull String head = "", arms = "", legs = "", back = "", cape = "";
    }
}
