package dev.peanuts.app;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * GameFiles on the JVM (packer/tests/test_android_storage.py): what Remove game's check boxes offer for a game in a build folder, a .nup
 * beside its original, a dump folder and a copy in the app; what it keeps (a save, the original files, a folder another listed game uses, a library folder); and a
 * deletion that leaves every save as it was. Prints "ok" or throws.
 */
public final class GameFilesJvmTest {
    private static void check(boolean c, String what) { if (!c) throw new AssertionError(what); }

    private static File put(File f, String text) throws IOException {
        f.getParentFile().mkdirs();
        Files.write(f.toPath(), text.getBytes(StandardCharsets.UTF_8));
        return f;
    }

    private static boolean has(GameFiles.Plan p, File f) {
        for (GameFiles.Item i : p.items) if (i.file.getAbsolutePath().equals(f.getAbsolutePath())) return true;
        return false;
    }

    private static boolean kept(GameFiles.Plan p, File f) {
        for (String s : p.skipped) if (s.startsWith(f.getPath() + ":")) return true;
        return false;
    }

    public static void main(String[] args) throws IOException {
        File base = new File(args[0]).getCanonicalFile();
        File ext = new File(base, "ext"), files = new File(base, "files"), cache = new File(base, "cache"), nb = new File(base, "nobackup");
        File sd = new File(base, "sd"), builds = new File(sd, "peanuts"), lib = new File(sd, "switch");
        for (File f : new File[] {ext, files, cache, nb, builds, lib}) f.mkdirs();
        String A = "01000EA014150000", B = "0100AA201415C000", C = "0100000000001000", D = "0100000000002000", E = "0100000000003000";

        // A: built into the build folder, with a mod build in the app's packs, build caches, temp, a log; its save in the app's storage
        File aDir = new File(builds, A);
        File aNup = put(new File(aDir, "FINAL FANTASY.nup"), "NUP-A");
        put(new File(aDir, "pack/pack.tsv"), "pack");
        put(new File(aDir, A + "-work/ondevice/job.json"), "{}");
        put(new File(ext, "packs/" + A + "-mod-abc123/pack.tsv"), "mod pack");
        put(new File(nb, "reuse/" + A + "/lib.bin"), "reuse");
        put(new File(ext, "temp/" + A + "/t"), "t");
        put(new File(ext, "logs/" + A + "-1.log"), "log");
        File saveA = put(new File(ext, "saves/" + A + "/save.bin"), "SAVE-A").getParentFile();

        // B: a .nup imported beside its original NSP, in a folder named after the game, its icon kept beside it and its pack in the app's packs
        File bDir = new File(lib, "FINAL FANTASY V");
        File bNsp = put(new File(lib, "ffv.nsp"), "NSP-B");
        File bNup = put(new File(bDir, "FINAL FANTASY V.nup"), "NUP-B");
        File bIcon = put(new File(bDir, "FINAL FANTASY V.png"), "PNG");
        File bWork = put(new File(bDir, B + "-work/ondevice/job.json"), "{}").getParentFile().getParentFile();
        File bPack = put(new File(ext, "packs/" + B + "/pack.tsv"), "pack B").getParentFile();

        // C: a dump folder with its pack beside it, made on a computer (<id>-work/android-pack)
        File cDump = put(new File(lib, "C dump/main"), "MAIN").getParentFile();
        File cPack = put(new File(lib, C + "-work/android-pack/pack.tsv"), "pack C").getParentFile();

        // D: a copy in the app's storage
        File dCopy = put(new File(ext, "games/D game/main"), "MAIN-D").getParentFile();

        // E: a second program of A's .nup on the list (a collection): A's folder is shared
        // every game's old default save folder (Prefs.oldSaveDefault: saves-test/<title ID> beside the game) is protected, though none was ever made
        StorageScan.Roots r = new StorageScan.Roots(ext, files, cache, nb).save(saveA).save(new File(aDir, "saves-test/" + A));
        GameFiles.Folders fs = new GameFiles.Folders(Arrays.asList(builds), Arrays.asList(lib, builds));

        StorageScan.Listed a = new StorageScan.Listed(A, aNup.getPath(), new File(aDir, "pack").getPath());
        StorageScan.Listed b = new StorageScan.Listed(B, bNup.getPath(), bPack.getPath());
        StorageScan.Listed c = new StorageScan.Listed(C, cDump.getPath(), cPack.getPath());
        StorageScan.Listed d = new StorageScan.Listed(D, dCopy.getPath(), null);
        List<StorageScan.Listed> list = new ArrayList<>(Arrays.asList(a, b, c, d));

        // A: the whole build folder of the game, and its app-storage items; never the save
        GameFiles.Plan pa = GameFiles.plan(r, fs, a, list);
        check(pa.folder != null && pa.folder.equals(aDir) && !has(pa, aDir), "A: its build folder, offered by what it holds");
        check(has(pa, aNup) && has(pa, new File(aDir, "pack")) && has(pa, new File(aDir, A + "-work")), "A: the .nup, pack and work folder, each on its own");
        check(pa.items.get(0).file.equals(aNup) || pa.items.get(0).bytes >= pa.items.get(1).bytes, "A: the largest first");
        check(has(pa, new File(ext, "packs/" + A + "-mod-abc123")), "A: the pack of its build with mods");
        check(has(pa, new File(nb, "reuse/" + A)), "A: its build caches");
        check(has(pa, new File(ext, "temp/" + A)) && has(pa, new File(ext, "logs/" + A + "-1.log")), "A: its temporary folder and log");
        for (GameFiles.Item i : pa.items) check(!i.file.getPath().contains("/saves/"), "A: no save is listed: " + i.file);
        check(pa.total() > 0, "A: a size");
        check(!kept(pa, aDir), "A: an old default save that is not there keeps nothing");
        for (GameFiles.Item i : pa.items) {   // the groups and the words of the sheet
            String n = GameFiles.name(i), rel = i.file.getPath();
            if (i.file.equals(aNup)) check(i.gameFile && GameFiles.isGameFile(i) && n.equals("FINAL FANTASY.nup"), "A: the .nup is a game file: " + n);
            if (rel.endsWith("/pack")) check(i.gameFile && GameFiles.isPack(i) && n.equals("pack"), "A: the pack is a game file: " + n);
            if (rel.endsWith("packs/" + A + "-mod-abc123")) check(i.gameFile && GameFiles.isPack(i) && n.equals("Pack with mods (abc123)"), "A: the mod pack: " + n);
            if (rel.endsWith("reuse/" + A)) check(!i.gameFile && n.equals("Build caches"), "A: build caches are app data: " + n);
            if (rel.endsWith("temp/" + A)) check(!i.gameFile && n.equals("Temporary files"), "A: temp is app data: " + n);
            if (rel.endsWith("logs/" + A + "-1.log")) check(!i.gameFile && n.equals("Log (" + A + "-1.log)"), "A: a log without a date: " + n);
        }
        File dated = put(new File(ext, "logs/" + A + "-20261216-215458.log"), "log");
        for (GameFiles.Item i : GameFiles.plan(r, fs, a, list).items) if (i.file.equals(dated)) check(GameFiles.name(i).equals("Log, 16 Dec 21:54"), "a dated log: " + GameFiles.name(i));
        dated.delete();

        // F: a build folder holding a real save (an old default that was used): the folder stays, its .nup and pack are offered one by one
        String F = "0100000000004000";
        File fDir = new File(builds, F);
        File fNup = put(new File(fDir, "F.nup"), "NUP-F");
        File fPack = put(new File(fDir, "pack/pack.tsv"), "pack F").getParentFile();
        File fSave = put(new File(fDir, "saves-test/" + F + "/s.bin"), "SAVE-F").getParentFile();
        StorageScan.Roots rf = new StorageScan.Roots(ext, files, cache, nb).save(saveA).save(fSave);
        StorageScan.Listed f = new StorageScan.Listed(F, fNup.getPath(), fPack.getPath());
        GameFiles.Plan pf = GameFiles.plan(rf, fs, f, Arrays.asList(f));
        check(!has(pf, fDir) && kept(pf, fDir), "F: the folder holding a save is kept");
        check(has(pf, fNup) && has(pf, fPack), "F: its .nup and pack are still offered");
        GameFiles.delete(rf, fs, pf);
        check(!fNup.exists() && !fPack.exists() && new File(fSave, "s.bin").isFile(), "F: .nup and pack deleted, the save stays");

        // B: the .nup, its icon, the work folder beside it and its pack; the original NSP stays and is not even listed
        GameFiles.Plan pb = GameFiles.plan(r, fs, b, list);
        check(has(pb, bNup) && has(pb, bIcon) && has(pb, bWork) && has(pb, bPack), "B: the .nup, icon, work folder and pack");
        check(!has(pb, bNsp) && !has(pb, lib) && !has(pb, bDir), "B: never the original or a folder above the .nup");

        // C: the original dump folder stays; the computer-made pack goes
        GameFiles.Plan pc = GameFiles.plan(r, fs, c, list);
        check(!has(pc, cDump), "C: the dump folder is never offered");
        check(has(pc, cPack), "C: its pack");

        // D: a copy in the app
        GameFiles.Plan pd = GameFiles.plan(r, fs, d, list);
        check(has(pd, dCopy), "D: the copy");

        // A shared with E (another program of the same .nup): its folder is kept, with why
        List<StorageScan.Listed> withE = new ArrayList<>(list);
        withE.add(new StorageScan.Listed(E, aNup.getPath(), new File(aDir, "pack").getPath()));
        GameFiles.Plan pae = GameFiles.plan(r, fs, a, withE);
        check(!has(pae, aNup) && pae.folder == null && kept(pae, aDir) && kept(pae, aNup), "A with E: the shared folder and .nup are not offered");
        check(!has(pae, new File(aDir, "pack")), "A with E: nor the pack E names");

        // Only some ticked: the pack alone goes, the .nup and the folder stay; then the rest, and the emptied folder goes with it
        File gDir = new File(builds, "0100000000005000");
        File gNup = put(new File(gDir, "G.nup"), "NUP-G");
        File gPack = put(new File(gDir, "pack/pack.tsv"), "pack G").getParentFile();
        StorageScan.Listed gl = new StorageScan.Listed("0100000000005000", gNup.getPath(), gPack.getPath());
        GameFiles.Plan pg = GameFiles.plan(r, fs, gl, Arrays.asList(gl));
        List<GameFiles.Item> packOnly = new ArrayList<>();
        for (GameFiles.Item i : pg.items) if (i.file.equals(gPack)) packOnly.add(i);
        GameFiles.delete(r, fs, pg, packOnly);
        check(!gPack.exists() && gNup.isFile() && gDir.isDirectory(), "G: the pack alone went");
        GameFiles.delete(r, fs, GameFiles.plan(r, fs, gl, Arrays.asList(gl)));
        check(!gDir.exists() && builds.isDirectory(), "G: the rest went, and the emptied folder with it; the build folder stays");

        // The guard: never a library or build folder, a folder that holds one, a save, or the wrong shape
        check(GameFiles.refuse(r, fs, GameFiles.Shape.BUILD_GAME_FOLDER, builds) != null, "the build folder itself");
        check(GameFiles.refuse(r, fs, GameFiles.Shape.WORK, sd) != null, "a folder holding the library");
        check(GameFiles.refuse(r, fs, GameFiles.Shape.BUILD_GAME_FOLDER, bDir) != null, "a folder that is not <build folder>/<title ID>");
        check(GameFiles.refuse(r, fs, GameFiles.Shape.NUP, bNsp) != null, "an NSP as a .nup");
        check(GameFiles.refuse(r, fs, GameFiles.Shape.PACK, cDump) != null, "a dump folder as a pack");
        File saveInBuild = put(new File(builds, D + "/save/s.bin"), "SAVE-D").getParentFile();
        StorageScan.Roots r2 = new StorageScan.Roots(ext, files, cache, nb).save(saveA).save(saveInBuild);
        check(GameFiles.refuse(r2, fs, GameFiles.Shape.BUILD_GAME_FOLDER, new File(builds, D)) != null, "a build folder holding a save");

        // Deletion: A and B go; saves, originals, the library and other games stay
        GameFiles.delete(r, fs, pa);
        check(!aDir.exists() && !new File(nb, "reuse/" + A).exists() && !new File(ext, "packs/" + A + "-mod-abc123").exists(), "A deleted");
        check(new File(saveA, "save.bin").isFile(), "A's save stays");
        StorageScan.Result rb = GameFiles.delete(r, fs, pb);
        check(rb.problems.isEmpty(), "B: no problem: " + rb.problems);
        check(!bNup.exists() && !bIcon.exists() && !bWork.exists() && !bPack.exists(), "B deleted");
        check(!bDir.exists(), "B: the emptied folder named after the game goes");
        check(bNsp.isFile() && lib.isDirectory() && builds.isDirectory(), "the original, the library and the build folder stay");
        check(new File(cDump, "main").isFile() && new File(dCopy, "main").isFile(), "the other games stay");

        // A plan made before a file was swapped for something of another shape deletes nothing of it
        GameFiles.Plan pc2 = GameFiles.plan(r, fs, c, list);
        new File(cPack, "pack.tsv").delete();
        StorageScan.Result rc = GameFiles.delete(r, fs, pc2);
        check(cPack.isDirectory() && !rc.problems.isEmpty(), "checked again before the deletion");

        System.out.println("ok");
    }
}
