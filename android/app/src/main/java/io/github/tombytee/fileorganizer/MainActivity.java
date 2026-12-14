package io.github.tombytee.fileorganizer;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.BroadcastReceiver;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.pm.PackageInstaller;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.text.Editable;
import android.text.InputType;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.BaseAdapter;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.PopupMenu;
import android.widget.ProgressBar;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.text.DateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicBoolean;

/** The whole UI, built in code in Material Design 2 style (no AndroidX needed). */
public class MainActivity extends Activity {

    // ------------------------------------------------------------ state
    private static final int PAGE_ORGANIZE = 0, PAGE_RULES = 1, PAGE_HISTORY = 2, PAGE_SETTINGS = 3, PAGE_REVIEW = 4;
    private static final String[] PAGE_TITLES = { "Organize", "Custom rules", "History", "Settings", "Review" };
    private static final int[] CAT_COLORS = { 0xFF43A047, 0xFFE53935, 0xFF8E24AA, 0xFF1E88E5, 0xFFFB8C00, 0xFF6D4C41,
            0xFF00ACC1, 0xFF546E7A, 0xFF3949AB, 0xFFD81B60, 0xFF757575, 0xFF00897B };

    private SharedPreferences prefs;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private boolean dark;
    private int bg, surface, text, text2, primary, onPrimary, appBar, appBarText, divider, danger, ok;

    private FrameLayout content;
    private LinearLayout nav, appBarView;
    private TextView titleView;
    private IconView backIcon;
    private int page = PAGE_ORGANIZE;

    private File folder;
    private String blocked = "";
    private Engine.Scan scan;
    private boolean scanning;
    private int scanGen;
    private Engine.Result lastRun;
    private Updater.Info update;
    private String updateError = "";

    // review state
    private List<Engine.Item> reviewItems = new ArrayList<>();
    private boolean[] picked = new boolean[0];
    private int filterCat = -1;
    private ReviewAdapter reviewAdapter;
    private TextView moveButton;

    private boolean hadAccess;
    private final Handler debounce = new Handler(Looper.getMainLooper());
    private BroadcastReceiver installReceiver;
    private volatile int installSession = -1;

    // ------------------------------------------------------------ life cycle
    @Override protected void onCreate(Bundle b) {
        prefs = getSharedPreferences("fo", MODE_PRIVATE);
        pickTheme();
        setTheme(dark ? R.style.AppDark : R.style.AppLight);
        super.onCreate(b);
        String saved = prefs.getString("folder", "");
        if (!saved.isEmpty()) folder = new File(saved);
        else {
            File dl = Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS);
            if (dl.isDirectory()) folder = dl;
        }
        hadAccess = hasAccess();
        registerInstallReceiver();
        build();
        show(PAGE_ORGANIZE);
        rescan();
        if (prefs.getBoolean("autoUpdate", true)) checkForUpdate(false);
    }

    @Override protected void onResume() {
        super.onResume();
        boolean now = hasAccess();
        if (now != hadAccess) { hadAccess = now; rescan(); show(page); }
    }

    @Override protected void onDestroy() {
        super.onDestroy();
        if (installReceiver != null) try { unregisterReceiver(installReceiver); } catch (Exception ignored) {}
    }

    @Override public void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);
        boolean was = dark;
        pickTheme();
        if (was != dark) { build(); show(page); }
    }

    @Override public void onBackPressed() {
        if (page != PAGE_ORGANIZE) show(PAGE_ORGANIZE); else super.onBackPressed();
    }

    @Override public void onRequestPermissionsResult(int code, String[] perms, int[] results) {
        boolean now = hasAccess();
        if (now != hadAccess) { hadAccess = now; rescan(); show(page); }
    }

    // ------------------------------------------------------------ theme and view helpers
    private void pickTheme() {
        String mode = prefs.getString("themeMode", "system");
        if (mode.equals("dark")) dark = true;
        else if (mode.equals("light")) dark = false;
        else dark = (getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES;
        if (dark) {
            bg = 0xFF121212; surface = 0xFF1E1E1E; text = 0xFFEEEEEE; text2 = 0xFFA8A8A8; primary = 0xFF90CAF9; onPrimary = 0xFF0B2545;
            appBar = 0xFF1F1F1F; appBarText = 0xFFEEEEEE; divider = 0x33FFFFFF; danger = 0xFFEF9A9A; ok = 0xFFA5D6A7;
        } else {
            bg = 0xFFFAFAFA; surface = 0xFFFFFFFF; text = 0xFF212121; text2 = 0xFF666666; primary = 0xFF1976D2; onPrimary = 0xFFFFFFFF;
            appBar = 0xFF1976D2; appBarText = 0xFFFFFFFF; divider = 0x1F000000; danger = 0xFFD32F2F; ok = 0xFF2E7D32;
        }
    }

    private int dp(float v) { return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics())); }

    private TextView tv(String s, float sp, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        if (bold) t.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        return t;
    }

    private GradientDrawable round(int color, float radiusDp) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(color);
        g.setCornerRadius(dp(radiusDp));
        return g;
    }

    private RippleDrawable ripple(int color, float radiusDp) {
        int rc = dark ? 0x33FFFFFF : 0x22000000;
        return new RippleDrawable(ColorStateList.valueOf(rc), round(color, radiusDp), round(Color.WHITE, radiusDp));
    }

    private LinearLayout.LayoutParams lp(int w, int h) { return new LinearLayout.LayoutParams(w, h); }
    private LinearLayout.LayoutParams lpm(int w, int h, int l, int t, int r, int b) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(w, h);
        p.setMargins(dp(l), dp(t), dp(r), dp(b));
        return p;
    }

    private LinearLayout card() {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        c.setBackground(round(surface, 4));
        c.setElevation(dp(2));
        c.setPadding(dp(16), dp(16), dp(16), dp(16));
        c.setLayoutParams(lpm(-1, -2, 12, 8, 12, 4));
        return c;
    }

    /** contained = filled button, otherwise a flat text button. */
    private TextView button(String label, boolean contained, View.OnClickListener l) {
        TextView t = tv(label.toUpperCase(Locale.ROOT), 14, contained ? onPrimary : primary, true);
        t.setGravity(Gravity.CENTER);
        t.setLetterSpacing(0.06f);
        t.setMinHeight(dp(36));
        t.setPadding(dp(16), dp(8), dp(16), dp(8));
        t.setBackground(contained ? ripple(primary, 4) : ripple(0x00000000, 4));
        if (contained) t.setElevation(dp(2));
        t.setClickable(true);
        t.setOnClickListener(l);
        return t;
    }

    private TextView chip(String label, boolean selected, View.OnClickListener l) {
        TextView t = tv(label, 14, selected ? onPrimary : text, false);
        t.setGravity(Gravity.CENTER);
        t.setPadding(dp(14), dp(6), dp(14), dp(6));
        t.setBackground(ripple(selected ? primary : (dark ? 0xFF333333 : 0xFFE0E0E0), 16));
        t.setClickable(true);
        t.setOnClickListener(l);
        return t;
    }

    private void tint(CompoundButton c) {
        ColorStateList on = new ColorStateList(new int[][] { { android.R.attr.state_checked }, {} }, new int[] { primary, text2 });
        c.setButtonTintList(on);
        c.setTextColor(text);
    }

    private Switch toggle(String label, boolean value, CompoundButton.OnCheckedChangeListener l) {
        Switch s = new Switch(this);
        s.setText(label);
        s.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        s.setTextColor(text);
        s.setChecked(value);
        s.setMinHeight(dp(48));
        s.setThumbTintList(new ColorStateList(new int[][] { { android.R.attr.state_checked }, {} }, new int[] { primary, dark ? 0xFFBDBDBD : 0xFFFAFAFA }));
        s.setTrackTintList(new ColorStateList(new int[][] { { android.R.attr.state_checked }, {} }, new int[] { (primary & 0x00FFFFFF) | 0x80000000, dark ? 0x66FFFFFF : 0x61000000 }));
        s.setOnCheckedChangeListener(l);
        return s;
    }

    private View space(int h) { View v = new View(this); v.setLayoutParams(lp(1, dp(h))); return v; }

    private View hline() {
        View v = new View(this);
        v.setBackgroundColor(divider);
        v.setLayoutParams(lp(-1, 1));
        return v;
    }

    private AlertDialog.Builder dialog() {
        return new AlertDialog.Builder(this, dark ? android.R.style.Theme_Material_Dialog_Alert : android.R.style.Theme_Material_Light_Dialog_Alert);
    }

    private AlertDialog showDialog(AlertDialog.Builder b) {
        AlertDialog d = b.create();
        d.show();
        int[] ids = { AlertDialog.BUTTON_POSITIVE, AlertDialog.BUTTON_NEGATIVE, AlertDialog.BUTTON_NEUTRAL };
        for (int id : ids) if (d.getButton(id) != null) d.getButton(id).setTextColor(primary);
        return d;
    }

    private boolean alive() { return !isFinishing() && !isDestroyed(); }

    private void toast(String s) { Toast.makeText(this, s, Toast.LENGTH_LONG).show(); }

    // ------------------------------------------------------------ chrome: app bar, nav, content
    private void build() {
        getWindow().setStatusBarColor(dark ? 0xFF1F1F1F : 0xFF1565C0);
        getWindow().setNavigationBarColor(surface);
        FrameLayout rootFrame = new FrameLayout(this);
        rootFrame.setBackgroundColor(bg);
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);

        appBarView = new LinearLayout(this);
        appBarView.setOrientation(LinearLayout.HORIZONTAL);
        appBarView.setGravity(Gravity.CENTER_VERTICAL);
        appBarView.setBackgroundColor(appBar);
        appBarView.setElevation(dp(4));
        backIcon = new IconView(this, 27, appBarText);
        backIcon.setPadding(dp(16), dp(16), dp(16), dp(16));
        backIcon.setBackground(ripple(0x00000000, 24));
        backIcon.setOnClickListener(new View.OnClickListener() { @Override public void onClick(View v) { show(PAGE_ORGANIZE); } });
        appBarView.addView(backIcon, lp(dp(56), dp(56)));
        titleView = tv("", 20, appBarText, true);
        titleView.setSingleLine(true);
        titleView.setEllipsize(TextUtils.TruncateAt.END);
        appBarView.addView(titleView, new LinearLayout.LayoutParams(0, -2, 1f));
        final IconView more = new IconView(this, 30, appBarText);
        more.setPadding(dp(16), dp(16), dp(16), dp(16));
        more.setBackground(ripple(0x00000000, 24));
        more.setOnClickListener(new View.OnClickListener() { @Override public void onClick(View v) { openMenu(more); } });
        appBarView.addView(more, lp(dp(56), dp(56)));
        column.addView(appBarView, lp(-1, dp(56)));

        content = new FrameLayout(this);
        column.addView(content, new LinearLayout.LayoutParams(-1, 0, 1f));

        nav = new LinearLayout(this);
        nav.setOrientation(LinearLayout.HORIZONTAL);
        nav.setBackgroundColor(surface);
        nav.setElevation(dp(8));
        int[] icons = { 4, 11, 22, 23 };
        for (int i = 0; i < 4; i++) {
            final int target = i;
            LinearLayout item = new LinearLayout(this);
            item.setOrientation(LinearLayout.VERTICAL);
            item.setGravity(Gravity.CENTER);
            item.setBackground(ripple(0x00000000, 0));
            item.setTag("nav" + i);
            IconView ic = new IconView(this, icons[i], text2);
            ic.setTag("navicon" + i);
            item.addView(ic, lp(dp(24), dp(24)));
            TextView l = tv(PAGE_TITLES[i].equals("Custom rules") ? "Rules" : PAGE_TITLES[i], 12, text2, false);
            l.setTag("navlabel" + i);
            l.setPadding(0, dp(2), 0, 0);
            item.addView(l);
            item.setOnClickListener(new View.OnClickListener() { @Override public void onClick(View v) { show(target); } });
            nav.addView(item, new LinearLayout.LayoutParams(0, -1, 1f));
        }
        column.addView(nav, lp(-1, dp(56)));
        rootFrame.addView(column, new FrameLayout.LayoutParams(-1, -1));
        setContentView(rootFrame);
    }

    private void openMenu(View anchor) {
        PopupMenu m = new PopupMenu(this, anchor);
        m.getMenu().add(0, 1, 0, "Send feedback");
        m.getMenu().add(0, 2, 1, "Check for updates");
        m.setOnMenuItemClickListener(new PopupMenu.OnMenuItemClickListener() {
            @Override public boolean onMenuItemClick(android.view.MenuItem it) {
                if (it.getItemId() == 1) showFeedback(false); else checkForUpdate(true);
                return true;
            }
        });
        m.show();
    }

    private void show(int p) {
        page = p;
        titleView.setText(PAGE_TITLES[p]);
        backIcon.setVisibility(p == PAGE_REVIEW ? View.VISIBLE : View.GONE);
        titleView.setPadding(p == PAGE_REVIEW ? 0 : dp(16), 0, 0, 0);
        nav.setVisibility(p == PAGE_REVIEW ? View.GONE : View.VISIBLE);
        for (int i = 0; i < 4; i++) {
            int c = i == p ? primary : text2;
            View icon = nav.findViewWithTag("navicon" + i), label = nav.findViewWithTag("navlabel" + i);
            if (icon instanceof IconView) ((IconView) icon).setColor(c);
            if (label instanceof TextView) ((TextView) label).setTextColor(c);
        }
        content.removeAllViews();
        View v;
        switch (p) {
            case PAGE_RULES: v = buildRules(); break;
            case PAGE_HISTORY: v = buildHistory(); break;
            case PAGE_SETTINGS: v = buildSettings(); break;
            case PAGE_REVIEW: v = buildReview(); break;
            default: v = buildOrganize();
        }
        content.addView(v, new FrameLayout.LayoutParams(-1, -1));
        v.setAlpha(0f);
        v.animate().alpha(1f).setDuration(140).start();
    }

    private ScrollView scroller(LinearLayout inner) {
        ScrollView s = new ScrollView(this);
        s.setFillViewport(false);
        inner.setOrientation(LinearLayout.VERTICAL);
        s.addView(inner, new ScrollView.LayoutParams(-1, -2));
        return s;
    }

    // ------------------------------------------------------------ storage access
    private boolean hasAccess() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        return checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == android.content.pm.PackageManager.PERMISSION_GRANTED;
    }

    private void requestAccess() {
        if (Build.VERSION.SDK_INT >= 30) {
            try {
                startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName())));
            } catch (Exception e) {
                try { startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)); }
                catch (Exception e2) { toast("Open Settings > Apps > File Organizer > Permissions and allow file access."); }
            }
        } else {
            requestPermissions(new String[] { Manifest.permission.READ_EXTERNAL_STORAGE, Manifest.permission.WRITE_EXTERNAL_STORAGE }, 1);
        }
    }

    /** Android 8-10 do not notice renamed files by themselves, so tell the gallery about every path in a run. */
    private void mediaScan(final File journalFile) {
        if (Build.VERSION.SDK_INT >= 30) return;
        new Thread(new Runnable() {
            @Override public void run() {
                try {
                    Engine.Journal j = Engine.readJournal(journalFile.exists() ? journalFile : new File(journalFile.getPath() + ".undone"));
                    if (j == null) return;
                    List<String> paths = new ArrayList<>();
                    for (Engine.Move m : j.moves) { paths.add(new File(j.folder, m.original).getPath()); paths.add(new File(j.folder, m.moved).getPath()); }
                    android.media.MediaScannerConnection.scanFile(getApplicationContext(), paths.toArray(new String[0]), null, null);
                } catch (Exception ignored) {}
            }
        }).start();
    }

    private File historyDir() { return new File(getFilesDir(), "history"); }

    // ------------------------------------------------------------ scanning
    private Engine.Options options() {
        Engine.Options o = new Engine.Options();
        o.byMonth = prefs.getBoolean("byMonth", false);
        o.rules = Engine.parseRules(prefs.getString("rules", "")).rules;
        return o;
    }

    private void setFolder(File f) {
        folder = f;
        prefs.edit().putString("folder", f.getAbsolutePath()).apply();
        rescan();
        show(PAGE_ORGANIZE);
    }

    private void rescan() {
        final int gen = ++scanGen;
        scan = null;
        blocked = "";
        if (folder == null || !hasAccess()) { scanning = false; if (content != null && page == PAGE_ORGANIZE) show(page); return; }
        String why = Engine.protectedReason(folder);
        if (!why.isEmpty()) { blocked = why; scanning = false; if (page == PAGE_ORGANIZE) show(page); return; }
        scanning = true;
        final File f = folder;
        final Engine.Options opt = options();
        if (page == PAGE_ORGANIZE) show(page);
        new Thread(new Runnable() {
            @Override public void run() {
                final Engine.Scan s = Engine.scan(f, opt);
                runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (gen != scanGen || !alive()) return;
                        scan = s;
                        scanning = false;
                        if (page == PAGE_ORGANIZE) show(page);
                    }
                });
            }
        }).start();
    }

    private int movableCount() {
        int n = 0;
        if (scan != null) for (Engine.Item it : scan.items) if (it.skipReason.isEmpty()) n++;
        return n;
    }

    // ------------------------------------------------------------ Organize page
    private View buildOrganize() {
        FrameLayout frame = new FrameLayout(this);
        LinearLayout col = new LinearLayout(this);
        col.setPadding(0, dp(4), 0, dp(96));

        if (!hasAccess()) {
            LinearLayout c = card();
            c.addView(tv("Allow file access", 16, text, true));
            TextView d = tv("File Organizer needs permission to see and move files in your phone storage. Files are only moved into folders inside the folder you pick. Nothing is ever deleted.", 14, text2, false);
            d.setPadding(0, dp(6), 0, dp(8));
            c.addView(d);
            c.addView(button("Grant access", true, new View.OnClickListener() { @Override public void onClick(View v) { requestAccess(); } }));
            col.addView(c);
        }

        if (update != null && update.newer) {
            LinearLayout c = card();
            c.addView(tv("Update " + update.version + " is available", 16, text, true));
            c.addView(button("Download and install", true, new View.OnClickListener() { @Override public void onClick(View v) { startUpdate(); } }), lpm(-2, -2, 0, 8, 0, 0));
            col.addView(c);
        }

        LinearLayout fc = card();
        fc.addView(tv("Selected folder", 12, text2, false));
        TextView path = tv(folder == null ? "No folder selected" : displayPath(folder), 16, text, true);
        path.setPadding(0, dp(4), 0, dp(10));
        fc.addView(path);
        fc.addView(button("Select folder", true, new View.OnClickListener() { @Override public void onClick(View v) { pickFolder(); } }));
        col.addView(fc);

        HorizontalScrollView hs = new HorizontalScrollView(this);
        hs.setHorizontalScrollBarEnabled(false);
        LinearLayout chips = new LinearLayout(this);
        chips.setPadding(dp(12), dp(8), dp(12), dp(4));
        for (final File q : quickFolders()) {
            boolean sel = folder != null && q.equals(folder);
            chips.addView(chip(quickName(q), sel, new View.OnClickListener() { @Override public void onClick(View v) { setFolder(q); } }), lpm(-2, -2, 0, 0, 8, 0));
        }
        hs.addView(chips);
        col.addView(hs, lp(-1, -2));

        LinearLayout mc = card();
        mc.addView(toggle("Sort into month folders", prefs.getBoolean("byMonth", false), new CompoundButton.OnCheckedChangeListener() {
            @Override public void onCheckedChanged(CompoundButton b, boolean on) { prefs.edit().putBoolean("byMonth", on).apply(); rescan(); }
        }));
        TextView hint = tv("Example: Images/2026-12, using each file's last-modified date.", 12, text2, false);
        mc.addView(hint);
        col.addView(mc);

        LinearLayout sc = card();
        if (folder == null) {
            sc.addView(tv("Choose a folder to get started.", 14, text2, false));
        } else if (!hasAccess()) {
            sc.addView(tv("Grant file access to see what is inside this folder.", 14, text2, false));
        } else if (!blocked.isEmpty()) {
            sc.addView(tv(blocked, 14, danger, false));
        } else if (scanning || scan == null) {
            sc.addView(tv("Looking at the files…", 14, text2, false));
        } else if (!scan.error.isEmpty()) {
            sc.addView(tv(scan.error, 14, danger, false));
        } else {
            int movable = movableCount(), left = scan.items.size() - movable;
            long bytes = 0;
            int[] per = new int[Engine.COUNT + 1];
            for (Engine.Item it : scan.items) if (it.skipReason.isEmpty()) { per[it.tile()]++; bytes += it.size; }
            sc.addView(tv(movable + (movable == 1 ? " file" : " files") + " ready to organize", 16, text, true));
            sc.addView(tv(Engine.humanSize(bytes) + (left > 0 ? " · " + left + " will stay where they are" : "") + (scan.folders > 0 ? " · " + scan.folders + " folders untouched" : ""), 12, text2, false));
            if (!scan.warning.isEmpty()) {
                TextView w = tv(scan.warning, 13, danger, false);
                w.setPadding(0, dp(8), 0, 0);
                sc.addView(w);
            }
            for (int c = 0; c <= Engine.COUNT; c++) {
                if (per[c] == 0) continue;
                LinearLayout row = new LinearLayout(this);
                row.setGravity(Gravity.CENTER_VERTICAL);
                row.setPadding(0, dp(8), 0, 0);
                row.addView(new IconView(this, c == Engine.CUSTOM ? 11 : c, CAT_COLORS[c]), lp(dp(24), dp(24)));
                TextView n = tv(c == Engine.CUSTOM ? "Custom rules" : Engine.NAMES[c], 14, text, false);
                n.setPadding(dp(12), 0, 0, 0);
                row.addView(n, new LinearLayout.LayoutParams(0, -2, 1f));
                row.addView(tv(String.valueOf(per[c]), 14, text2, true));
                sc.addView(row);
            }
        }
        col.addView(sc);

        final Engine.Run last = latestRun();
        if (last != null) {
            col.addView(button("Undo last run", false, new View.OnClickListener() { @Override public void onClick(View v) { confirmUndo(last); } }), lpm(-2, -2, 12, 4, 0, 0));
        }

        frame.addView(scroller(col), new FrameLayout.LayoutParams(-1, -1));

        boolean can = movableCount() > 0 && blocked.isEmpty() && hasAccess();
        LinearLayout fab = new LinearLayout(this);
        fab.setGravity(Gravity.CENTER_VERTICAL);
        fab.setPadding(dp(20), 0, dp(24), 0);
        fab.setBackground(round(can ? primary : (dark ? 0xFF424242 : 0xFFBDBDBD), 28));
        fab.setElevation(dp(6));
        fab.addView(new IconView(this, 31, can ? onPrimary : text2), lp(dp(24), dp(24)));
        TextView fl = tv("ORGANIZE NOW", 14, can ? onPrimary : text2, true);
        fl.setLetterSpacing(0.06f);
        fl.setPadding(dp(8), 0, 0, 0);
        fab.addView(fl);
        fab.setClickable(true);
        fab.setEnabled(can);
        fab.setOnClickListener(new View.OnClickListener() { @Override public void onClick(View v) { openReview(); } });
        FrameLayout.LayoutParams fp = new FrameLayout.LayoutParams(-2, dp(56), Gravity.BOTTOM | Gravity.END);
        fp.setMargins(0, 0, dp(16), dp(16));
        frame.addView(fab, fp);
        return frame;
    }

    /** The newest run if it can still be undone. Looks at one record only, so the page stays quick. */
    private Engine.Run latestRun() {
        String[] names = historyDir().list();
        if (names == null) return null;
        List<String> sorted = new ArrayList<>();
        for (String n : names) if (n.endsWith(".journal") || n.endsWith(".journal.undone")) sorted.add(n);
        Collections.sort(sorted, Collections.reverseOrder());
        for (String n : sorted) {
            Engine.Run r = new Engine.Run();
            r.path = new File(historyDir(), n);
            Engine.Journal j = Engine.readJournal(r.path);
            if (j == null || j.moves.isEmpty()) continue;   // a run where nothing moved cannot be undone
            if (n.endsWith(".undone")) return null;
            r.folder = j.folder;
            r.count = j.moves.size();
            return r;
        }
        return null;
    }

    private String displayPath(File f) {
        String p = f.getAbsolutePath();
        String root = Environment.getExternalStorageDirectory().getAbsolutePath();
        if (p.equals(root)) return "Internal storage";
        if (p.startsWith(root + "/")) return "Internal storage/" + p.substring(root.length() + 1);
        return p;
    }

    private List<File> quickFolders() {
        List<File> out = new ArrayList<>();
        String[] dirs = { Environment.DIRECTORY_DOWNLOADS, Environment.DIRECTORY_DCIM, Environment.DIRECTORY_PICTURES,
                Environment.DIRECTORY_DOCUMENTS, Environment.DIRECTORY_MOVIES, Environment.DIRECTORY_MUSIC };
        for (String d : dirs) { File f = Environment.getExternalStoragePublicDirectory(d); if (f.isDirectory()) out.add(f); }
        File wa = new File(Environment.getExternalStorageDirectory(), "Android/media/com.whatsapp/WhatsApp/Media");
        if (wa.isDirectory()) out.add(wa);
        File[] vols = Build.VERSION.SDK_INT >= 30 ? new File("/storage").listFiles() : null;   // Android 8-10 do not allow raw writes to SD cards
        if (vols != null) for (File v : vols) {
            String n = v.getName();
            if (n.equals("emulated") || n.equals("self") || !v.isDirectory() || !v.canRead()) continue;
            out.add(v);
        }
        return out;
    }

    private String quickName(File f) {
        String root = Environment.getExternalStorageDirectory().getAbsolutePath();
        if (f.getAbsolutePath().startsWith(root + "/Android/media/")) return "WhatsApp";
        if (f.getParent() != null && f.getParent().equals("/storage")) return "SD card";
        String n = f.getName();
        return n.equals("Download") ? "Downloads" : n;
    }

    // ------------------------------------------------------------ folder picker
    private void pickFolder() {
        if (!hasAccess()) { requestAccess(); return; }
        File start = folder != null && folder.isDirectory() ? folder : Environment.getExternalStorageDirectory();
        final File[] current = { start };
        final ListView list = new ListView(this);
        final List<File> shown = new ArrayList<>();
        final TextView head = tv("", 12, text2, false);
        head.setPadding(dp(24), dp(4), dp(24), dp(8));
        final BaseAdapter adapter = new BaseAdapter() {
            @Override public int getCount() { return shown.size(); }
            @Override public Object getItem(int i) { return shown.get(i); }
            @Override public long getItemId(int i) { return i; }
            @Override public View getView(int i, View old, ViewGroup parent) {
                LinearLayout row = new LinearLayout(MainActivity.this);
                row.setGravity(Gravity.CENTER_VERTICAL);
                row.setPadding(dp(24), dp(12), dp(24), dp(12));
                File f = shown.get(i);
                boolean up = f == null;
                row.addView(new IconView(MainActivity.this, up ? 27 : 29, up ? text2 : primary), lp(dp(24), dp(24)));
                TextView n = tv(up ? "Up" : f.getName(), 16, text, false);
                n.setPadding(dp(16), 0, 0, 0);
                n.setSingleLine(true);
                n.setEllipsize(TextUtils.TruncateAt.END);
                row.addView(n);
                return row;
            }
        };
        final Runnable[] load = new Runnable[1];
        load[0] = new Runnable() {
            @Override public void run() {
                shown.clear();
                File dir = current[0];
                String rootPath = Environment.getExternalStorageDirectory().getAbsolutePath();
                boolean atTop = dir.getAbsolutePath().equals(rootPath) || (dir.getParent() != null && dir.getParent().equals("/storage"));
                if (!atTop) shown.add(null);
                File[] kids = dir.listFiles();
                List<File> dirs = new ArrayList<>();
                if (kids != null) for (File k : kids) if (k.isDirectory() && !k.getName().startsWith(".")) dirs.add(k);
                Collections.sort(dirs, new java.util.Comparator<File>() { @Override public int compare(File a, File b) { return a.getName().compareToIgnoreCase(b.getName()); } });
                shown.addAll(dirs);
                head.setText(displayPath(dir));
                adapter.notifyDataSetChanged();
            }
        };
        list.setAdapter(adapter);
        list.setOnItemClickListener(new android.widget.AdapterView.OnItemClickListener() {
            @Override public void onItemClick(android.widget.AdapterView<?> p, View v, int i, long id) {
                File f = shown.get(i);
                current[0] = f == null ? current[0].getParentFile() : f;
                load[0].run();
            }
        });
        load[0].run();
        LinearLayout wrap = new LinearLayout(this);
        wrap.setOrientation(LinearLayout.VERTICAL);
        wrap.addView(head);
        wrap.addView(list, lp(-1, dp(320)));
        showDialog(dialog().setTitle("Select folder").setView(wrap)
                .setPositiveButton("Select this folder", new android.content.DialogInterface.OnClickListener() {
                    @Override public void onClick(android.content.DialogInterface d, int w) { setFolder(current[0]); }
                })
                .setNegativeButton("Cancel", null));
    }

    // ------------------------------------------------------------ Review page
    private void openReview() {
        if (scan == null) return;
        reviewItems = new ArrayList<>();
        for (Engine.Item it : scan.items) if (it.skipReason.isEmpty()) reviewItems.add(it);
        picked = new boolean[reviewItems.size()];
        Arrays.fill(picked, true);
        filterCat = -1;
        show(PAGE_REVIEW);
    }

    private int pickedCount() { int n = 0; for (boolean b : picked) if (b) n++; return n; }

    private void updateMoveButton() {
        if (moveButton == null) return;
        int n = pickedCount();
        moveButton.setText(n == 0 ? "NOTHING SELECTED" : "MOVE " + n + (n == 1 ? " FILE" : " FILES"));
        moveButton.setEnabled(n > 0);
        moveButton.setAlpha(n > 0 ? 1f : 0.5f);
    }

    private View buildReview() {
        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);

        HorizontalScrollView hs = new HorizontalScrollView(this);
        hs.setHorizontalScrollBarEnabled(false);
        LinearLayout chips = new LinearLayout(this);
        chips.setPadding(dp(12), dp(8), dp(12), dp(8));
        chips.addView(chip("All", filterCat == -1, new View.OnClickListener() { @Override public void onClick(View v) { filterCat = -1; show(PAGE_REVIEW); } }), lpm(-2, -2, 0, 0, 8, 0));
        boolean[] present = new boolean[Engine.COUNT + 1];
        for (Engine.Item it : reviewItems) present[it.tile()] = true;
        for (int c = 0; c <= Engine.COUNT; c++) {
            if (!present[c]) continue;
            final int cc = c;
            chips.addView(chip(c == Engine.CUSTOM ? "Custom" : Engine.NAMES[c], filterCat == c, new View.OnClickListener() { @Override public void onClick(View v) { filterCat = cc; show(PAGE_REVIEW); } }), lpm(-2, -2, 0, 0, 8, 0));
        }
        hs.addView(chips);
        col.addView(hs, lp(-1, -2));

        LinearLayout tools = new LinearLayout(this);
        tools.setGravity(Gravity.CENTER_VERTICAL);
        tools.setPadding(dp(8), 0, dp(8), 0);
        tools.addView(button("Select all", false, new View.OnClickListener() { @Override public void onClick(View v) { setVisiblePicked(true); } }));
        tools.addView(button("Select none", false, new View.OnClickListener() { @Override public void onClick(View v) { setVisiblePicked(false); } }));
        col.addView(tools);
        col.addView(hline());

        ListView list = new ListView(this);
        list.setDivider(new ColorDrawable(divider));
        list.setDividerHeight(1);
        reviewAdapter = new ReviewAdapter();
        list.setAdapter(reviewAdapter);
        col.addView(list, new LinearLayout.LayoutParams(-1, 0, 1f));

        LinearLayout bar = new LinearLayout(this);
        bar.setGravity(Gravity.CENTER);
        bar.setBackgroundColor(surface);
        bar.setElevation(dp(8));
        bar.setPadding(dp(12), dp(10), dp(12), dp(10));
        moveButton = button("Move", true, new View.OnClickListener() { @Override public void onClick(View v) { runOrganize(); } });
        bar.addView(moveButton, lp(-1, dp(44)));
        col.addView(bar, lp(-1, -2));
        updateMoveButton();
        return col;
    }

    private List<Integer> visible() {
        List<Integer> out = new ArrayList<>();
        for (int i = 0; i < reviewItems.size(); i++) if (filterCat == -1 || reviewItems.get(i).tile() == filterCat) out.add(i);
        return out;
    }

    private void setVisiblePicked(boolean v) {
        for (int i : visible()) picked[i] = v;
        if (reviewAdapter != null) reviewAdapter.notifyDataSetChanged();
        updateMoveButton();
    }

    private class ReviewAdapter extends BaseAdapter {
        @Override public int getCount() { return visible().size(); }
        @Override public Object getItem(int i) { return visible().get(i); }
        @Override public long getItemId(int i) { return visible().get(i); }
        @Override public View getView(int pos, View old, ViewGroup parent) {
            final int idx = visible().get(pos);
            Engine.Item it = reviewItems.get(idx);
            LinearLayout row = new LinearLayout(MainActivity.this);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setPadding(dp(8), dp(6), dp(16), dp(6));
            row.setBackground(ripple(bg, 0));
            CheckBox cb = new CheckBox(MainActivity.this);
            tint(cb);
            cb.setChecked(picked[idx]);
            cb.setClickable(false);
            cb.setFocusable(false);
            row.addView(cb);
            row.addView(new IconView(MainActivity.this, it.tile() == Engine.CUSTOM ? 11 : it.tile(), CAT_COLORS[it.tile()]), lp(dp(24), dp(24)));
            LinearLayout t = new LinearLayout(MainActivity.this);
            t.setOrientation(LinearLayout.VERTICAL);
            t.setPadding(dp(12), 0, 0, 0);
            TextView name = tv(it.name, 15, text, false);
            name.setSingleLine(true);
            name.setEllipsize(TextUtils.TruncateAt.MIDDLE);
            t.addView(name);
            String dest = (it.folder.isEmpty() ? Engine.NAMES[it.category] : it.folder) + (it.month.isEmpty() ? "" : "/" + it.month);
            TextView d = tv("→ " + dest + " · " + Engine.humanSize(it.size), 12, text2, false);
            d.setSingleLine(true);
            d.setEllipsize(TextUtils.TruncateAt.END);
            t.addView(d);
            row.addView(t, new LinearLayout.LayoutParams(0, -2, 1f));
            row.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { picked[idx] = !picked[idx]; notifyDataSetChanged(); updateMoveButton(); }
            });
            return row;
        }
    }

    // ------------------------------------------------------------ moving and undoing
    private static class Working {
        AlertDialog dialog; TextView label; ProgressBar bar; final AtomicBoolean cancel = new AtomicBoolean(false);
    }

    private Working workingDialog(String title) {
        final Working w = new Working();
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(24), dp(8), dp(24), dp(8));
        w.label = tv("Starting…", 14, text2, false);
        w.label.setSingleLine(true);
        w.label.setEllipsize(TextUtils.TruncateAt.MIDDLE);
        box.addView(w.label);
        w.bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        w.bar.setProgressTintList(ColorStateList.valueOf(primary));
        w.bar.setProgressBackgroundTintList(ColorStateList.valueOf(divider));
        w.bar.setMax(100);
        box.addView(w.bar, lpm(-1, -2, 0, 12, 0, 0));
        AlertDialog.Builder b = dialog().setTitle(title).setView(box).setCancelable(false).setNegativeButton("Stop", null);
        w.dialog = showDialog(b);
        w.dialog.getButton(AlertDialog.BUTTON_NEGATIVE).setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { w.cancel.set(true); w.label.setText("Stopping…"); v.setEnabled(false); }
        });
        w.dialog.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        return w;
    }

    private Engine.Progress progressFor(final Working w) {
        return new Engine.Progress() {
            @Override public void update(final int done, final int total, final String name) {
                runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (w.cancel.get()) return;
                        w.bar.setProgress(total == 0 ? 0 : done * 100 / total);
                        w.label.setText(done + " of " + total + (name == null || name.isEmpty() ? "" : " · " + name));
                    }
                });
            }
        };
    }

    private void runOrganize() {
        if (scan == null || pickedCount() == 0) return;
        final Engine.Scan sub = new Engine.Scan();
        sub.folder = scan.folder;
        for (int i = 0; i < reviewItems.size(); i++) if (picked[i]) sub.items.add(reviewItems.get(i));
        final File journal = Engine.newJournal(historyDir());
        final Working w = workingDialog("Organizing");
        final Engine.Progress prog = progressFor(w);
        new Thread(new Runnable() {
            @Override public void run() {
                final Engine.Result r = Engine.organize(sub, journal, prog, w.cancel);
                mediaScan(journal);
                runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (!alive()) return;
                        w.dialog.dismiss();
                        lastRun = r;
                        rescan();
                        show(PAGE_ORGANIZE);
                        showSummary("Organizing finished", r, false);
                    }
                });
            }
        }).start();
    }

    private void confirmUndo(final Engine.Run run) {
        showDialog(dialog().setTitle("Undo this run?")
                .setMessage("Files from this run go back to where they were. Nothing is overwritten, and files you changed since then stay where they are.")
                .setPositiveButton("Undo", new android.content.DialogInterface.OnClickListener() {
                    @Override public void onClick(android.content.DialogInterface d, int which) { runUndo(run); }
                }).setNegativeButton("Cancel", null));
    }

    private void runUndo(final Engine.Run run) {
        final Working w = workingDialog("Undoing");
        final Engine.Progress prog = progressFor(w);
        new Thread(new Runnable() {
            @Override public void run() {
                final Engine.Result r = Engine.undo(run.path, prog, w.cancel);
                if (!r.cancelled && r.failed == 0) run.path.renameTo(new File(run.path.getPath() + ".undone"));
                mediaScan(run.path);
                runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (!alive()) return;
                        w.dialog.dismiss();
                        lastRun = r;
                        rescan();
                        show(page == PAGE_HISTORY ? PAGE_HISTORY : PAGE_ORGANIZE);
                        showSummary("Undo finished", r, true);
                    }
                });
            }
        }).start();
    }

    private void showSummary(String title, final Engine.Result r, boolean undo) {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(24), dp(8), dp(24), 0);
        box.addView(tv((undo ? "Restored: " : "Moved: ") + r.moved, 16, ok, true));
        box.addView(tv("Skipped: " + r.skipped, 16, text, false));
        box.addView(tv("Failed: " + r.failed, 16, r.failed > 0 ? danger : text, r.failed > 0));
        if (r.renamed > 0) box.addView(tv(r.renamed + " got a new number because the name was already taken.", 13, text2, false));
        if (r.cancelled) box.addView(tv("You stopped it before it finished.", 13, text2, false));
        if (!r.journalOk) box.addView(tv("The undo record could not be saved, so this run cannot be undone.", 13, danger, false));
        int shown = 0;
        for (Engine.Entry e : r.entries) {
            if (e.status == Engine.MOVED || shown >= 6) continue;
            TextView t = tv((e.status == Engine.FAILED ? "• " : "◦ ") + e.name + ": " + e.detail, 12, text2, false);
            t.setPadding(0, dp(4), 0, 0);
            box.addView(t);
            shown++;
        }
        ScrollView sv = new ScrollView(this);
        sv.addView(box);
        AlertDialog.Builder b = dialog().setTitle(title).setView(sv).setPositiveButton("OK", null);
        if (r.failed > 0) b.setNeutralButton("Report a problem", new android.content.DialogInterface.OnClickListener() {
            @Override public void onClick(android.content.DialogInterface d, int w) { showFeedback(true); }
        });
        showDialog(b);
    }

    // ------------------------------------------------------------ Rules page
    private View buildRules() {
        LinearLayout col = new LinearLayout(this);
        col.setPadding(0, dp(4), 0, dp(24));
        LinearLayout c = card();
        c.addView(tv("Your own rules", 16, text, true));
        TextView help = tv("One rule per line: pattern => Folder. Rules run before the normal categories, and the first match wins.\n\ninvoice => Invoices\n*.pdf => Papers\nIMG_* => Camera", 13, text2, false);
        help.setPadding(0, dp(6), 0, dp(8));
        c.addView(help);
        final EditText ed = new EditText(this);
        ed.setText(prefs.getString("rules", ""));
        ed.setHint("invoice => Invoices");
        ed.setHintTextColor(text2);
        ed.setTextColor(text);
        ed.setTypeface(Typeface.MONOSPACE);
        ed.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        ed.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        ed.setGravity(Gravity.TOP | Gravity.START);
        ed.setMinLines(6);
        ed.setBackgroundTintList(ColorStateList.valueOf(primary));
        c.addView(ed, lp(-1, -2));
        final TextView status = tv("", 13, text2, false);
        status.setPadding(0, dp(8), 0, 0);
        c.addView(status);
        updateRuleStatus(status, ed.getText().toString());
        ed.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void onTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void afterTextChanged(final Editable e) {
                updateRuleStatus(status, e.toString());
                debounce.removeCallbacksAndMessages(null);
                debounce.postDelayed(new Runnable() {
                    @Override public void run() { prefs.edit().putString("rules", e.toString()).apply(); rescan(); }
                }, 800);
            }
        });
        col.addView(c);
        return scroller(col);
    }

    private void updateRuleStatus(TextView status, String t) {
        Engine.RuleParse p = Engine.parseRules(t);
        if (!p.errors.isEmpty()) { status.setTextColor(danger); status.setText(TextUtils.join("\n", p.errors.subList(0, Math.min(3, p.errors.size())))); }
        else { status.setTextColor(text2); status.setText(p.rules.isEmpty() ? "No rules yet." : p.rules.size() + (p.rules.size() == 1 ? " rule saved." : " rules saved.")); }
    }

    // ------------------------------------------------------------ History page
    private View buildHistory() {
        LinearLayout col = new LinearLayout(this);
        col.setPadding(0, dp(4), 0, dp(24));
        List<Engine.Run> runs = Engine.listHistory(historyDir());
        if (runs.isEmpty()) {
            LinearLayout c = card();
            c.addView(tv("No runs yet. Every time you organize a folder it is listed here, so you can undo it later.", 14, text2, false));
            col.addView(c);
        }
        DateFormat df = DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT);
        for (final Engine.Run r : runs) {
            LinearLayout c = card();
            String name = new File(r.folder).getName();
            c.addView(tv(name.isEmpty() ? r.folder : name, 16, text, true));
            c.addView(tv(df.format(new Date(r.when)) + " · " + r.count + (r.count == 1 ? " file" : " files"), 12, text2, false));
            if (r.undone) {
                TextView u = tv("Undone", 13, text2, false);
                u.setPadding(0, dp(8), 0, 0);
                c.addView(u);
            } else {
                c.addView(button("Undo", false, new View.OnClickListener() { @Override public void onClick(View v) { confirmUndo(r); } }), lpm(-2, -2, -8, 4, 0, -8));
            }
            col.addView(c);
        }
        return scroller(col);
    }

    // ------------------------------------------------------------ Settings page
    private View buildSettings() {
        LinearLayout col = new LinearLayout(this);
        col.setPadding(0, dp(4), 0, dp(24));

        LinearLayout t = card();
        t.addView(tv("Theme", 16, text, true));
        RadioGroup g = new RadioGroup(this);
        String mode = prefs.getString("themeMode", "system");
        String[][] opts = { { "system", "Follow system" }, { "light", "Light" }, { "dark", "Dark" } };
        for (final String[] o : opts) {
            RadioButton rb = new RadioButton(this);
            rb.setText(o[1]);
            rb.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
            tint(rb);
            rb.setMinHeight(dp(44));
            rb.setId(View.generateViewId());
            rb.setChecked(o[0].equals(mode));
            rb.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    prefs.edit().putString("themeMode", o[0]).apply();
                    pickTheme();
                    setTheme(dark ? R.style.AppDark : R.style.AppLight);
                    build();
                    show(PAGE_SETTINGS);
                }
            });
            g.addView(rb);
        }
        t.addView(g);
        col.addView(t);

        LinearLayout s = card();
        s.addView(toggle("Sort into month folders", prefs.getBoolean("byMonth", false), new CompoundButton.OnCheckedChangeListener() {
            @Override public void onCheckedChanged(CompoundButton b, boolean on) { prefs.edit().putBoolean("byMonth", on).apply(); rescan(); }
        }));
        s.addView(toggle("Check for updates when the app starts", prefs.getBoolean("autoUpdate", true), new CompoundButton.OnCheckedChangeListener() {
            @Override public void onCheckedChanged(CompoundButton b, boolean on) { prefs.edit().putBoolean("autoUpdate", on).apply(); }
        }));
        col.addView(s);

        LinearLayout a = card();
        a.addView(tv("File access", 16, text, true));
        TextView st = tv(hasAccess() ? "Allowed" : "Not allowed yet", 14, hasAccess() ? ok : danger, false);
        st.setPadding(0, dp(4), 0, dp(4));
        a.addView(st);
        if (!hasAccess()) a.addView(button("Grant access", false, new View.OnClickListener() { @Override public void onClick(View v) { requestAccess(); } }), lpm(-2, -2, -8, 0, 0, 0));
        col.addView(a);

        LinearLayout ab = card();
        ab.addView(tv("File Organizer " + BuildConfig.VERSION_NAME, 16, text, true));
        TextView d = tv("Free and open source. Works offline. Files are never deleted or overwritten.", 13, text2, false);
        d.setPadding(0, dp(4), 0, dp(4));
        ab.addView(d);
        LinearLayout row = new LinearLayout(this);
        row.addView(button("Check for updates", false, new View.OnClickListener() { @Override public void onClick(View v) { checkForUpdate(true); } }));
        row.addView(button("Feedback", false, new View.OnClickListener() { @Override public void onClick(View v) { showFeedback(false); } }));
        ab.addView(row, lpm(-2, -2, -8, 0, 0, 0));
        ab.addView(button("GitHub", false, new View.OnClickListener() {
            @Override public void onClick(View v) { openUrl("https://github.com/" + BuildConfig.REPO); }
        }), lpm(-2, -2, -8, 0, 0, 0));
        col.addView(ab);
        return scroller(col);
    }

    private void openUrl(String url) {
        try { startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url))); }
        catch (Exception e) { toast("No app could open this link."); }
    }

    // ------------------------------------------------------------ feedback
    private void showFeedback(final boolean fromFailure) {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(24), dp(8), dp(24), 0);
        final int[] type = { fromFailure ? Feedback.BUG : prefs.getInt("fbType", Feedback.BUG) };
        final LinearLayout chips = new LinearLayout(this);
        final HorizontalScrollView hs = new HorizontalScrollView(this);
        hs.setHorizontalScrollBarEnabled(false);
        final Runnable[] draw = new Runnable[1];
        draw[0] = new Runnable() {
            @Override public void run() {
                chips.removeAllViews();
                for (int i = 0; i < Feedback.TYPES.length; i++) {
                    final int ti = i;
                    chips.addView(chip(Feedback.TYPES[i], type[0] == i, new View.OnClickListener() { @Override public void onClick(View v) { type[0] = ti; draw[0].run(); } }), lpm(-2, -2, 0, 0, 8, 0));
                }
            }
        };
        draw[0].run();
        hs.addView(chips);
        box.addView(hs);
        final EditText ed = new EditText(this);
        ed.setHint("What happened, or what would you like to see?");
        ed.setHintTextColor(text2);
        ed.setTextColor(text);
        ed.setMinLines(5);
        ed.setGravity(Gravity.TOP | Gravity.START);
        ed.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
        ed.setBackgroundTintList(ColorStateList.valueOf(primary));
        ed.setText(prefs.getString("fbDraft", ""));
        box.addView(ed, lpm(-1, -2, 0, 12, 0, 0));
        TextView note = tv("Sends your text plus the app and Android version. No file names or folders are included. It opens a GitHub issue, and a copy goes to your clipboard.", 12, text2, false);
        note.setPadding(0, dp(8), 0, dp(4));
        box.addView(note);
        ScrollView sv = new ScrollView(this);
        sv.addView(box);

        AlertDialog.Builder b = dialog().setTitle("Send feedback").setView(sv)
                .setPositiveButton("Send", null)
                .setNegativeButton("Cancel", new android.content.DialogInterface.OnClickListener() {
                    @Override public void onClick(android.content.DialogInterface d, int w) {
                        prefs.edit().putString("fbDraft", ed.getText().toString()).putInt("fbType", type[0]).apply();
                    }
                });
        final boolean mail = !BuildConfig.FEEDBACK_EMAIL.isEmpty();
        if (mail) b.setNeutralButton("Email instead", null);
        final AlertDialog d = showDialog(b);
        d.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                String msg = Feedback.clean(ed.getText().toString());
                if (msg.length() < 3) { ed.setError("Please write a few words"); return; }
                sendFeedback(type[0], msg, false);
                prefs.edit().remove("fbDraft").putInt("fbType", type[0]).apply();
                d.dismiss();
            }
        });
        if (mail) d.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                String msg = Feedback.clean(ed.getText().toString());
                if (msg.length() < 3) { ed.setError("Please write a few words"); return; }
                sendFeedback(type[0], msg, true);
                d.dismiss();
            }
        });
    }

    private Feedback.Env env() {
        Feedback.Env e = new Feedback.Env();
        e.version = BuildConfig.VERSION_NAME;
        e.android = Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + ")";
        e.device = Build.MANUFACTURER + " " + Build.MODEL;
        e.dark = dark;
        e.byMonth = prefs.getBoolean("byMonth", false);
        if (lastRun != null) {
            e.moved = lastRun.moved; e.skipped = lastRun.skipped; e.failed = lastRun.failed;
            for (Engine.Entry en : lastRun.entries) if (en.status == Engine.FAILED) e.problems.add(en.detail);
        }
        return e;
    }

    private void sendFeedback(int type, String msg, boolean email) {
        String diag = Feedback.diagnostics(env());
        try {
            ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
            cm.setPrimaryClip(ClipData.newPlainText("File Organizer report", Feedback.fullReport(type, msg, diag)));
        } catch (Exception ignored) {}
        boolean[] cut = new boolean[1];
        String url = email ? Feedback.mailtoUrl(BuildConfig.FEEDBACK_EMAIL, type, msg, diag, cut) : Feedback.issueUrl(BuildConfig.REPO, type, msg, diag, cut);
        toast("Your report is copied. If the page opens empty, paste it with a long press.");
        openUrl(url);
    }

    // ------------------------------------------------------------ updates
    private void checkForUpdate(final boolean manual) {
        if (manual) toast("Checking for updates…");
        new Thread(new Runnable() {
            @Override public void run() {
                final Updater.Info info = Updater.check(BuildConfig.REPO, BuildConfig.VERSION_NAME);
                runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (!alive()) return;
                        update = info.ok ? info : null;
                        updateError = info.ok ? "" : info.error;
                        if (page == PAGE_ORGANIZE) show(page);
                        if (!manual) return;
                        if (!info.ok) showDialog(dialog().setTitle("Could not check").setMessage(info.error + ".").setPositiveButton("OK", null));
                        else if (!info.newer) showDialog(dialog().setTitle("You're up to date").setMessage("File Organizer " + BuildConfig.VERSION_NAME + " is the newest version.").setPositiveButton("OK", null));
                        else startUpdate();
                    }
                });
            }
        }).start();
    }

    private void startUpdate() {
        if (update == null || !update.newer) return;
        if (Build.VERSION.SDK_INT >= 26 && !getPackageManager().canRequestPackageInstalls()) {
            showDialog(dialog().setTitle("Allow installing updates")
                    .setMessage("Android needs your OK before File Organizer can install its own update. Tap Open settings, switch on \"Allow from this source\", then come back and try again.")
                    .setPositiveButton("Open settings", new android.content.DialogInterface.OnClickListener() {
                        @Override public void onClick(android.content.DialogInterface d, int w) {
                            try { startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + getPackageName()))); }
                            catch (Exception e) { toast("Open Settings > Apps > File Organizer and allow installing apps."); }
                        }
                    }).setNegativeButton("Cancel", null));
            return;
        }
        final Working w = workingDialog("Downloading update " + update.version);
        w.bar.setIndeterminate(true);
        w.label.setText("Downloading and checking the file…");
        final Updater.Info info = update;
        new Thread(new Runnable() {
            @Override public void run() {
                final String[] err = new String[1];
                final File apk = Updater.download(info, new File(getCacheDir(), "update"), err, w.cancel);
                final int session = apk != null ? Updater.install(MainActivity.this, apk, err) : -1;
                installSession = session;
                final boolean started = session >= 0;
                runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (!alive()) return;
                        w.dialog.dismiss();
                        if (!started && !w.cancel.get()) showDialog(dialog().setTitle("Update failed").setMessage((err[0] == null ? "Something went wrong" : err[0]) + ".").setPositiveButton("OK", null));
                    }
                });
            }
        }).start();
    }

    private void registerInstallReceiver() {
        installReceiver = new BroadcastReceiver() {
            @Override public void onReceive(Context c, Intent i) {
                int status = i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
                if (installSession < 0 || i.getIntExtra(PackageInstaller.EXTRA_SESSION_ID, -2) != installSession) return;   // not from our own install
                if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
                    Intent confirm = i.getParcelableExtra(Intent.EXTRA_INTENT);
                    if (confirm != null) { confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK); try { startActivity(confirm); } catch (Exception e) { toast("Could not open the installer."); } }
                } else if (status != PackageInstaller.STATUS_SUCCESS) {
                    String msg = i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE);
                    toast("Update was not installed" + (msg == null ? "." : ": " + msg));
                }
            }
        };
        IntentFilter f = new IntentFilter(Updater.INSTALL_ACTION);
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(installReceiver, f, Context.RECEIVER_NOT_EXPORTED);
        else registerReceiver(installReceiver, f);
    }
}
