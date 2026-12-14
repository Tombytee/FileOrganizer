package io.github.tombytee.fileorganizer;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.view.View;

/** Simple line icons drawn in a 24 x 24 box, the same set the Windows app uses. */
public class IconView extends View {
    private final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG), fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private int kind;
    private final RectF r = new RectF();

    public IconView(Context c, int kind, int color) {
        super(c);
        this.kind = kind;
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setStrokeWidth(1.8f);
        stroke.setStrokeCap(Paint.Cap.ROUND);
        stroke.setStrokeJoin(Paint.Join.ROUND);
        fill.setStyle(Paint.Style.FILL);
        setColor(color);
    }
    public void setColor(int color) { stroke.setColor(color); fill.setColor(color); invalidate(); }
    public void setKind(int k) { kind = k; invalidate(); }

    private void line(Canvas c, float x1, float y1, float x2, float y2) { c.drawLine(x1, y1, x2, y2, stroke); }
    private void box(Canvas c, float l, float t, float w, float h, float rad) { r.set(l, t, l + w, t + h); c.drawRoundRect(r, rad, rad, stroke); }
    private void dot(Canvas c, float x, float y, float rad) { c.drawCircle(x, y, rad, fill); }
    private void ring(Canvas c, float x, float y, float rad) { c.drawCircle(x, y, rad, stroke); }
    private void page(Canvas c) { line(c, 6, 3, 14, 3); line(c, 14, 3, 19, 8); line(c, 19, 8, 19, 21); line(c, 19, 21, 6, 21); line(c, 6, 21, 6, 3); }

    @Override protected void onDraw(Canvas c) {
        float s = Math.min(getWidth(), getHeight()) / 24f;
        c.save();
        c.translate((getWidth() - 24 * s) / 2, (getHeight() - 24 * s) / 2);
        c.scale(s, s);
        switch (kind) {
            case 0: box(c, 3, 4, 18, 16, 2); dot(c, 8.75f, 9.75f, 1.75f); line(c, 5, 18, 11, 13); line(c, 11, 13, 14, 16); line(c, 14, 16, 17, 12); line(c, 17, 12, 21, 16); break;
            case 1: { box(c, 3, 5, 18, 14, 2); Path p = new Path(); p.moveTo(10, 9); p.lineTo(15.5f, 12); p.lineTo(10, 15); p.close(); c.drawPath(p, fill); break; }
            case 2: line(c, 9, 17, 9, 5); line(c, 9, 5, 19, 3); line(c, 19, 3, 19, 15); r.set(4, 15, 9.5f, 19.5f); c.drawOval(r, fill); r.set(14, 13, 19.5f, 17.5f); c.drawOval(r, fill); break;
            case 3: page(c); line(c, 9, 12, 16, 12); line(c, 9, 16, 16, 16); break;
            case 4: box(c, 3, 3, 7.5f, 7.5f, 1); box(c, 13.5f, 3, 7.5f, 7.5f, 1); box(c, 3, 13.5f, 7.5f, 7.5f, 1); box(c, 13.5f, 13.5f, 7.5f, 7.5f, 1); break;
            case 5: box(c, 3, 4, 18, 5, 1); line(c, 5, 9, 5, 20); line(c, 5, 20, 19, 20); line(c, 19, 20, 19, 9); line(c, 10, 13, 14, 13); break;
            case 6: ring(c, 12, 12, 9); r.set(8, 3, 16, 21); c.drawOval(r, stroke); line(c, 3, 12, 21, 12); break;
            case 7: line(c, 8, 7, 3, 12); line(c, 3, 12, 8, 17); line(c, 16, 7, 21, 12); line(c, 21, 12, 16, 17); line(c, 14, 5, 10, 19); break;
            case 8: line(c, 4, 20, 11, 4); line(c, 11, 4, 13, 4); line(c, 13, 4, 20, 20); line(c, 7, 14, 17, 14); break;
            case 9: line(c, 4, 20, 6, 14); line(c, 6, 14, 16, 4); line(c, 16, 4, 20, 8); line(c, 20, 8, 10, 18); line(c, 10, 18, 4, 20); line(c, 13, 7, 17, 11); break;
            case 10: page(c); dot(c, 9.6f, 14, 1.1f); dot(c, 12.6f, 14, 1.1f); dot(c, 15.6f, 14, 1.1f); break;
            case 11: case 21: line(c, 4, 7, 20, 7); line(c, 4, 12, 20, 12); line(c, 4, 17, 20, 17); dot(c, 9.5f, 7, 2.5f); dot(c, 16.5f, 12, 2.5f); dot(c, 8.5f, 17, 2.5f); break;
            case 20: box(c, 3, 5, 18, 15, 2); line(c, 3, 9, 21, 9); line(c, 8, 14, 16, 14); break;
            case 22: ring(c, 12, 12, 9); line(c, 12, 7, 12, 12); line(c, 12, 12, 16, 14.5f); break;
            case 23: ring(c, 12, 12, 4); for (int i = 0; i < 8; i++) { float a = (float) (i * Math.PI / 4); line(c, 12 + 6.5f * (float) Math.cos(a), 12 + 6.5f * (float) Math.sin(a), 12 + 9.5f * (float) Math.cos(a), 12 + 9.5f * (float) Math.sin(a)); } break;
            case 24: box(c, 3, 4, 18, 13, 2); line(c, 8, 17, 7, 21); line(c, 7, 21, 12, 17); break;
            case 25: line(c, 12, 4, 12, 15); line(c, 7, 11, 12, 16); line(c, 12, 16, 17, 11); line(c, 5, 20, 19, 20); break;
            case 26: r.set(4, 4, 20, 20); c.drawArc(r, 40, 280, false, stroke); line(c, 17.5f, 2.5f, 18.5f, 7.5f); line(c, 18.5f, 7.5f, 13.5f, 7.5f); break;
            case 27: line(c, 19, 12, 5, 12); line(c, 11, 6, 5, 12); line(c, 5, 12, 11, 18); break;
            case 28: line(c, 4, 10, 14, 10); line(c, 4, 10, 8, 6); line(c, 4, 10, 8, 14); r.set(8, 10, 19, 18); c.drawArc(r, -90, 180, false, stroke); line(c, 14, 18, 8, 18); break;
            case 29: line(c, 3, 7, 10, 7); line(c, 10, 7, 12, 9); line(c, 12, 9, 21, 9); line(c, 21, 9, 21, 19); line(c, 21, 19, 3, 19); line(c, 3, 19, 3, 7); break;
            case 30: dot(c, 12, 5, 2); dot(c, 12, 12, 2); dot(c, 12, 19, 2); break;
            case 31: line(c, 5, 12.5f, 10, 17.5f); line(c, 10, 17.5f, 19, 7); break;
            default: break;
        }
        c.restore();
    }
}
