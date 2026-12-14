import io.github.tombytee.fileorganizer.*;

public class FeedbackTest {
    static int checks, fails;
    static void ok(boolean c, String what) { checks++; if (!c) { fails++; System.out.println("FAIL: " + what); } }

    public static void main(String[] a) {
        ok(Feedback.urlEncode("a b&c=d").equals("a%20b%26c%3Dd"), "encode ascii");
        ok(Feedback.urlEncode("\u0928\u092e\u0938\u094d\u0924\u0947").startsWith("%E0%A4%A8"), "encode hindi utf8");
        ok(Feedback.urlEncode("\uD83D\uDE00").equals("%F0%9F%98%80"), "encode emoji");
        ok(Feedback.clean("  hi\r\nthere\u0001 \n").equals("hi\nthere"), "clean control chars");

        ok(Feedback.title(0, "App crashes on start\nmore").equals("[Bug] App crashes on start"), "title first line");
        ok(Feedback.title(1, "   ").equals("[Suggestion] (no title)"), "title empty");
        String longT = Feedback.title(0, "word ".repeat(40));
        ok(longT.length() <= 80 && longT.endsWith("\u2026"), "title truncated");
        StringBuilder emoji = new StringBuilder();
        for (int i = 0; i < 80; i++) emoji.append("\uD83D\uDE00");
        String et = Feedback.title(0, emoji.toString());
        boolean pairOk = true;
        for (int i = 0; i < et.length(); i++) if (Character.isHighSurrogate(et.charAt(i)) && (i + 1 >= et.length() || !Character.isLowSurrogate(et.charAt(i + 1)))) pairOk = false;
        ok(pairOk, "title never splits an emoji");

        Feedback.Env e = new Feedback.Env();
        e.version = "2.2.0"; e.android = "14 (API 34)"; e.device = "Pixel 7"; e.moved = 5; e.skipped = 1; e.failed = 2;
        e.problems.add("Permission denied"); e.problems.add("Permission denied"); e.problems.add("File is in use");
        String d = Feedback.diagnostics(e);
        ok(d.contains("App version: 2.2.0") && d.contains("5 moved, 1 skipped, 2 failed"), "diag basics");
        ok(d.contains("Permission denied (x2)"), "diag groups problems");
        ok(!d.contains("/storage"), "diag has no paths");
        e.moved = -1;
        ok(Feedback.diagnostics(e).contains("none in this session"), "diag no run");

        boolean[] cut = new boolean[1];
        String url = Feedback.issueUrl("Tombytee/FileOrganizer", 0, "Short bug", d, cut);
        ok(url.startsWith("https://github.com/Tombytee/FileOrganizer/issues/new?template=in-app-report.md&title="), "issue url");
        ok(!cut[0] && url.length() < 6000, "short fits");
        String big = "\u0928\u092e\u0938\u094d\u0924\u0947 \uD83D\uDE00 ".repeat(3000);
        String url2 = Feedback.issueUrl("Tombytee/FileOrganizer", 0, big, d, cut);
        ok(cut[0] && url2.length() <= 6000, "long is shortened to fit: " + url2.length());
        ok(url2.contains("shortened"), "shortened note");
        ok(!url2.matches(".*%[0-9A-F]?$"), "no cut percent escape");
        String mail = Feedback.mailtoUrl("a@b.com", 3, big, d, cut);
        ok(mail.startsWith("mailto:a@b.com?subject=") && mail.length() <= 1800, "mailto fits: " + mail.length());
        String full = Feedback.fullReport(0, "Hello", d);
        ok(full.startsWith("[Bug] Hello") && full.contains("Technical details"), "full report");
        ok(Feedback.issuesListUrl("x/y").equals("https://github.com/x/y/issues"), "issues list");

        ok(Updater.isNewer("2.2.0", "2.1.1"), "newer minor");
        ok(Updater.isNewer("2.10.0", "2.9.1"), "numeric not text compare");
        ok(!Updater.isNewer("2.2.0", "2.2.0"), "same not newer");
        ok(!Updater.isNewer("2.1.9", "2.2.0"), "older");
        ok(Updater.isNewer("v3.0", "2.9.9"), "v prefix and short");
        ok(!Updater.isNewer("garbage", "2.0.0"), "garbage");

        System.out.println(checks + " checks, " + fails + " failures");
        System.exit(fails == 0 ? 0 : 1);
    }
}
