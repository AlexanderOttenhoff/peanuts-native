package dev.peanuts.app;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Remove game's check boxes (MainActivity.confirmRemove, issue #2924): what an uninstall of one listed game takes, with each item's size,
 * and its deletion. Without it a game whose .nup is in a library or build folder comes back on the next scan, so the list entry alone frees nothing.
 * <ul>
 * <li>A game built into a build folder: what its {@code <build folder>/<title ID>/} folder holds, each on its own (the .nup, the pack, the &lt;title ID&gt;-work
 *     folder, the builds with mods), and the folder itself once they all went. Only the app writes there, one folder per game.</li>
 * <li>Else a .nup game file with the icon kept beside it and the &lt;title ID&gt;-work folder beside it; a copy in the app's storage (Copy into the app); the pack
 *     (a folder with a pack.tsv), wherever it is.</li>
 * <li>In the app's own folders, as Settings › Storage › Remove game data takes them (StorageScan.gameData): the game's temporary folder, logs and DLC links, and
 *     its build caches and the packs of its builds with mods.</li>
 * </ul>
 * Never: a save (StorageScan's save guard, checked again right before each deletion), an original NSP, XCI or dump folder (Settings › Library › Free up space
 * deletes those), a library, build or app folder itself or one that holds one, and anything another entry of the list uses (a
 * collection's .nup, whose programs each have a card: Pack.nupMembers); those are left off the sheet (Plan.skipped, logged). Links are removed,
 * never followed. No Android classes: GameFilesJvmTest (packer/tests/test_android_storage.py) runs it on the JVM.
 */
final class GameFiles {
    private GameFiles() {}

    /** What one item is, for the guard at deletion: each kind has its own shape to match */
    enum Shape { BUILD_GAME_FOLDER, BUILD_GAME_PART, NUP, NUP_ICON, WORK, PACK, COPY, APP }

    /** One file or folder that can go, each with its own check box */
    static final class Item {
        final Shape shape;
        final File file;
        final String label;
        final long bytes;
        final StorageScan.Item app;   // the app-storage item (Shape.APP), deleted through StorageScan.delete
        /** The sheet's first group, the game's files (its .nup, pack, work folder, copy, a pack in the app's packs/); else the second, the app's data about it */
        final boolean gameFile;
        Item(Shape shape, File file, String label, long bytes, StorageScan.Item app) {
            this.shape = shape; this.file = file; this.label = label; this.bytes = bytes; this.app = app;
            this.gameFile = shape != Shape.APP || label.startsWith("packs/");
        }
        @Override public String toString() { return shape + " " + file + " " + bytes; }
    }

    /** What can go, and what stays with why (shown under the check boxes) */
    static final class Plan {
        final List<Item> items = new ArrayList<>();
        /** What is not offered and why (another game on the list uses it, a save, the guard): not shown on the sheet, only logged */
        final List<String> skipped = new ArrayList<>();
        /** The game's &lt;build folder&gt;/&lt;title ID&gt; folder whose insides are items (BUILD_GAME_PART), or null; deleted itself once they all went */
        File folder;
        long total() { return total(items); }
        static long total(List<Item> l) { long n = 0; for (Item i : l) n += i.bytes; return n; }
        List<Item> group(boolean gameFiles) { List<Item> l = new ArrayList<>(); for (Item i : items) if (i.gameFile == gameFiles) l.add(i); return l; }
    }

    /** The folders the delete must never take or hold: the library's (game, update and DLC, build folders); the app's own come from Roots */
    static final class Folders {
        final List<File> builds = new ArrayList<>(), library = new ArrayList<>();
        Folders(List<File> builds, List<File> library) { this.builds.addAll(builds); this.library.addAll(library); }
    }

    static final String TITLE = StorageScan.TITLE;

    private static String canon(File f) { try { return f.getCanonicalPath(); } catch (IOException e) { return null; } }

    private static boolean inside(String child, String parent) {
        return child != null && parent != null && child.startsWith(parent.endsWith(File.separator) ? parent : parent + File.separator);
    }

    private static boolean sameOrInside(String child, String parent) { return child != null && parent != null && (child.equals(parent) || inside(child, parent)); }

    private static boolean isNup(File f) { return f.isFile() && f.getName().toLowerCase(Locale.ROOT).endsWith(".nup"); }

    /** The build folder this game's folder is the &lt;title ID&gt; folder of, or null */
    static File buildGameFolder(StorageScan.Listed g, Folders fs) {
        File parent = new File(g.gameDir).getParentFile();
        if (parent == null || !parent.getName().equalsIgnoreCase(g.titleId) || !parent.getName().matches(TITLE)) return null;
        String pc = canon(parent.getParentFile());
        for (File b : fs.builds) if (pc != null && pc.equals(canon(b))) return parent;
        return null;
    }

    /** Whether another entry of the list (not this game's own entries: same title ID and game file) uses a path at or below c */
    private static String usedBy(String c, StorageScan.Listed g, List<StorageScan.Listed> listed) {
        for (StorageScan.Listed o : listed) {
            if (o.titleId.equalsIgnoreCase(g.titleId) && same(o.gameDir, g.gameDir)) continue;
            if (sameOrInside(canon(new File(o.gameDir)), c) || o.packDir != null && sameOrInside(canon(new File(o.packDir)), c)) return o.titleId;
        }
        return null;
    }

    private static boolean same(String a, String b) {
        if (a == null || b == null) return false;
        String ca = canon(new File(a)), cb = canon(new File(b));
        return ca != null ? ca.equals(cb) : a.equals(b);
    }

    /** What deleting g's files takes; listed: the whole list, g's own entries too */
    static Plan plan(StorageScan.Roots r, Folders fs, StorageScan.Listed g, List<StorageScan.Listed> listed) {
        Plan p = new Plan();
        File game = new File(g.gameDir);
        File folder = buildGameFolder(g, fs);
        String folderC = folder == null ? null : canon(folder);
        if (folder != null) {
            String other = usedBy(folderC, g, listed);
            // kept (another game uses it, or it holds a save): its .nup, work folder and pack below are offered one by one instead
            String why = other != null ? "game " + other + " on your list uses it too" : refuse(r, fs, Shape.BUILD_GAME_FOLDER, folder);
            if (why != null) { p.skipped.add(folder.getPath() + ": " + trim(why, folder)); folder = null; folderC = null; }
            else {   // what is in it, each on its own (the .nup, the pack, the work folder, the builds with mods), the largest first
                p.folder = folder;
                File[] kids = folder.listFiles();
                List<File> l = new ArrayList<>();
                if (kids != null) for (File k : kids) l.add(k);
                List<Item> parts = new ArrayList<>();
                for (File k : l) if (refuse(r, fs, Shape.BUILD_GAME_PART, k) == null) parts.add(new Item(Shape.BUILD_GAME_PART, k, k.getName(), StorageScan.size(k), null));
                    else p.skipped.add(k.getPath() + ": " + trim(refuse(r, fs, Shape.BUILD_GAME_PART, k), k));
                parts.sort((x, y) -> Long.compare(y.bytes, x.bytes));
                p.items.addAll(parts);
            }
        }
        if (folder == null) {
            if (CopyPlan.isCopy(r.ext, g.gameDir)) addIfFree(r, fs, p, Shape.COPY, game, g, listed);
            else if (isNup(game)) {
                if (addIfFree(r, fs, p, Shape.NUP, game, g, listed)) {
                    File icon = iconBeside(game);
                    if (icon.isFile()) add(r, fs, p, Shape.NUP_ICON, icon);
                }
                File work = new File(game.getParentFile(), g.titleId.toUpperCase(Locale.ROOT) + "-work");
                if (work.isDirectory()) addIfFree(r, fs, p, Shape.WORK, work, g, listed);
            }   // else the game is its original NSP, XCI or dump folder: never offered here (Settings › Library › Free up space)
        }
        if (g.packDir != null) {
            File pack = new File(g.packDir);
            String pc = canon(pack);
            boolean covered = folderC != null && sameOrInside(pc, folderC);
            for (Item i : p.items) if (sameOrInside(pc, canon(i.file))) covered = true;
            if (!covered && new File(pack, "pack.tsv").isFile() && !inApp(r, pack)) addIfFree(r, fs, p, Shape.PACK, pack, g, listed);
        }
        // the app's own folders: Remove game data's items (its pack in the app's packs/ among them), the build caches, the packs of builds with mods
        for (StorageScan.Item it : StorageScan.gameData(r, g, listed)) p.items.add(new Item(Shape.APP, it.file, it.label, it.bytes, it));
        for (StorageScan.Item it : StorageScan.gameExtras(r, g.titleId)) p.items.add(new Item(Shape.APP, it.file, it.label, it.bytes, it));
        return p;
    }

    private static final java.util.regex.Pattern LOG = java.util.regex.Pattern.compile(TITLE + "-(\\d{4})(\\d{2})(\\d{2})-(\\d{2})(\\d{2})\\d{2}\\.log");
    private static final String[] MONTHS = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

    /**
     * The words of an item on the sheet: the name of a file or folder of the game's own (the .nup, pack, work folder), else what the app's item is ("Temporary
     * files", "Log, 16 Dec 21:54", "Build caches", "DLC links", "Pack", "Pack with mods"); the full path for what lies elsewhere (a pack beside an original)
     */
    static String name(Item it) {
        String n = it.file.getName();
        switch (it.shape) {
            case BUILD_GAME_PART: case NUP: case NUP_ICON: case WORK: return n;
            case COPY: return "Copy in the app (" + n + ")";
            case PACK: return "Pack (" + it.file.getPath() + ")";
            default: break;
        }
        String l = it.label;
        if (l.startsWith("temp/")) return "Temporary files";
        if (l.startsWith("aoc/")) return "DLC links";
        if (l.startsWith("reuse/")) return "Build caches";
        if (l.startsWith("packs/")) return n.toUpperCase(Locale.ROOT).contains("-MOD-") ? "Pack with mods (" + n.substring(n.toUpperCase(Locale.ROOT).indexOf("-MOD-") + 5) + ")" : "Pack";
        if (l.startsWith("logs/")) {
            java.util.regex.Matcher m = LOG.matcher(n);
            if (m.matches()) return "Log, " + Integer.parseInt(m.group(3)) + " " + MONTHS[Math.max(0, Math.min(11, Integer.parseInt(m.group(2)) - 1))] + " " + m.group(4) + ":" + m.group(5);
            return "Log (" + n + ")";
        }
        return l;
    }

    /** Whether the item is the game itself (its .nup, or a copy in the app): once it goes, no scan brings the game back */
    static boolean isGameFile(Item it) {
        return it.shape == Shape.NUP || it.shape == Shape.COPY || it.shape == Shape.BUILD_GAME_PART && isNupName(it.file);
    }

    /** Whether the item is a pack (the game's build): without it, the game's .nup is listed again as Build needed */
    static boolean isPack(Item it) {
        return it.shape == Shape.PACK || it.shape == Shape.BUILD_GAME_PART && it.file.getName().equals("pack") || it.shape == Shape.APP && it.label.startsWith("packs/");
    }

    private static boolean isNupName(File f) { return f.getName().toLowerCase(Locale.ROOT).endsWith(".nup"); }

    /** The icon NupIcon.keep puts beside a .nup that carries none: &lt;name&gt;.png */
    static File iconBeside(File nup) {
        String n = nup.getName();
        return new File(nup.getParentFile(), n.substring(0, n.length() - 4) + ".png");
    }

    private static boolean inApp(StorageScan.Roots r, File f) {
        String c = canon(f);
        for (File root : r.all()) if (inside(c, canon(root))) return true;
        return false;
    }

    private static boolean addIfFree(StorageScan.Roots r, Folders fs, Plan p, Shape s, File f, StorageScan.Listed g, List<StorageScan.Listed> listed) {
        String other = usedBy(canon(f), g, listed);
        if (other != null) { p.skipped.add(f.getPath() + ": game " + other + " on your list uses it too"); return false; }
        return add(r, fs, p, s, f);
    }

    private static boolean add(StorageScan.Roots r, Folders fs, Plan p, Shape s, File f) {
        String why = refuse(r, fs, s, f);
        if (why != null) { p.skipped.add(f.getPath() + ": " + trim(why, f)); return false; }
        p.items.add(new Item(s, f, f.getPath(), StorageScan.size(f), null));
        return true;
    }

    /** The guard's words without the path they end with (the sheet names it first) */
    private static String trim(String why, File f) { return why.endsWith(": " + f.getPath()) ? why.substring(0, why.length() - f.getPath().length() - 2) : why; }

    /**
     * null when f may be deleted as an item of shape s, else why not. Checked when the plan is made and again right before the deletion. Outside the app's own
     * folders only: those (Shape.APP) go through StorageScan's own guard.
     */
    static String refuse(StorageScan.Roots r, Folders fs, Shape s, File f) {
        if (f == null || !f.exists()) return "not there";
        String c = canon(f);
        if (c == null) return "cannot resolve it";
        List<File> keep = new ArrayList<>(fs.builds);
        keep.addAll(fs.library);
        keep.addAll(r.all());
        for (File k : keep) if (sameOrInside(canon(k), c)) return "a library or app folder, or holds one";
        String save = StorageScan.refuseSave(r, f, c, true);   // only the saves that are there: these folders are the game's own, outside the app
        if (save != null) return save;
        File cf = new File(c);
        switch (s) {
            case BUILD_GAME_FOLDER: {
                if (!cf.isDirectory() || !cf.getName().matches(TITLE)) return "not a game's build folder";
                for (File b : fs.builds) if (canon(b) != null && canon(b).equals(cf.getParent())) return null;
                return "not a game's build folder";
            }
            case BUILD_GAME_PART: return cf.getParentFile() == null ? "not in a game's build folder" : refuse(r, fs, Shape.BUILD_GAME_FOLDER, cf.getParentFile());
            case NUP: return isNup(cf) ? null : "not a .nup file";
            case NUP_ICON: return cf.isFile() && cf.getName().endsWith(".png") ? null : "not an icon";
            case WORK: return cf.isDirectory() && cf.getName().matches(TITLE + "-work") ? null : "not a work folder";
            case PACK: return cf.isDirectory() && new File(cf, "pack.tsv").isFile() ? null : "not a pack";
            case COPY: return CopyPlan.isCopy(r.ext, f.getPath()) ? null : "not a copy in the app";
            default: return "not a game file";
        }
    }

    /** Deletes every item of the plan */
    static StorageScan.Result delete(StorageScan.Roots r, Folders fs, Plan p) { return delete(r, fs, p, p.items); }

    /**
     * Deletes the ticked items of the plan, each checked by its guard again first. Then the folders left empty go: the game's build folder once all its insides
     * went, the folder named after the game that an import made beside the original once its .nup went; never a library, build or app folder or a save
     */
    static StorageScan.Result delete(StorageScan.Roots r, Folders fs, Plan p, List<Item> ticked) {
        StorageScan.Result res = new StorageScan.Result();
        List<StorageScan.Item> app = new ArrayList<>();
        List<File> emptied = new ArrayList<>();
        for (Item it : ticked) {
            if (it.shape == Shape.APP) { app.add(it.app); continue; }
            String why = refuse(r, fs, it.shape, it.file);
            if (why != null) { res.problems.add("not deleted (" + trim(why, it.file) + "): " + it.file.getPath()); continue; }
            if (it.shape == Shape.NUP || it.shape == Shape.BUILD_GAME_PART) emptied.add(it.file.getParentFile());
            try { StorageScan.deleteTree(it.file.toPath()); res.freed += it.bytes; }
            catch (IOException | SecurityException e) { res.problems.add("not all of " + it.file.getPath() + " could be deleted: " + e.getMessage()); }
        }
        StorageScan.Result a = StorageScan.delete(r, app);
        res.freed += a.freed;
        res.problems.addAll(a.problems);
        List<File> keep = new ArrayList<>(fs.builds);
        keep.addAll(fs.library);
        keep.addAll(r.all());
        for (File d : emptied) {
            String[] left = d.list();
            String c = canon(d);
            if (left == null || left.length > 0 || c == null) continue;
            boolean root = false;
            for (File k : keep) if (sameOrInside(canon(k), c)) root = true;
            if (!root && StorageScan.refuseSave(r, d, c, true) == null && !d.delete()) res.problems.add("the empty folder " + d + " stays");
        }
        return res;
    }
}
