package dm.spy;

import android.app.Activity;
import android.content.Context;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.util.Log;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.List;

/**
 * Konsol melayang di dalam game: tombol "SPY" yang bisa digeser, ketuk untuk
 * membuka panel perintah (perintah yang sama dengan server Spy).
 * Tidak butuh izin overlay karena view ditempel ke jendela game sendiri.
 */
final class SpyUi {
    private static final String TAG = "SPY";
    private static final int MAX_CHARS = 20000;

    private final Activity act;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final List<String> history = new ArrayList<String>();
    private int hpos;
    private TextView out;
    private LinearLayout panel;
    private ScrollView scroll;
    private EditText in;

    private SpyUi(Activity a) {
        act = a;
    }

    /** Dipanggil dari onCreate; view baru dipasang setelah onCreate selesai supaya tidak mengganggu setContentView game. */
    static void attach(final Activity a) {
        final Handler h = new Handler(Looper.getMainLooper());
        h.postDelayed(new Runnable() {
            int tries;
            public void run() {
                try {
                    new SpyUi(a).build();
                } catch (Throwable e) {
                    if (++tries < 10) h.postDelayed(this, 1000);
                    else Log.e(TAG, "UI gagal dipasang: " + e);
                }
            }
        }, 1500);
    }

    private int dp(int v) {
        return (int) (v * act.getResources().getDisplayMetrics().density + 0.5f);
    }

    private GradientDrawable round(int color, int radiusDp, boolean oval) {
        GradientDrawable g = new GradientDrawable();
        if (oval) g.setShape(GradientDrawable.OVAL);
        g.setColor(color);
        g.setCornerRadius(dp(radiusDp));
        return g;
    }

    private TextView btn(String label, View.OnClickListener l) {
        TextView b = new TextView(act);
        b.setText(label);
        b.setTextColor(Color.WHITE);
        b.setTextSize(13);
        b.setGravity(Gravity.CENTER);
        b.setPadding(dp(10), dp(6), dp(10), dp(6));
        b.setBackground(round(0xFF37474F, 6, false));
        b.setOnClickListener(l);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.leftMargin = dp(4);
        b.setLayoutParams(lp);
        return b;
    }

    private void build() {
        ViewGroup root = (ViewGroup) act.getWindow().getDecorView();
        int sw = act.getResources().getDisplayMetrics().widthPixels;
        int sh = act.getResources().getDisplayMetrics().heightPixels;

        // ---- panel
        panel = new LinearLayout(act);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackground(round(0xEE101418, 8, false));
        panel.setPadding(dp(6), dp(6), dp(6), dp(6));
        panel.setClickable(true);
        panel.setVisibility(View.GONE);

        LinearLayout head = new LinearLayout(act);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = new TextView(act);
        title.setText("Remote Spy");
        title.setTextColor(0xFF80D8FF);
        title.setTextSize(14);
        head.addView(title, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        head.addView(btn("Help", new View.OnClickListener() {
            public void onClick(View v) { runText("help"); }
        }));
        head.addView(btn("Clear", new View.OnClickListener() {
            public void onClick(View v) { out.setText(""); }
        }));
        head.addView(btn("Tutup", new View.OnClickListener() {
            public void onClick(View v) { toggle(); }
        }));
        panel.addView(head, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        scroll = new ScrollView(act);
        out = new TextView(act);
        out.setTextColor(0xFFB9F6CA);
        out.setTextSize(11);
        out.setTypeface(Typeface.MONOSPACE);
        out.setTextIsSelectable(true);
        out.setText("Remote Spy aktif. Ketik help.\n");
        scroll.addView(out, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        panel.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        LinearLayout row = new LinearLayout(act);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        in = new EditText(act);
        in.setSingleLine(true);
        in.setTextColor(Color.WHITE);
        in.setHintTextColor(0xFF90A4AE);
        in.setHint("perintah, mis. classes baileyz");
        in.setTypeface(Typeface.MONOSPACE);
        in.setTextSize(13);
        in.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
                | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD);
        in.setImeOptions(EditorInfo.IME_ACTION_SEND | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        in.setOnEditorActionListener(new TextView.OnEditorActionListener() {
            public boolean onEditorAction(TextView v, int actionId, android.view.KeyEvent e) {
                runInput();
                return true;
            }
        });
        row.addView(in, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        row.addView(btn("\u2191", new View.OnClickListener() {
            public void onClick(View v) { recall(-1); }
        }));
        row.addView(btn("\u2193", new View.OnClickListener() {
            public void onClick(View v) { recall(1); }
        }));
        row.addView(btn("Run", new View.OnClickListener() {
            public void onClick(View v) { runInput(); }
        }));
        panel.addView(row, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        FrameLayout.LayoutParams plp = new FrameLayout.LayoutParams(
                (int) (sw * 0.94f), (int) (sh * 0.45f), Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        plp.topMargin = dp(4);

        // ---- tombol melayang (bisa digeser)
        final TextView fab = new TextView(act);
        fab.setText("SPY");
        fab.setTextColor(Color.WHITE);
        fab.setTextSize(11);
        fab.setGravity(Gravity.CENTER);
        fab.setBackground(round(0xCC1565C0, 24, true));
        FrameLayout.LayoutParams flp = new FrameLayout.LayoutParams(dp(48), dp(48), Gravity.TOP | Gravity.START);
        flp.leftMargin = Math.max(0, sw - dp(60));
        flp.topMargin = sh / 2;
        final int[] st = new int[4];
        final boolean[] drag = new boolean[1];
        fab.setOnTouchListener(new View.OnTouchListener() {
            public boolean onTouch(View v, MotionEvent e) {
                FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) v.getLayoutParams();
                int a = e.getAction();
                if (a == MotionEvent.ACTION_DOWN) {
                    st[0] = (int) e.getRawX();
                    st[1] = (int) e.getRawY();
                    st[2] = lp.leftMargin;
                    st[3] = lp.topMargin;
                    drag[0] = false;
                    return true;
                }
                if (a == MotionEvent.ACTION_MOVE) {
                    int dx = (int) e.getRawX() - st[0];
                    int dy = (int) e.getRawY() - st[1];
                    if (Math.abs(dx) > dp(8) || Math.abs(dy) > dp(8)) drag[0] = true;
                    if (drag[0]) {
                        lp.leftMargin = Math.max(0, st[2] + dx);
                        lp.topMargin = Math.max(0, st[3] + dy);
                        v.setLayoutParams(lp);
                    }
                    return true;
                }
                if (a == MotionEvent.ACTION_UP) {
                    if (!drag[0]) toggle();
                    return true;
                }
                return false;
            }
        });

        root.addView(panel, plp);
        root.addView(fab, flp);   // paling akhir = paling atas
        Log.i(TAG, "UI melayang terpasang");
    }

    private void toggle() {
        InputMethodManager imm = (InputMethodManager) act.getSystemService(Context.INPUT_METHOD_SERVICE);
        if (panel.getVisibility() == View.VISIBLE) {
            panel.setVisibility(View.GONE);
            if (imm != null) imm.hideSoftInputFromWindow(in.getWindowToken(), 0);
        } else {
            panel.setVisibility(View.VISIBLE);
            in.requestFocus();
            final InputMethodManager m = imm;
            ui.postDelayed(new Runnable() {
                public void run() { if (m != null) m.showSoftInput(in, 0); }
            }, 200);
        }
    }

    private void recall(int delta) {
        if (history.isEmpty()) return;
        hpos = Math.max(0, Math.min(history.size(), hpos + delta));
        in.setText(hpos == history.size() ? "" : history.get(hpos));
        in.setSelection(in.getText().length());
    }

    private void runInput() {
        String cmd = in.getText().toString().trim();
        if (cmd.length() == 0) return;
        history.add(cmd);
        hpos = history.size();
        in.setText("");
        runText(cmd);
    }

    private void runText(final String cmd) {
        append("> " + cmd + "\n");
        new Thread(new Runnable() {
            public void run() {
                final String r = Spy.exec(cmd);
                ui.post(new Runnable() {
                    public void run() { append(r.length() == 0 ? "\n" : r); }
                });
            }
        }, "spy-ui-cmd").start();
    }

    private void append(String s) {
        out.append(s);
        CharSequence t = out.getText();
        if (t.length() > MAX_CHARS) out.setText(t.subSequence(t.length() - MAX_CHARS / 2, t.length()));
        scroll.post(new Runnable() {
            public void run() { scroll.fullScroll(View.FOCUS_DOWN); }
        });
    }
}
