package io.github.tombytee.fileorganizer;

import java.io.File;
import java.io.IOException;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.nio.file.AccessDeniedException;
import java.nio.file.FileAlreadyExistsException;
import java.nio.file.FileSystemException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.NoSuchFileException;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Calendar;
import java.util.Collections;
import java.util.Comparator;
import java.util.Date;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * The file organizing engine. Pure Java, no Android classes, so it can be tested on any computer.
 * Safety rules (same as the Windows app): never delete, never overwrite, one undo record written before each move,
 * subfolders are never entered, and protected folders are refused.
 */
public final class Engine {
    private Engine() {}

    public static final String[] NAMES = { "Images", "Videos", "Music", "Documents", "Software", "Archives",
            "Web Files", "Code", "Fonts", "Design Files", "Others" };
    public static final int COUNT = 11, OTHERS = 10, CUSTOM = 11;   // CUSTOM is only used as a display tile

    private static final String[] EXT = {
        "jpg jpeg jpe jfif png gif bmp dib tif tiff webp heic heif avif ico cur svg svgz raw cr2 cr3 nef nrw arw srf sr2 dng orf rw2 raf pef srw x3f jp2 j2k jxl tga pcx ppm pgm pbm pnm hdr exr dds wmf emf apng",
        "mp4 m4v mkv avi mov wmv flv f4v webm mpg mpeg mpe m2v 3gp 3g2 mts m2ts vob ogv rm rmvb asf divx xvid mxf swf srt vtt ass ssa sub",
        "mp3 wav flac aac m4a m4b m4r ogg oga opus wma aiff aif aifc alac ape wv mid midi amr au ra mka ac3 dts caf dsf m3u m3u8 pls cue",
        "pdf doc docx docm dot dotx odt rtf txt text md markdown tex log wps wpd pages xls xlsx xlsm xlsb xlt xltx ods csv tsv numbers ppt pptx pptm pps ppsx pot potx odp key epub mobi azw azw3 fb2 djvu xps oxps odg odf one pub msg eml vcf ics vsd vsdx mpp accdb mdb",
        "exe msi msix msixbundle appx appxbundle msp msu apk apks apkm xapk aab obb ipa jar deb rpm appimage dmg pkg com scr dll sys drv ocx cab appinstaller vsix crx xpi",
        "zip rar 7z tar gz tgz bz2 tbz tbz2 xz txz zst tzst lz lz4 lzma lzh lha z arj ace zipx war ear iso img vhd vhdx vmdk r00 r01 r02 z01 z02 001 002 003 part1",
        "html htm xhtml mhtml mht css scss sass less js mjs cjs jsx php phtml asp aspx jsp vue svelte astro webmanifest wasm rss atom htaccess",
        "c h cc cpp cxx hpp hh hxx cs java kt kts py pyw ipynb rb go rs swift m mm dart scala lua pl pm r jl f f90 f95 for pas asm s v sv vhd vhdl sql ts tsx sh bash zsh bat cmd ps1 psm1 vbs ahk json jsonc xml yaml yml toml ini cfg conf properties gradle cmake mk sln csproj vcxproj hs clj ex exs erl elm groovy proto smali dex class pyc o obj lib a lock env reg inf",
        "ttf otf woff woff2 eot fon fnt ttc pfb pfm bdf pcf dfont",
        "psd psb ai eps indd indt idml xd fig sketch afdesign afphoto afpub cdr xcf kra clip procreate aep aet prproj drp veg blend fbx stl 3ds max ma mb c4d dwg dxf skp step stp iges igs glb gltf 3mf cube lut abr ase aco",
    };
    private static final Map<String, Integer> EXT_MAP = new HashMap<>();
    static {
        for (int c = 0; c < EXT.length; c++)
            for (String e : EXT[c].split(" ")) if (!EXT_MAP.containsKey(e)) EXT_MAP.put(e, c);   // first category wins
    }

    // ---------------------------------------------------------------- data
    public static final class Rule { public final String pattern, folder; Rule(String p, String f) { pattern = p; folder = f; } }
    public static final class Options { public boolean byMonth; public List<Rule> rules = new ArrayList<>(); }
    public static final class Item {
        public String name, folder = "", month = "", skipReason = "";
        public long size, mtime;
        public int category;
        public int tile() { return folder.isEmpty() ? category : CUSTOM; }
    }
    public static final class Scan {
        public File folder;
        public List<Item> items = new ArrayList<>();
        public int folders;
        public String error = "", warning = "";
    }
    public static final int MOVED = 0, SKIPPED = 1, FAILED = 2;
    public static final class Entry { public final String name, detail; public final int status; Entry(String n, int s, String d) { name = n; status = s; detail = d; } }
    public static final class Result {
        public int moved, skipped, failed, renamed;
        public boolean cancelled, journalOk = true;
        public List<Entry> entries = new ArrayList<>();
        void add(String name, int status, String detail) {
            entries.add(new Entry(name, status, detail));
            if (status == MOVED) moved++; else if (status == SKIPPED) skipped++; else failed++;
        }
    }
    public interface Progress { void update(int done, int total, String name); }

    // ---------------------------------------------------------------- names
    public static String extension(String name) {
        int d = name.lastIndexOf('.');
        if (d < 0 || d == name.length() - 1) return "";
        return name.substring(d + 1).toLowerCase(Locale.ROOT);
    }
    public static int categoryFor(String name) {
        Integer c = EXT_MAP.get(extension(name));
        return c == null ? OTHERS : c;
    }
    private static int utf8Len(String s) { return s.getBytes(StandardCharsets.UTF_8).length; }
    /** "photo.jpg" -> "photo (2).jpg"; keeps .tar.gz together and stays under the 255 byte file name limit. */
    public static String numberedName(String name, int n) {
        int dot = name.lastIndexOf('.');
        if (dot <= 0) dot = name.length();
        if (dot > 4 && name.substring(dot - 4, dot).equalsIgnoreCase(".tar")) dot -= 4;
        String suffix = " (" + n + ")", stem = name.substring(0, dot), ext = name.substring(dot);
        while (utf8Len(stem) + utf8Len(suffix) + utf8Len(ext) > 250 && stem.length() > 1) {
            int cut = stem.length() - 1;
            if (Character.isLowSurrogate(stem.charAt(cut)) && cut > 0) cut--;
            stem = stem.substring(0, cut);
        }
        return stem + suffix + ext;
    }

    // ---------------------------------------------------------------- custom rules
    public static boolean wildcardMatch(String patternIn, String nameIn) {
        String p = patternIn.toLowerCase(Locale.ROOT), n = nameIn.toLowerCase(Locale.ROOT);
        int pi = 0, ni = 0, star = -1, mark = 0;
        while (ni < n.length()) {
            if (pi < p.length() && (p.charAt(pi) == '?' || p.charAt(pi) == n.charAt(ni))) { pi++; ni++; }
            else if (pi < p.length() && p.charAt(pi) == '*') { star = pi++; mark = ni; }
            else if (star >= 0) { pi = star + 1; ni = ++mark; }
            else return false;
        }
        while (pi < p.length() && p.charAt(pi) == '*') pi++;
        return pi == p.length();
    }
    public static boolean validFolderName(String name) {
        if (name.isEmpty() || name.length() > 60 || name.equals(".") || name.equals("..")) return false;
        char last = name.charAt(name.length() - 1);
        if (last == '.' || last == ' ' || name.charAt(0) == ' ') return false;
        for (int i = 0; i < name.length(); i++) {
            char c = name.charAt(i);
            if (c < 32 || "<>:\"/\\|?*".indexOf(c) >= 0) return false;   // also keeps SD cards (FAT) happy
        }
        return true;
    }
    public static final class RuleParse { public final List<Rule> rules = new ArrayList<>(); public final List<String> errors = new ArrayList<>(); }
    public static RuleParse parseRules(String text) {
        RuleParse out = new RuleParse();
        String[] lines = text.split("\n", -1);
        for (int i = 0; i < lines.length; i++) {
            String l = lines[i].trim();
            if (l.isEmpty() || l.charAt(0) == '#') continue;
            String where = "Line " + (i + 1) + ": ";
            int arrow = l.indexOf("=>");
            if (arrow < 0) { out.errors.add(where + "use  pattern => Folder"); continue; }
            String pattern = l.substring(0, arrow).trim(), folder = l.substring(arrow + 2).trim();
            if (pattern.isEmpty() || pattern.length() > 100) { out.errors.add(where + "the pattern is empty or too long"); continue; }
            if (!validFolderName(folder)) { out.errors.add(where + "\"" + folder + "\" is not a valid folder name"); continue; }
            if (out.rules.size() >= 100) { out.errors.add(where + "at most 100 rules"); continue; }
            boolean wild = pattern.indexOf('*') >= 0 || pattern.indexOf('?') >= 0;
            if (!wild) pattern = pattern.charAt(0) == '.' ? "*" + pattern : "*" + pattern + "*";   // ".psd" = extension, "invoice" = anywhere in the name
            out.rules.add(new Rule(pattern, folder));
        }
        return out;
    }

    // ---------------------------------------------------------------- protected folders
    /** Empty if the folder may be organized, otherwise the reason it may not. */
    public static String protectedReason(File folder) {
        String p;
        try { p = folder.getCanonicalPath(); } catch (IOException e) { return "This folder cannot be opened."; }
        String[] seg = p.split("/");   // seg[0] is "" for an absolute path
        if (seg.length < 2 || !seg[1].equals("storage"))
            return "Only folders on your phone's storage or SD card can be organized.";
        int rootDepth = (seg.length > 2 && seg[2].equals("emulated")) ? 4 : 3;   // /storage/emulated/0 or /storage/XXXX-XXXX
        if (seg.length <= rootDepth)
            return "Choose a folder inside your storage, such as Download, not the whole storage.";
        String first = seg[rootDepth].toLowerCase(Locale.ROOT);
        if (first.equals("android")) {
            String second = seg.length > rootDepth + 1 ? seg[rootDepth + 1].toLowerCase(Locale.ROOT) : "";
            if (second.isEmpty() || second.equals("data") || second.equals("obb"))
                return "This is Android's app data folder and is protected.";
        }
        return "";
    }

    // ---------------------------------------------------------------- scanning
    private static boolean isTransportStream(File f) {   // .ts is both TypeScript and MPEG transport stream
        try (RandomAccessFile r = new RandomAccessFile(f, "r")) {
            byte[] buf = new byte[377];
            r.readFully(buf);
            return buf[0] == 0x47 && buf[188] == 0x47 && buf[376] == 0x47;
        } catch (IOException e) { return false; }
    }
    private static String skipReason(File f, String name) {
        if (Files.isSymbolicLink(f.toPath())) return "Symbolic link";
        if (name.charAt(0) == '.') return "Hidden file (starts with a dot)";
        if (name.indexOf('\n') >= 0 || name.indexOf('\t') >= 0 || name.indexOf('\r') >= 0) return "Name has an unusual character";
        if (name.startsWith("~$")) return "Temporary Office lock file";
        String ext = extension(name);
        switch (ext) {
            case "crdownload": case "part": case "partial": case "download": case "opdownload": case "tmp": case "!ut": case "temp":
                return "Unfinished download or temporary file";
            default: return "";
        }
    }
    private static final SimpleDateFormat MONTH = new SimpleDateFormat("yyyy-MM", Locale.ROOT);

    public static Scan scan(File folder, Options opt) {
        Scan s = new Scan();
        s.folder = folder;
        if (!folder.exists()) { s.error = "This folder no longer exists."; return s; }
        if (!folder.isDirectory()) { s.error = "That is not a folder."; return s; }
        s.error = protectedReason(folder);
        if (!s.error.isEmpty()) return s;
        File[] list = folder.listFiles();
        if (list == null) { s.error = "This folder cannot be read. Check that file access is allowed."; return s; }
        boolean project = false;
        for (File f : list) {
            String name = f.getName();
            String low = name.toLowerCase(Locale.ROOT);
            if (low.equals(".git") || low.equals("node_modules")) project = true;
            if (f.isDirectory()) { s.folders++; continue; }
            if (low.equals("index.html") || low.equals("package.json") || low.equals("makefile") || low.equals("androidmanifest.xml")
                    || low.equals("requirements.txt") || low.equals("build.gradle")) project = true;
            Item it = new Item();
            it.name = name;
            it.size = f.length();
            it.mtime = f.lastModified();
            it.skipReason = skipReason(f, name);
            it.category = categoryFor(name);
            for (Rule r : opt.rules) if (wildcardMatch(r.pattern, name)) { it.folder = r.folder; break; }
            if (opt.byMonth && it.mtime > 315532800000L) {   // after 1980
                synchronized (MONTH) { it.month = MONTH.format(new Date(it.mtime)); }
            }
            if (extension(name).equals("ts") && it.skipReason.isEmpty() && isTransportStream(f)) it.category = 1;
            s.items.add(it);
        }
        Collections.sort(s.items, new Comparator<Item>() {
            @Override public int compare(Item a, Item b) { return a.name.compareToIgnoreCase(b.name); }
        });
        if (project) s.warning = "This looks like a code or website project. Moving files can break links and builds.";
        return s;
    }

    // ---------------------------------------------------------------- errors
    static String errorText(IOException e) {
        // never include the original message: it can contain file names, and these texts end up in problem reports
        if (e instanceof AccessDeniedException) return "Access denied (no permission, or the file is in use)";
        if (e instanceof NoSuchFileException) return "File or folder no longer exists";
        String m = String.valueOf(e.getMessage()).toLowerCase(Locale.ROOT);
        if (m.contains("no space")) return "Storage is full";
        if (m.contains("read-only")) return "Storage is read-only";
        if (m.contains("too long")) return "File name is too long";
        if (m.contains("cross-device") || m.contains("different")) return "Destination is on a different storage";
        return "Could not move the file";
    }

    // ---------------------------------------------------------------- undo record (UTF-8, tab separated)
    private static void writeLine(OutputStream o, String line) throws IOException {
        o.write((line + "\n").getBytes(StandardCharsets.UTF_8));
        o.flush();
    }
    /** Size and modification time survive a rename, so a mismatch means a different or edited file. */
    private static String stamp(File f) { return f.length() + ":" + f.lastModified(); }

    public static final class Move { public String original, moved, stamp = ""; }
    public static final class Journal { public String folder = ""; public List<Move> moves = new ArrayList<>(); }
    public static Journal readJournal(File path) {
        try {
            byte[] bytes = Files.readAllBytes(path.toPath());
            if (bytes.length == 0 || bytes.length > (64 << 20)) return null;
            String all = new String(bytes, StandardCharsets.UTF_8);
            Journal j = new Journal();
            int at = 0;
            boolean first = true;
            int end;
            while ((end = all.indexOf('\n', at)) >= 0) {   // a last line without its newline was cut off mid-write: ignored
                String line = all.substring(at, end);
                at = end + 1;
                if (first) { j.folder = line; first = false; continue; }
                if (line.equals("!")) { if (!j.moves.isEmpty()) j.moves.remove(j.moves.size() - 1); continue; }
                int tab = line.indexOf('\t');
                if (tab < 0) continue;
                int tab2 = line.indexOf('\t', tab + 1);
                Move m = new Move();
                m.original = line.substring(0, tab);
                m.moved = tab2 < 0 ? line.substring(tab + 1) : line.substring(tab + 1, tab2);
                if (tab2 >= 0) m.stamp = line.substring(tab2 + 1);
                j.moves.add(m);
            }
            return j.folder.isEmpty() ? null : j;
        } catch (IOException e) { return null; }
    }

    // ---------------------------------------------------------------- moving
    private interface Before { boolean record(String finalName); }

    /** Moves src into dir as `name`, or "name (n).ext" if that is taken. Files.move without options refuses to overwrite. */
    private static String moveNoOverwrite(File src, File dir, String name, String[] finalName, Before before, Runnable withdraw) {
        for (int n = 0; n < 10000; n++) {
            String fn = n == 0 ? name : numberedName(name, n);
            finalName[0] = fn;
            Path dst = new File(dir, fn).toPath();
            if (Files.exists(dst, LinkOption.NOFOLLOW_LINKS)) continue;
            if (before != null && !before.record(fn)) return "Not moved: the undo record could not be saved";
            try {
                Files.move(src.toPath(), dst);
                return null;
            } catch (FileAlreadyExistsException e) {
                if (withdraw != null) withdraw.run();   // somebody created it in between: try the next number
            } catch (IOException e) {
                if (withdraw != null) withdraw.run();
                return errorText(e);
            }
        }
        return "Too many files with the same name";
    }

    /** Creates (or reuses) a real folder called base inside root. A file or link with that name is never reused. */
    private static String makeFolder(File root, String base, String[] error) {
        for (int n = 0; n < 100; n++) {
            String out = n == 0 ? base : base + " (" + n + ")";
            Path p = new File(root, out).toPath();
            try {
                Files.createDirectory(p);
                return out;
            } catch (FileAlreadyExistsException e) {
                if (Files.isDirectory(p, LinkOption.NOFOLLOW_LINKS)) return out;
            } catch (IOException e) {
                error[0] = errorText(e);
                return null;
            }
        }
        error[0] = "Could not create the folder";
        return null;
    }

    public static Result organize(Scan scan, File journalFile, Progress progress, AtomicBoolean cancel) {
        final Result r = new Result();
        String blocked = scan.error.isEmpty() ? protectedReason(scan.folder) : scan.error;
        OutputStream journal = null;
        Map<String, String> folders = new HashMap<>();   // "category|month" -> relative folder
        int total = scan.items.size();
        try {
            for (int i = 0; i < total; i++) {
                final Item it = scan.items.get(i);
                if (progress != null) progress.update(i, total, it.name);
                if (cancel != null && cancel.get()) r.cancelled = true;
                if (r.cancelled) { r.add(it.name, SKIPPED, "Cancelled"); continue; }
                if (!blocked.isEmpty()) { r.add(it.name, FAILED, blocked); continue; }
                if (!it.skipReason.isEmpty()) { r.add(it.name, SKIPPED, it.skipReason); continue; }
                File src = new File(scan.folder, it.name);
                if (!Files.exists(src.toPath(), LinkOption.NOFOLLOW_LINKS)) { r.add(it.name, SKIPPED, "File or folder no longer exists"); continue; }
                if (src.isDirectory()) { r.add(it.name, SKIPPED, "Now a folder"); continue; }

                // the undo record must exist before anything moves
                if (journal == null && r.journalOk && journalFile != null) {
                    try {
                        journal = Files.newOutputStream(journalFile.toPath(), StandardOpenOption.CREATE_NEW, StandardOpenOption.WRITE);
                        writeLine(journal, scan.folder.getPath());
                    } catch (IOException e) { r.journalOk = false; }
                }
                if (!r.journalOk) { r.add(it.name, FAILED, "Not moved: the undo record could not be saved"); continue; }

                String base = it.folder.isEmpty() ? NAMES[it.category] : it.folder;
                String key = base.toLowerCase(Locale.ROOT) + "|" + it.month;
                String dirName = folders.get(key);
                if (dirName == null) {
                    String[] err = new String[1];
                    String made = validFolderName(base) ? makeFolder(scan.folder, base, err) : null;
                    if (made == null) { r.add(it.name, FAILED, validFolderName(base) ? "Could not create folder: " + err[0] : "Invalid folder name in a custom rule"); continue; }
                    if (!it.month.isEmpty()) {
                        String sub = makeFolder(new File(scan.folder, made), it.month, err);
                        if (sub == null) { r.add(it.name, FAILED, "Could not create folder: " + err[0]); continue; }
                        made = made + "/" + sub;
                    }
                    dirName = made;
                    folders.put(key, dirName);
                }
                final String stamp = stamp(src);
                final String dirFinal = dirName;
                final OutputStream j = journal;
                Before before = new Before() {
                    @Override public boolean record(String to) {
                        try { writeLine(j, it.name + "\t" + dirFinal + "/" + to + "\t" + stamp); return true; }
                        catch (IOException e) { r.journalOk = false; return false; }
                    }
                };
                Runnable withdraw = new Runnable() {
                    @Override public void run() { try { writeLine(j, "!"); } catch (IOException e) { r.journalOk = false; } }
                };
                String[] fin = new String[1];
                String error = moveNoOverwrite(src, new File(scan.folder, dirName), it.name, fin, before, withdraw);
                if (error != null) { r.add(it.name, FAILED, r.journalOk ? error : "Not moved: the undo record could not be saved"); continue; }
                if (!fin[0].equals(it.name)) { r.renamed++; r.add(it.name, MOVED, dirName + "/" + fin[0] + "  (renamed, name was taken)"); }
                else r.add(it.name, MOVED, dirName);
            }
        } finally {
            if (journal != null) try { journal.close(); } catch (IOException ignored) { }
        }
        if (progress != null) progress.update(total, total, "");
        return r;
    }

    /** A journal entry must stay inside the folder it was recorded for. */
    static boolean safeRelative(String rel, int separators) {
        if (rel.isEmpty() || rel.indexOf('\\') >= 0 || rel.indexOf('\0') >= 0) return false;
        String[] parts = rel.split("/", -1);
        for (String part : parts) if (part.isEmpty() || part.equals(".") || part.equals("..")) return false;
        return parts.length - 1 == separators;
    }

    public static Result undo(File journalFile, Progress progress, AtomicBoolean cancel) {
        Result r = new Result();
        Journal j = readJournal(journalFile);
        if (j == null) { r.add("Undo record", FAILED, "Could not be read"); return r; }
        File folder = new File(j.folder);
        if (!folder.isDirectory()) {   // e.g. an SD card that was removed: failed, so the record is kept for later
            r.add(folder.getName(), FAILED, "Folder is not available. Reconnect the storage and try again.");
            return r;
        }
        String blocked = protectedReason(folder);
        int total = j.moves.size();
        for (int i = 0; i < total; i++) {
            Move m = j.moves.get(total - 1 - i);
            if (progress != null) progress.update(i, total, m.original);
            if (cancel != null && cancel.get()) r.cancelled = true;
            if (r.cancelled) { r.add(m.original, SKIPPED, "Cancelled"); continue; }
            if (!blocked.isEmpty() || !safeRelative(m.original, 0) || !(safeRelative(m.moved, 1) || safeRelative(m.moved, 2))) {
                r.add(m.original, FAILED, "Invalid or protected path"); continue;
            }
            File src = new File(folder, m.moved);
            if (!Files.exists(src.toPath(), LinkOption.NOFOLLOW_LINKS)) { r.add(m.original, SKIPPED, "No longer at " + m.moved); continue; }
            if (src.isDirectory()) { r.add(m.original, SKIPPED, "Now a folder: " + m.moved); continue; }
            boolean linked = false;
            for (int cut = m.moved.indexOf('/'); cut >= 0; cut = m.moved.indexOf('/', cut + 1))
                if (Files.isSymbolicLink(new File(folder, m.moved.substring(0, cut)).toPath())) linked = true;
            if (linked) { r.add(m.original, FAILED, "The category folder is now a link"); continue; }
            if (!m.stamp.isEmpty() && !stamp(src).equals(m.stamp)) { r.add(m.original, SKIPPED, "Changed since organizing, left at " + m.moved); continue; }
            String[] fin = new String[1];
            String error = moveNoOverwrite(src, folder, m.original, fin, null, null);
            if (error != null) { r.add(m.original, FAILED, error); continue; }
            if (!fin[0].equals(m.original)) { r.renamed++; r.add(m.original, MOVED, "Restored as " + fin[0]); }
            else r.add(m.original, MOVED, "Restored");
        }
        if (progress != null) progress.update(total, total, "");
        return r;
    }

    // ---------------------------------------------------------------- history
    public static final class Run { public File path; public String folder; public long when; public int count; public boolean undone; }

    public static File newJournal(File dir) {
        dir.mkdirs();
        String stamp = new SimpleDateFormat("yyyyMMdd-HHmmss-SSS", Locale.ROOT).format(new Date());
        return new File(dir, stamp + "-" + (COUNTER.incrementAndGet() % 1000) + ".journal");
    }
    private static final java.util.concurrent.atomic.AtomicInteger COUNTER = new java.util.concurrent.atomic.AtomicInteger();

    public static List<Run> listHistory(File dir) {
        List<Run> runs = new ArrayList<>();
        String[] names = dir.list();
        if (names == null) return runs;
        List<String> sorted = new ArrayList<>();
        for (String n : names) if (n.endsWith(".journal") || n.endsWith(".journal.undone")) sorted.add(n);
        Collections.sort(sorted, Collections.reverseOrder());
        SimpleDateFormat f = new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT);
        for (String n : sorted) {
            if (runs.size() >= 200) break;
            Run run = new Run();
            run.path = new File(dir, n);
            run.undone = n.endsWith(".undone");
            Journal j = readJournal(run.path);
            if (j == null || j.moves.isEmpty()) continue;
            run.folder = j.folder;
            run.count = j.moves.size();
            try { run.when = n.length() >= 15 ? f.parse(n.substring(0, 15)).getTime() : 0; } catch (Exception e) { run.when = 0; }
            runs.add(run);
        }
        return runs;
    }

    /** Counts used by the review screen. */
    public static String humanSize(long b) {
        String[] u = { "B", "KB", "MB", "GB", "TB" };
        double v = b;
        int i = 0;
        while (v >= 1024 && i < 4) { v /= 1024; i++; }
        return (i == 0 || v >= 100) ? String.format(Locale.ROOT, "%.0f %s", v, u[i]) : String.format(Locale.ROOT, "%.1f %s", v, u[i]);
    }
}
