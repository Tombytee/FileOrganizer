package io.github.tombytee.fileorganizer;

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

/** Builds the GitHub issue (or email) for the in-app feedback form. Pure Java. File names and folders are never included. */
public final class Feedback {
    private Feedback() {}

    public static final String[] TYPES = { "Bug", "Suggestion", "Question", "Feedback" };
    public static final int BUG = 0;

    public static final class Env {
        public String version = "", android = "", device = "";
        public boolean dark, byMonth;
        public int moved = -1, skipped, failed;
        public List<String> problems = new ArrayList<>();
    }

    public static String urlEncode(String s) {
        final String hex = "0123456789ABCDEF";
        StringBuilder out = new StringBuilder();
        for (byte b : s.getBytes(StandardCharsets.UTF_8)) {
            int c = b & 0xff;
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') out.append((char) c);
            else out.append('%').append(hex.charAt(c >> 4)).append(hex.charAt(c & 15));
        }
        return out.toString();
    }

    public static String clean(String in) {
        StringBuilder out = new StringBuilder();
        for (int i = 0; i < in.length(); i++) {
            char c = in.charAt(i);
            if (c == '\r') { if (i + 1 < in.length() && in.charAt(i + 1) == '\n') continue; c = '\n'; }
            if (c < 32 && c != '\n' && c != '\t') continue;
            if (c == 0x7f) continue;
            out.append(c);
        }
        return out.toString().replaceAll("^[ \\t\\n]+|[ \\t\\n]+$", "");
    }

    private static String cut(String s, int max) {   // never splits a surrogate pair
        if (s.length() <= max) return s;
        int n = max;
        if (n > 0 && Character.isHighSurrogate(s.charAt(n - 1))) n--;
        return s.substring(0, n);
    }

    public static String title(int type, String message) {
        String m = clean(message);
        int end = m.indexOf('\n');
        String line = (end < 0 ? m : m.substring(0, end)).replace('\t', ' ').trim();
        if (line.isEmpty()) line = "(no title)";
        if (line.length() > 70) {
            line = cut(line, 70);
            int sp = line.lastIndexOf(' ');
            if (sp > 40) line = line.substring(0, sp);
            line += "…";
        }
        return "[" + TYPES[type >= 0 && type < TYPES.length ? type : 3] + "] " + line;
    }

    public static String diagnostics(Env e) {
        StringBuilder d = new StringBuilder();
        d.append("- App version: ").append(e.version).append(" (Android)\n");
        d.append("- Android: ").append(e.android).append("\n");
        d.append("- Phone: ").append(e.device).append("\n");
        d.append("- Theme: ").append(e.dark ? "dark" : "light").append("\n");
        d.append("- Month folders: ").append(e.byMonth ? "on" : "off").append("\n");
        if (e.moved >= 0) d.append("- Last run: ").append(e.moved).append(" moved, ").append(e.skipped).append(" skipped, ").append(e.failed).append(" failed\n");
        else d.append("- Last run: none in this session\n");
        Map<String, Integer> counts = new TreeMap<>();
        for (String p : e.problems) counts.put(p, counts.containsKey(p) ? counts.get(p) + 1 : 1);
        int shown = 0;
        for (Map.Entry<String, Integer> c : counts.entrySet()) {
            if (++shown > 5) break;
            d.append("- Problem: ").append(c.getKey()).append(c.getValue() > 1 ? " (x" + c.getValue() + ")" : "").append("\n");
        }
        return d.toString();
    }

    public static String body(String message, String diag, boolean shortened) {
        StringBuilder b = new StringBuilder(clean(message));
        if (shortened) b.append("\n\n_(The message was shortened to fit. The full text is on your clipboard: paste it here to replace this box.)_");
        if (!diag.isEmpty()) b.append("\n\n---\n<details><summary>Technical details (sent from the app)</summary>\n\n").append(diag).append("\n</details>\n");
        return b.toString();
    }

    public static String fullReport(int type, String message, String diag) {
        String m = clean(message);
        String out = title(type, m) + "\n\n" + m;
        if (!diag.isEmpty()) out += "\n\n---\nTechnical details\n" + diag;
        return out;
    }

    private interface Build { String url(String message, boolean cut); }

    /** Largest message prefix whose URL still fits `limit` characters. */
    private static String fit(int limit, String message, Build build, boolean[] shortened) {
        String m = clean(message);
        String url = build.url(m, false);
        shortened[0] = false;
        if (url.length() <= limit) return url;
        shortened[0] = true;
        int lo = 0, hi = m.length();
        while (lo < hi) {
            int mid = (lo + hi + 1) / 2;
            if (build.url(cut(m, mid), true).length() <= limit) lo = mid; else hi = mid - 1;
        }
        return build.url(cut(m, lo), true);
    }

    public static String issuesListUrl(String repo) { return "https://github.com/" + repo + "/issues"; }

    public static String issueUrl(final String repo, int type, String message, final String diag, boolean[] shortened) {
        final String title = title(type, message);
        return fit(6000, message, new Build() {
            @Override public String url(String m, boolean cut) {
                return "https://github.com/" + repo + "/issues/new?template=in-app-report.md&title=" + urlEncode(title) + "&body=" + urlEncode(body(m, diag, cut));
            }
        }, shortened);
    }

    public static String mailtoUrl(final String email, int type, String message, final String diag, boolean[] shortened) {
        final String subject = "File Organizer: " + title(type, message);
        return fit(1800, message, new Build() {
            @Override public String url(String m, boolean cut) {
                return "mailto:" + email + "?subject=" + urlEncode(subject) + "&body=" + urlEncode(body(m, diag, cut));
            }
        }, shortened);
    }
}
