import io.github.tombytee.fileorganizer.Engine;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.*;
import java.util.concurrent.atomic.AtomicBoolean;

/** Runs on any computer with a JDK. The test folders live under /storage/emulated/0 so the protected-folder rules see a phone-like path. */
public class EngineTest {
    static int checks, failures;
    static void check(boolean ok, String what) { checks++; if (!ok) { failures++; System.out.println("FAIL: " + what); } }
    static void eq(Object a, Object b, String what) { check(Objects.equals(a, b), what + " (got " + a + ", want " + b + ")"); }

    static void write(File dir, String name, String content) throws IOException {
        Files.write(new File(dir, name).toPath(), content.getBytes(StandardCharsets.UTF_8));
    }
    static String read(File f) throws IOException { return new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8); }

    public static void main(String[] args) throws Exception {
        File base = new File("/storage/emulated/0/FOTest" + System.nanoTime());
        check(base.mkdirs(), "test folder can be created under /storage/emulated/0");
        File hist = new File(base.getParentFile(), base.getName() + "-history");

        // categories and names
        eq(Engine.categoryFor("a.JPG"), 0, "jpg is an image");
        eq(Engine.categoryFor("clip.mp4"), 1, "mp4 is a video");
        eq(Engine.categoryFor("song.m4a"), 2, "m4a is music");
        eq(Engine.categoryFor("report.pdf"), 3, "pdf is a document");
        eq(Engine.categoryFor("app.apk"), 4, "apk is software");
        eq(Engine.categoryFor("a.tar.gz"), 5, "gz is an archive");
        eq(Engine.categoryFor("page.html"), 6, "html is a web file");
        eq(Engine.categoryFor("main.py"), 7, "py is code");
        eq(Engine.categoryFor("f.ttf"), 8, "ttf is a font");
        eq(Engine.categoryFor("x.psd"), 9, "psd is a design file");
        eq(Engine.categoryFor("noext"), Engine.OTHERS, "no extension is Others");
        eq(Engine.categoryFor("weird.zzz"), Engine.OTHERS, "unknown extension is Others");
        eq(Engine.numberedName("photo.jpg", 2), "photo (2).jpg", "numbered name");
        eq(Engine.numberedName("a.tar.gz", 1), "a (1).tar.gz", "double extension kept together");
        eq(Engine.numberedName(".bashrc", 1), ".bashrc (1)", "dotfile numbering");
        StringBuilder longName = new StringBuilder();
        for (int i = 0; i < 300; i++) longName.append('a');
        check(Engine.numberedName(longName + ".jpg", 12).getBytes(StandardCharsets.UTF_8).length <= 255, "long names stay under 255 bytes");

        // wildcard and rules
        check(Engine.wildcardMatch("*.psd", "Design.PSD"), "wildcard extension, any case");
        check(Engine.wildcardMatch("screenshot*", "Screenshot_1.png"), "wildcard prefix");
        check(!Engine.wildcardMatch("*.psd", "a.psdx"), "wildcard no match");
        check(Engine.wildcardMatch("a?c", "abc"), "question mark");
        check(Engine.validFolderName("Invoices"), "valid folder name");
        check(!Engine.validFolderName("a/b"), "slash rejected");
        check(!Engine.validFolderName(".."), "dot dot rejected");
        check(!Engine.validFolderName("x."), "trailing dot rejected");
        Engine.RuleParse rp = Engine.parseRules("# note\ninvoice => Invoices\n*.psd => Photoshop\n.heic => Phone photos\nbad line\nx => a/b\n");
        eq(rp.rules.size(), 3, "three valid rules");
        eq(rp.errors.size(), 2, "two errors");
        eq(rp.rules.get(0).pattern, "*invoice*", "plain word matches anywhere");
        eq(rp.rules.get(2).pattern, "*.heic", "leading dot means extension");
        check(rp.errors.get(0).startsWith("Line 5"), "error names the line");

        // protected folders
        check(!Engine.protectedReason(new File("/")).isEmpty(), "root protected");
        check(!Engine.protectedReason(new File("/storage/emulated/0")).isEmpty(), "internal storage root protected");
        check(!Engine.protectedReason(new File("/storage/ABCD-1234")).isEmpty(), "SD card root protected");
        check(!Engine.protectedReason(new File("/storage/emulated/0/Android")).isEmpty(), "Android folder protected");
        check(!Engine.protectedReason(new File("/storage/emulated/0/Android/data/com.x")).isEmpty(), "Android/data protected");
        check(!Engine.protectedReason(new File("/storage/emulated/0/Android/obb")).isEmpty(), "Android/obb protected");
        check(Engine.protectedReason(new File("/storage/emulated/0/Android/media/com.whatsapp")).isEmpty(), "Android/media allowed");
        check(Engine.protectedReason(new File("/storage/emulated/0/Download")).isEmpty(), "Download allowed");
        check(Engine.protectedReason(new File("/storage/ABCD-1234/Photos")).isEmpty(), "folder on SD card allowed");
        check(!Engine.protectedReason(new File("/data/data/x")).isEmpty(), "outside storage protected");

        // scan
        String[] names = { "holiday.jpg", "beach.png", "clip.mp4", "song.mp3", "report.pdf", "setup.apk", "backup.zip", "page.html", "main.py",
                "Roboto.ttf", "design.psd", "mystery.xyz", "invoice-march.pdf", "invoice-april.pdf", "notes.txt" };
        for (String n : names) write(base, n, "content of " + n);
        write(base, ".hidden", "x");
        write(base, "movie.crdownload", "x");
        write(base, "~$lock.docx", "x");
        write(base, "weird\tname.txt", "x");
        new File(base, "OldFolder").mkdir();
        write(new File(base, "OldFolder"), "inner.txt", "keep");
        new File(base, "holiday.jpg").setLastModified(java.sql.Timestamp.valueOf("2025-03-04 12:00:00").getTime());
        Engine.Options opt = new Engine.Options();
        opt.rules = Engine.parseRules("invoice => Invoices\n*.psd => Photoshop").rules;
        Engine.Scan scan = Engine.scan(base, opt);
        eq(scan.error, "", "scan has no error");
        eq(scan.items.size(), names.length + 4, "scan lists files only");
        eq(scan.folders, 1, "one subfolder counted");
        int movable = 0, stays = 0;
        for (Engine.Item it : scan.items) { if (it.skipReason.isEmpty()) movable++; else stays++; }
        eq(movable, names.length, "movable files");
        eq(stays, 4, "hidden, unfinished, lock and odd-name files stay");
        for (Engine.Item it : scan.items) {
            if (it.name.startsWith("invoice")) eq(it.folder, "Invoices", "rule applied to " + it.name);
            if (it.name.equals("design.psd")) eq(it.folder, "Photoshop", "psd rule");
        }
        check(Engine.scan(new File(base, "nope"), opt).error.length() > 0, "missing folder gives an error");

        // organize
        File j1 = new File(hist, "20260101-100000-001-1.journal");
        hist.mkdirs();
        final int[] calls = { 0 };
        Engine.Result r = Engine.organize(scan, j1, (d, t, n) -> calls[0]++, new AtomicBoolean(false));
        eq(r.moved, names.length, "all movable files moved");
        eq(r.skipped, 4, "four skipped");
        eq(r.failed, 0, "no failures");
        check(r.journalOk, "journal ok");
        check(calls[0] > names.length, "progress reported");
        check(new File(base, "Images/beach.png").exists() && new File(base, "Images/holiday.jpg").exists(), "images moved");
        check(new File(base, "Invoices/invoice-march.pdf").exists(), "custom rule folder used");
        check(new File(base, "Photoshop/design.psd").exists(), "psd to Photoshop");
        check(new File(base, "Documents/report.pdf").exists(), "pdf to Documents");
        check(new File(base, ".hidden").exists() && new File(base, "movie.crdownload").exists(), "skipped files untouched");
        check(new File(base, "OldFolder/inner.txt").exists(), "existing folder preserved, not entered");
        eq(read(new File(base, "Others/mystery.xyz")), "content of mystery.xyz", "contents intact");

        // names already taken: never overwrite
        write(base, "beach.png", "NEW beach");
        Engine.Scan s2 = Engine.scan(base, new Engine.Options());
        File j2 = new File(hist, "20260101-110000-002-2.journal");
        Engine.Result r2 = Engine.organize(s2, j2, null, null);
        eq(r2.moved, 1, "second run moves the new file");
        eq(r2.renamed, 1, "renamed because the name was taken");
        eq(read(new File(base, "Images/beach.png")), "content of beach.png", "old file not overwritten");
        eq(read(new File(base, "Images/beach (1).png")), "NEW beach", "new file numbered");

        // undo the second run, then the first
        Engine.Result u2 = Engine.undo(j2, null, null);
        eq(u2.moved, 1, "second run undone");
        eq(read(new File(base, "beach.png")), "NEW beach", "file back in place");
        check(!new File(base, "Images/beach (1).png").exists(), "moved file gone from category");
        Engine.Result u1 = Engine.undo(j1, null, null);
        eq(u1.moved, names.length, "first run undone");
        eq(u1.failed, 0, "undo had no failures");
        eq(read(new File(base, "report.pdf")), "content of report.pdf", "restored contents");
        check(new File(base, "Images").isDirectory(), "category folders stay after undo");
        eq(read(new File(base, "beach (1).png")), "content of beach.png", "restored file numbered because beach.png is occupied");

        // a file edited after organizing is not touched by undo
        for (String d : new String[] { "Images", "Invoices", "Photoshop", "Documents", "Others" }) { /* leave */ }
        File dirE = new File(base, "edit"); dirE.mkdir();
        write(dirE, "doc.txt", "original");
        Engine.Scan s3 = Engine.scan(dirE, new Engine.Options());
        File j3 = new File(hist, "20260101-120000-003-3.journal");
        Engine.organize(s3, j3, null, null);
        write(new File(dirE, "Documents"), "doc.txt", "edited later, much longer text");
        Engine.Result u3 = Engine.undo(j3, null, null);
        eq(u3.moved, 0, "edited file not restored");
        eq(u3.skipped, 1, "edited file skipped");
        check(u3.entries.get(0).detail.startsWith("Changed since"), "reason given");

        // month folders
        File dirM = new File(base, "month"); dirM.mkdir();
        write(dirM, "old.jpg", "x");
        new File(dirM, "old.jpg").setLastModified(java.sql.Timestamp.valueOf("2024-06-15 12:00:00").getTime());
        Engine.Options mo = new Engine.Options(); mo.byMonth = true;
        Engine.Scan sm = Engine.scan(dirM, mo);
        eq(sm.items.get(0).month, "2024-06", "month detected");
        File jm = new File(hist, "20260101-130000-004-4.journal");
        Engine.Result rm = Engine.organize(sm, jm, null, null);
        eq(rm.moved, 1, "month run moved");
        check(new File(dirM, "Images/2024-06/old.jpg").exists(), "file in month folder");
        eq(Engine.undo(jm, null, null).moved, 1, "month undo");
        check(new File(dirM, "old.jpg").exists(), "month file restored");

        // a link where a category folder should be: it is never reused, a numbered folder is used instead
        File dirC = new File(base, "clash"); dirC.mkdir();
        File elsewhere = new File(base, "elsewhere"); elsewhere.mkdir();
        Files.createSymbolicLink(new File(dirC, "Images").toPath(), elsewhere.toPath());
        write(dirC, "a.jpg", "pic");
        Engine.Scan sc = Engine.scan(dirC, new Engine.Options());
        Engine.Result rc = Engine.organize(sc, new File(hist, "20260101-140000-005-5.journal"), null, null);
        check(Files.isSymbolicLink(new File(dirC, "Images").toPath()), "link named like a category is untouched");
        check(new File(dirC, "Images (1)/a.jpg").exists(), "numbered category folder used");
        check(elsewhere.list().length == 0, "nothing moved through the link");
        eq(rc.failed, 0, "no failure on name clash");

        // cancel
        File dirX = new File(base, "cancel"); dirX.mkdir();
        for (int i = 0; i < 20; i++) write(dirX, "f" + i + ".txt", "x");
        AtomicBoolean stop = new AtomicBoolean(false);
        Engine.Result rx = Engine.organize(Engine.scan(dirX, new Engine.Options()), new File(hist, "20260101-150000-006-6.journal"),
                (d, t, n) -> { if (d == 5) stop.set(true); }, stop);
        check(rx.cancelled, "cancel flagged");
        check(rx.moved > 0 && rx.moved < 20, "some moved before cancel");
        eq(rx.moved + rx.skipped, 20, "every file accounted for");

        // forged journal cannot escape the folder
        File forged = new File(hist, "20260101-160000-007-7.journal");
        Files.write(forged.toPath(), (base.getPath() + "/edit\n" + "../../evil\tDocuments/doc.txt\t\n" + "x\t../outside/doc.txt\t\n").getBytes(StandardCharsets.UTF_8));
        Engine.Result rf = Engine.undo(forged, null, null);
        eq(rf.failed, 2, "forged entries rejected");
        eq(rf.moved, 0, "nothing moved by a forged record");

        // history list
        List<Engine.Run> runs = Engine.listHistory(hist);
        check(runs.size() >= 6, "history lists runs");
        check(runs.get(0).path.getName().compareTo(runs.get(runs.size() - 1).path.getName()) > 0, "newest first");
        check(Engine.humanSize(1536).equals("1.5 KB"), "human size");

        // protected folder is refused by organize
        Engine.Scan bad = new Engine.Scan();
        bad.folder = new File("/storage/emulated/0");
        bad.items.add(new Engine.Item());
        bad.items.get(0).name = "x.txt";
        bad.items.get(0).skipReason = "";
        Engine.Result rb = Engine.organize(bad, new File(hist, "20260101-170000-008-8.journal"), null, null);
        eq(rb.moved, 0, "protected folder moves nothing");
        eq(rb.failed, 1, "protected folder reports failure");

        // cleanup
        deleteTree(base); deleteTree(hist);
        System.out.println(checks + " checks, " + failures + " failures");
        System.exit(failures == 0 ? 0 : 1);
    }
    static void deleteTree(File f) {
        File[] kids = f.listFiles();
        if (kids != null) for (File k : kids) deleteTree(k);
        f.delete();
    }
}
