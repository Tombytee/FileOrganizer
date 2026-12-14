package io.github.tombytee.fileorganizer;

import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.os.Build;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;
import java.util.Locale;

/** Looks for a newer GitHub release of this app, downloads its APK, checks the SHA-256 and hands it to Android's installer. */
public final class Updater {
    private Updater() {}

    public static final String INSTALL_ACTION = "io.github.tombytee.fileorganizer.INSTALL_STATUS";
    public static final String APK_NAME = "FileOrganizer.apk";

    public static final class Info {
        public boolean ok, newer;
        public String version = "", apkUrl = "", shaUrl = "", error = "", notes = "";
    }

    /** True if `latest` is a higher dotted number than `current` ("2.10.0" > "2.9.1"). */
    public static boolean isNewer(String latest, String current) {
        int[] a = parts(latest), b = parts(current);
        for (int i = 0; i < Math.max(a.length, b.length); i++) {
            int x = i < a.length ? a[i] : 0, y = i < b.length ? b[i] : 0;
            if (x != y) return x > y;
        }
        return false;
    }
    private static int[] parts(String v) {
        String s = v.trim();
        if (s.startsWith("v") || s.startsWith("V")) s = s.substring(1);
        String[] p = s.split("\\.");
        int[] out = new int[p.length];
        for (int i = 0; i < p.length; i++) {
            String digits = p[i].replaceAll("[^0-9].*$", "");
            try { out[i] = digits.isEmpty() ? 0 : Integer.parseInt(digits); } catch (NumberFormatException e) { out[i] = 0; }
        }
        return out;
    }

    static byte[] get(String url, int maxBytes) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        c.setConnectTimeout(15000);
        c.setReadTimeout(30000);
        c.setRequestProperty("User-Agent", "FileOrganizer-Android");
        if (url.startsWith("https://api.github.com/")) c.setRequestProperty("Accept", "application/vnd.github+json");
        try {
            int code = c.getResponseCode();
            if (code != 200) throw new IOException("HTTP " + code);
            try (InputStream in = c.getInputStream()) {
                ByteArrayOutputStream out = new ByteArrayOutputStream();
                byte[] buf = new byte[16384];
                int n;
                while ((n = in.read(buf)) > 0) {
                    out.write(buf, 0, n);
                    if (out.size() > maxBytes) throw new IOException("Response too large");
                }
                return out.toByteArray();
            }
        } finally { c.disconnect(); }
    }

    private static boolean insideReleases(String url, String repo) {
        return url.toLowerCase(Locale.ROOT).startsWith(("https://github.com/" + repo + "/releases/download/").toLowerCase(Locale.ROOT));
    }

    public static Info check(String repo, String current) {
        Info info = new Info();
        try {
            byte[] raw = get("https://api.github.com/repos/" + repo + "/releases/latest", 2 << 20);
            JSONObject json = new JSONObject(new String(raw, "UTF-8"));
            String tag = json.optString("tag_name", "");
            if (tag.isEmpty() || tag.length() > 40) { info.error = "No release found"; return info; }
            info.version = tag.startsWith("v") ? tag.substring(1) : tag;
            info.notes = json.optString("body", "");
            JSONArray assets = json.optJSONArray("assets");
            if (assets != null) {
                for (int i = 0; i < assets.length(); i++) {
                    JSONObject a = assets.getJSONObject(i);
                    String name = a.optString("name", ""), url = a.optString("browser_download_url", "");
                    if (!insideReleases(url, repo)) continue;
                    if (name.equals(APK_NAME)) info.apkUrl = url;
                    else if (name.equals(APK_NAME + ".sha256")) info.shaUrl = url;
                }
            }
            info.ok = true;
            info.newer = isNewer(info.version, current);
            if (info.newer && (info.apkUrl.isEmpty() || info.shaUrl.isEmpty())) {
                info.ok = false;
                info.newer = false;
                info.error = "The newest release has no Android file yet";
            }
        } catch (IOException e) {
            info.error = "Could not reach GitHub";
        } catch (Exception e) {
            info.error = "Unexpected answer from GitHub";
        }
        return info;
    }

    private static String hex(byte[] b) {
        StringBuilder s = new StringBuilder();
        for (byte x : b) s.append(String.format(Locale.ROOT, "%02x", x & 0xff));
        return s.toString();
    }

    /** Downloads the APK into dir and verifies its checksum. Returns the file, or null with error[0] set. */
    public static File download(Info info, File dir, String[] error, java.util.concurrent.atomic.AtomicBoolean cancel) {
        try {
            String shaText = new String(get(info.shaUrl, 4096), "UTF-8").trim();
            String expected = shaText.split("\\s+")[0].toLowerCase(Locale.ROOT);
            if (!expected.matches("[0-9a-f]{64}")) { error[0] = "The checksum file is not valid"; return null; }
            dir.mkdirs();
            File out = new File(dir, "FileOrganizer-" + info.version + ".apk");
            HttpURLConnection c = (HttpURLConnection) new URL(info.apkUrl).openConnection();
            c.setConnectTimeout(15000);
            c.setReadTimeout(30000);
            c.setRequestProperty("User-Agent", "FileOrganizer-Android");
            MessageDigest md = MessageDigest.getInstance("SHA-256");
            try {
                if (c.getResponseCode() != 200) { error[0] = "Download failed (HTTP " + c.getResponseCode() + ")"; return null; }
                long total = 0;
                try (InputStream in = c.getInputStream(); OutputStream os = new FileOutputStream(out)) {
                    byte[] buf = new byte[65536];
                    int n;
                    while ((n = in.read(buf)) > 0) {
                        if (cancel != null && cancel.get()) { error[0] = "Cancelled"; out.delete(); return null; }
                        md.update(buf, 0, n);
                        os.write(buf, 0, n);
                        total += n;
                        if (total > (150L << 20)) { error[0] = "The file is too large"; out.delete(); return null; }
                    }
                }
            } finally { c.disconnect(); }
            if (!hex(md.digest()).equals(expected)) { out.delete(); error[0] = "The download is damaged (checksum does not match)"; return null; }
            return out;
        } catch (IOException e) {
            error[0] = "Download failed. Check your internet connection.";
        } catch (Exception e) {
            error[0] = "Download failed";
        }
        return null;
    }

    /** Streams the APK into a PackageInstaller session. Android then asks the user to confirm. */
    public static int install(Context ctx, File apk, String[] error) {
        PackageInstaller.Session session = null;
        int id = -1;
        try {
            PackageInstaller pi = ctx.getPackageManager().getPackageInstaller();
            PackageInstaller.SessionParams params = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
            id = pi.createSession(params);
            session = pi.openSession(id);
            {
                try (OutputStream out = session.openWrite(APK_NAME, 0, apk.length()); InputStream in = new FileInputStream(apk)) {
                    byte[] buf = new byte[65536];
                    int n;
                    while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
                    session.fsync(out);
                }
                Intent intent = new Intent(INSTALL_ACTION).setPackage(ctx.getPackageName());
                int flags = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);
                PendingIntent pending = PendingIntent.getBroadcast(ctx, id, intent, flags);
                session.commit(pending.getIntentSender());
            }
            session.close();
            return id;
        } catch (Exception e) {
            try { if (session != null) { session.abandon(); session.close(); } } catch (Exception ignored) {}
            error[0] = "Android could not start the installer";
            return -1;
        }
    }
}
