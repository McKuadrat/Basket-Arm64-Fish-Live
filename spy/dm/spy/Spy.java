package dm.spy;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import dalvik.system.DexFile;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.lang.reflect.Array;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.security.SecureRandom;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Enumeration;
import java.util.IdentityHashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.Callable;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;

/**
 * Remote Spy: server teks kecil di dalam proses game (127.0.0.1:8765) untuk
 * inspeksi dan eksekusi kode lewat refleksi saat game berjalan.
 * Hanya dipasang di build level "spy". Jangan disebar.
 */
public final class Spy {
    private static final String TAG = "SPY";
    private static final int PORT = 8765;
    private static final Object NA = new Object();

    private static boolean started;
    private static Context app;
    private static String token;
    private static List<String> classCache;
    private static final Map<Integer, Object> handles = new LinkedHashMap<Integer, Object>();
    private static final Map<Object, Integer> reverse = new IdentityHashMap<Object, Integer>();
    private static int nextHandle = 1;

    private Spy() {}

    // ------------------------------------------------------------------ server

    public static synchronized void start(Context c) {
        if (c instanceof android.app.Activity) SpyUi.attach((android.app.Activity) c);
        if (started) return;
        started = true;
        app = c.getApplicationContext() != null ? c.getApplicationContext() : c;
        byte[] r = new byte[8];
        new SecureRandom().nextBytes(r);
        StringBuilder sb = new StringBuilder();
        for (byte b : r) sb.append(String.format("%02x", b));
        token = sb.toString();
        try {
            File dir = app.getExternalFilesDir(null);
            if (dir != null) {
                FileOutputStream o = new FileOutputStream(new File(dir, "spy_token.txt"));
                o.write(token.getBytes("UTF-8"));
                o.close();
            }
        } catch (Throwable e) {
            Log.w(TAG, "gagal tulis spy_token.txt: " + e);
        }
        Thread t = new Thread(new Runnable() {
            public void run() { serve(); }
        }, "spy-server");
        t.setDaemon(true);
        t.start();
        Log.i(TAG, "Remote Spy aktif di 127.0.0.1:" + PORT + " token=" + token);
    }

    private static void serve() {
        try {
            ServerSocket ss = new ServerSocket(PORT, 4, InetAddress.getByName("127.0.0.1"));
            while (true) {
                final Socket s = ss.accept();
                new Thread(new Runnable() {
                    public void run() { conn(s); }
                }, "spy-conn").start();
            }
        } catch (Throwable e) {
            Log.e(TAG, "server berhenti: " + e);
        }
    }

    private static String line(InputStream in) throws Exception {
        StringBuilder sb = new StringBuilder();
        int ch;
        boolean any = false;
        while ((ch = in.read()) >= 0) {
            any = true;
            if (ch == '\n') break;
            if (ch != '\r') sb.append((char) ch);
        }
        return any ? sb.toString() : null;
    }

    private static void conn(Socket s) {
        try {
            s.setSoTimeout(15000);
            InputStream in = s.getInputStream();
            String req = line(in);
            if (req == null) return;
            int len = 0;
            String tok = null;
            String h;
            while ((h = line(in)) != null && h.length() > 0) {
                int i = h.indexOf(':');
                if (i < 0) continue;
                String k = h.substring(0, i).trim().toLowerCase(Locale.US);
                String v = h.substring(i + 1).trim();
                if (k.equals("content-length")) len = Integer.parseInt(v);
                else if (k.equals("x-spy-token")) tok = v;
            }
            byte[] body = new byte[Math.max(0, Math.min(len, 1 << 20))];
            int off = 0;
            while (off < body.length) {
                int n = in.read(body, off, body.length - off);
                if (n < 0) break;
                off += n;
            }
            int code = 200;
            String out;
            if (tok == null || !tok.equals(token)) {
                code = 403;
                out = "token salah\n";
            } else {
                out = runAll(new String(body, 0, off, "UTF-8"));
            }
            byte[] ob = out.getBytes("UTF-8");
            OutputStream os = s.getOutputStream();
            os.write(("HTTP/1.1 " + code + " X\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: "
                    + ob.length + "\r\nConnection: close\r\n\r\n").getBytes("US-ASCII"));
            os.write(ob);
            os.flush();
        } catch (Throwable e) {
            // koneksi putus, abaikan
        } finally {
            try { s.close(); } catch (Throwable e) { }
        }
    }

    // --------------------------------------------------------------- perintah

    private static final String HELP =
        "Perintah (satu per baris, awali dengan @ui untuk jalan di UI thread):\n"
        + "  classes [teks]              daftar kelas yang dimuat game (filter substring)\n"
        + "  info <kelas|$h>             field, konstruktor, method (yang dideklarasikan kelas itu)\n"
        + "  sget <kelas> <field>        baca field static\n"
        + "  sset <kelas> <field> <nilai> tulis field static\n"
        + "  get <$h> <field>            baca field objek\n"
        + "  set <$h> <field> <nilai>    tulis field objek\n"
        + "  call <kelas|$h> <method> [arg...]   panggil method (static kalau kelas)\n"
        + "  new <kelas> [arg...]        buat objek baru\n"
        + "  dump <$h|kelas> [kedalaman] cetak semua field (kelas = field static)\n"
        + "  arr <$h> [indeks]           isi array (tanpa indeks = 50 elemen pertama)\n"
        + "  str <$h>                    toString()\n"
        + "  handles | clear             daftar / kosongkan handle $n\n"
        + "Nilai: 12  12L  1.5f  1.5  true  null  'c'  \"teks\"  $3  0xFF\n"
        + "Hasil objek diberi handle $n yang bisa dipakai sebagai argumen/target.\n";

    private static String runAll(String body) {
        String[] lines = body.split("\n");
        List<String> cmds = new ArrayList<String>();
        for (String l : lines) {
            String t = l.trim();
            if (t.length() > 0 && !t.startsWith("#")) cmds.add(t);
        }
        StringBuilder sb = new StringBuilder();
        for (String c : cmds) {
            if (cmds.size() > 1) sb.append("> ").append(c).append('\n');
            sb.append(exec(c));
        }
        return sb.toString();
    }

    static String exec(String line) {
        try {
            List<String> t = tokens(line);
            if (t.isEmpty()) return "";
            if (t.get(0).equals("@ui")) {
                final List<String> rest = new ArrayList<String>(t.subList(1, t.size()));
                return onUi(new Callable<String>() {
                    public String call() throws Exception { return dispatch(rest); }
                });
            }
            return dispatch(t);
        } catch (Throwable e) {
            return "ERR " + root(e) + "\n";
        }
    }

    private static String onUi(Callable<String> job) throws Exception {
        Looper main = Looper.getMainLooper();
        if (Looper.myLooper() == main) return job.call();
        FutureTask<String> ft = new FutureTask<String>(job);
        new Handler(main).post(ft);
        try {
            return ft.get(10, TimeUnit.SECONDS);
        } catch (TimeoutException e) {
            return "ERR timeout 10 detik menunggu UI thread\n";
        } catch (ExecutionException e) {
            throw (e.getCause() instanceof Exception) ? (Exception) e.getCause() : e;
        }
    }

    private static String dispatch(List<String> t) throws Exception {
        if (t.isEmpty()) return HELP;
        String c = t.get(0);
        if (c.equals("help")) return HELP;
        if (c.equals("classes")) return classes(t.size() > 1 ? t.get(1) : "");
        if (c.equals("info")) return info(clsOrObj(arg(t, 1)));
        if (c.equals("sget")) {
            Field f = field(cls(arg(t, 1)), arg(t, 2));
            return fmt(f.get(null)) + "\n";
        }
        if (c.equals("sset")) {
            Field f = field(cls(arg(t, 1)), arg(t, 2));
            f.set(null, coerceOrFail(f.getType(), parse(arg(t, 3))));
            return "ok\n";
        }
        if (c.equals("get")) {
            Object o = handle(arg(t, 1));
            return fmt(field(o.getClass(), arg(t, 2)).get(o)) + "\n";
        }
        if (c.equals("set")) {
            Object o = handle(arg(t, 1));
            Field f = field(o.getClass(), arg(t, 2));
            f.set(o, coerceOrFail(f.getType(), parse(arg(t, 3))));
            return "ok\n";
        }
        if (c.equals("call")) {
            String target = arg(t, 1);
            Object obj = null;
            Class<?> k;
            if (target.startsWith("$")) {
                obj = handle(target);
                k = obj.getClass();
            } else {
                k = cls(target);
            }
            Object[] args = parseAll(t, 3);
            return invoke(k, obj, arg(t, 2), args) + "\n";
        }
        if (c.equals("new")) {
            return construct(cls(arg(t, 1)), parseAll(t, 2)) + "\n";
        }
        if (c.equals("dump")) {
            int depth = t.size() > 2 ? Integer.parseInt(t.get(2)) : 1;
            return dump(arg(t, 1), depth);
        }
        if (c.equals("arr")) {
            return arr(handle(arg(t, 1)), t.size() > 2 ? Integer.parseInt(t.get(2)) : -1);
        }
        if (c.equals("str")) return "" + handle(arg(t, 1)) + "\n";
        if (c.equals("handles")) {
            StringBuilder sb = new StringBuilder();
            synchronized (handles) {
                for (Map.Entry<Integer, Object> e : handles.entrySet()) {
                    sb.append('$').append(e.getKey()).append(" = ").append(typeName(e.getValue())).append('\n');
                }
            }
            return sb.length() == 0 ? "(kosong)\n" : sb.toString();
        }
        if (c.equals("clear")) {
            synchronized (handles) {
                handles.clear();
                reverse.clear();
                nextHandle = 1;
            }
            return "ok\n";
        }
        return "ERR perintah tidak dikenal: " + c + " (ketik help)\n";
    }

    private static String arg(List<String> t, int i) {
        if (i >= t.size()) throw new IllegalArgumentException("argumen kurang (ketik help)");
        return t.get(i);
    }

    private static Object[] parseAll(List<String> t, int from) {
        List<Object> a = new ArrayList<Object>();
        for (int i = from; i < t.size(); i++) a.add(parse(t.get(i)));
        return a.toArray();
    }

    // ---------------------------------------------------------------- refleksi

    private static Class<?> cls(String name) throws ClassNotFoundException {
        return Class.forName(name, false, Spy.class.getClassLoader());
    }

    private static Class<?> clsOrObj(String s) throws ClassNotFoundException {
        return s.startsWith("$") ? handle(s).getClass() : cls(s);
    }

    private static Field field(Class<?> c, String name) throws NoSuchFieldException {
        for (Class<?> k = c; k != null; k = k.getSuperclass()) {
            try {
                Field f = k.getDeclaredField(name);
                f.setAccessible(true);
                return f;
            } catch (NoSuchFieldException e) {
                // cari di superclass
            }
        }
        throw new NoSuchFieldException(c.getName() + "." + name);
    }

    private static Class<?> wrap(Class<?> p) {
        if (!p.isPrimitive()) return p;
        if (p == int.class) return Integer.class;
        if (p == long.class) return Long.class;
        if (p == float.class) return Float.class;
        if (p == double.class) return Double.class;
        if (p == boolean.class) return Boolean.class;
        if (p == char.class) return Character.class;
        if (p == short.class) return Short.class;
        if (p == byte.class) return Byte.class;
        return p;
    }

    private static int rank(Object n) {
        if (n instanceof Double) return 3;
        if (n instanceof Float) return 2;
        if (n instanceof Long) return 1;
        return 0;
    }

    private static int targetRank(Class<?> w) {
        if (w == Double.class) return 3;
        if (w == Float.class) return 2;
        if (w == Long.class) return 1;
        return 0;
    }

    /** Ubah arg ke tipe parameter p. Mengembalikan NA kalau tidak cocok; cost[0] bertambah makin jauh. */
    private static Object coerce(Class<?> p, Object a, int[] cost) {
        if (a == null) {
            if (p.isPrimitive()) return NA;
            cost[0] += 1;
            return null;
        }
        Class<?> w = wrap(p);
        if (w == Boolean.class) return a instanceof Boolean ? a : NA;
        if (w == Character.class) return a instanceof Character ? a : NA;
        if (w == Byte.class || w == Short.class || w == Integer.class || w == Long.class
                || w == Float.class || w == Double.class) {
            if (!(a instanceof Number)) return NA;
            Number n = (Number) a;
            int d = targetRank(w) - rank(a);
            if (d < 0) return NA;
            cost[0] += d + ((w == Byte.class || w == Short.class) ? 2 : 0);
            if (w == Byte.class) return Byte.valueOf(n.byteValue());
            if (w == Short.class) return Short.valueOf(n.shortValue());
            if (w == Integer.class) return Integer.valueOf(n.intValue());
            if (w == Long.class) return Long.valueOf(n.longValue());
            if (w == Float.class) return Float.valueOf(n.floatValue());
            return Double.valueOf(n.doubleValue());
        }
        if (w.isInstance(a)) {
            cost[0] += (a.getClass() == w) ? 0 : 1;
            return a;
        }
        return NA;
    }

    private static Object coerceOrFail(Class<?> p, Object a) {
        Object r = coerce(p, a, new int[1]);
        if (r == NA) throw new IllegalArgumentException("nilai tidak cocok dengan tipe " + p.getName());
        return r;
    }

    /** Konversi semua argumen; null kalau tidak ada yang cocok. */
    private static Object[] convAll(Class<?>[] ps, Object[] a, int[] cost) {
        if (ps.length != a.length) return null;
        Object[] out = new Object[a.length];
        for (int i = 0; i < a.length; i++) {
            Object v = coerce(ps[i], a[i], cost);
            if (v == NA) return null;
            out[i] = v;
        }
        return out;
    }

    private static String invoke(Class<?> c, Object obj, String name, Object[] args) throws Exception {
        Method best = null;
        Object[] bestArgs = null;
        int bestCost = Integer.MAX_VALUE;
        List<String> tried = new ArrayList<String>();
        for (Class<?> k = c; k != null; k = k.getSuperclass()) {
            for (Method m : k.getDeclaredMethods()) {
                if (!m.getName().equals(name)) continue;
                if (obj == null && !Modifier.isStatic(m.getModifiers())) continue;
                tried.add(sig(m));
                int[] cost = new int[1];
                Object[] conv = convAll(m.getParameterTypes(), args, cost);
                if (conv != null && cost[0] < bestCost) {
                    best = m;
                    bestArgs = conv;
                    bestCost = cost[0];
                }
            }
        }
        if (best == null) {
            StringBuilder sb = new StringBuilder("tidak ada method " + name + " yang cocok dengan " + args.length + " argumen");
            if (obj == null) sb.append(" (static)");
            if (!tried.isEmpty()) {
                sb.append("; kandidat:");
                for (String s : tried) sb.append("\n  ").append(s);
            }
            throw new NoSuchMethodException(sb.toString());
        }
        best.setAccessible(true);
        Object r = best.invoke(Modifier.isStatic(best.getModifiers()) ? null : obj, bestArgs);
        return best.getReturnType() == void.class ? "void" : fmt(r);
    }

    private static String construct(Class<?> c, Object[] args) throws Exception {
        Constructor<?> best = null;
        Object[] bestArgs = null;
        int bestCost = Integer.MAX_VALUE;
        for (Constructor<?> k : c.getDeclaredConstructors()) {
            int[] cost = new int[1];
            Object[] conv = convAll(k.getParameterTypes(), args, cost);
            if (conv != null && cost[0] < bestCost) {
                best = k;
                bestArgs = conv;
                bestCost = cost[0];
            }
        }
        if (best == null) throw new NoSuchMethodException("tidak ada konstruktor " + c.getName() + " untuk " + args.length + " argumen");
        best.setAccessible(true);
        return fmt(best.newInstance(bestArgs));
    }

    private static String sig(Method m) {
        StringBuilder sb = new StringBuilder();
        sb.append(Modifier.toString(m.getModifiers())).append(' ');
        sb.append(m.getReturnType().getName()).append(' ').append(m.getName()).append('(');
        Class<?>[] ps = m.getParameterTypes();
        for (int i = 0; i < ps.length; i++) {
            if (i > 0) sb.append(", ");
            sb.append(ps[i].getName());
        }
        return sb.append(')').toString().trim();
    }

    private static String classes(String filter) throws Exception {
        if (classCache == null) {
            List<String> l = new ArrayList<String>();
            DexFile df = new DexFile(app.getPackageCodePath());
            try {
                Enumeration<String> e = df.entries();
                while (e.hasMoreElements()) l.add(e.nextElement());
            } finally {
                df.close();
            }
            Collections.sort(l);
            classCache = l;
        }
        StringBuilder sb = new StringBuilder();
        int n = 0;
        for (String s : classCache) {
            if (filter.length() > 0 && !s.contains(filter)) continue;
            if (n++ < 400) sb.append(s).append('\n');
        }
        sb.append("(").append(n).append(" kelas cocok").append(n > 400 ? ", 400 pertama" : "").append(")\n");
        return sb.toString();
    }

    private static String info(Class<?> c) {
        StringBuilder sb = new StringBuilder();
        sb.append(Modifier.toString(c.getModifiers())).append(' ').append(c.getName());
        if (c.getSuperclass() != null) sb.append(" extends ").append(c.getSuperclass().getName());
        Class<?>[] is = c.getInterfaces();
        for (int i = 0; i < is.length; i++) sb.append(i == 0 ? " implements " : ", ").append(is[i].getName());
        sb.append("\nfield:\n");
        for (Field f : c.getDeclaredFields()) {
            sb.append("  ").append(Modifier.toString(f.getModifiers())).append(' ')
              .append(f.getType().getName()).append(' ').append(f.getName()).append('\n');
        }
        sb.append("konstruktor:\n");
        for (Constructor<?> k : c.getDeclaredConstructors()) {
            sb.append("  (");
            Class<?>[] ps = k.getParameterTypes();
            for (int i = 0; i < ps.length; i++) sb.append(i > 0 ? ", " : "").append(ps[i].getName());
            sb.append(")\n");
        }
        sb.append("method:\n");
        for (Method m : c.getDeclaredMethods()) sb.append("  ").append(sig(m)).append('\n');
        return sb.toString();
    }

    // ------------------------------------------------------------------- dump

    private static String dump(String what, int depth) throws Exception {
        StringBuilder sb = new StringBuilder();
        int[] lines = new int[1];
        IdentityHashMap<Object, Boolean> seen = new IdentityHashMap<Object, Boolean>();
        if (what.startsWith("$")) {
            Object o = handle(what);
            sb.append(fmt(o)).append('\n');
            dumpObj(sb, o, depth, "  ", seen, lines);
        } else {
            Class<?> c = cls(what);
            sb.append("static ").append(c.getName()).append('\n');
            dumpFields(sb, c, null, depth, "  ", seen, lines, true);
        }
        if (lines[0] >= 300) sb.append("... dipotong di 300 baris\n");
        return sb.toString();
    }

    private static void dumpObj(StringBuilder sb, Object o, int depth, String ind,
                                IdentityHashMap<Object, Boolean> seen, int[] lines) {
        seen.put(o, Boolean.TRUE);
        for (Class<?> k = o.getClass(); k != null && k != Object.class; k = k.getSuperclass()) {
            dumpFields(sb, k, o, depth, ind, seen, lines, false);
        }
    }

    private static void dumpFields(StringBuilder sb, Class<?> k, Object o, int depth, String ind,
                                   IdentityHashMap<Object, Boolean> seen, int[] lines, boolean statics) {
        for (Field f : k.getDeclaredFields()) {
            if (lines[0] >= 300) return;
            boolean st = Modifier.isStatic(f.getModifiers());
            if (st != statics || f.isSynthetic()) continue;
            Object v;
            try {
                f.setAccessible(true);
                v = f.get(o);
            } catch (Throwable e) {
                v = "<" + e.getClass().getSimpleName() + ">";
            }
            sb.append(ind).append(f.getType().getSimpleName()).append(' ').append(f.getName()).append(" = ")
              .append(fmt(v)).append('\n');
            lines[0]++;
            if (depth > 0 && v != null && !(v instanceof String) && !(v instanceof Number)
                    && !(v instanceof Boolean) && !(v instanceof Character) && !v.getClass().isArray()
                    && !seen.containsKey(v) && !v.getClass().getName().startsWith("java.")
                    && !v.getClass().getName().startsWith("android.")) {
                dumpFieldsOf(sb, v, depth - 1, ind + "  ", seen, lines);
            }
        }
    }

    private static void dumpFieldsOf(StringBuilder sb, Object v, int depth, String ind,
                                     IdentityHashMap<Object, Boolean> seen, int[] lines) {
        seen.put(v, Boolean.TRUE);
        for (Class<?> k = v.getClass(); k != null && k != Object.class; k = k.getSuperclass()) {
            dumpFields(sb, k, v, depth, ind, seen, lines, false);
        }
    }

    private static String arr(Object a, int idx) {
        if (!a.getClass().isArray()) return "ERR bukan array: " + typeName(a) + "\n";
        int n = Array.getLength(a);
        if (idx >= 0) return fmt(Array.get(a, idx)) + "\n";
        StringBuilder sb = new StringBuilder(typeName(a)).append('\n');
        for (int i = 0; i < Math.min(n, 50); i++) sb.append("  [").append(i).append("] ").append(fmt(Array.get(a, i))).append('\n');
        if (n > 50) sb.append("  ... ").append(n - 50).append(" lagi\n");
        return sb.toString();
    }

    // ------------------------------------------------------- nilai dan handle

    private static int reg(Object o) {
        synchronized (handles) {
            Integer h = reverse.get(o);
            if (h == null) {
                h = Integer.valueOf(nextHandle++);
                handles.put(h, o);
                reverse.put(o, h);
            }
            return h.intValue();
        }
    }

    private static Object handle(String s) {
        if (!s.startsWith("$")) throw new IllegalArgumentException("handle harus berbentuk $n, dapat: " + s);
        Integer id = Integer.valueOf(Integer.parseInt(s.substring(1)));
        synchronized (handles) {
            Object o = handles.get(id);
            if (o == null) throw new IllegalArgumentException("handle " + s + " tidak ada");
            return o;
        }
    }

    private static String typeName(Object o) {
        Class<?> c = o.getClass();
        if (c.isArray()) return c.getComponentType().getName() + "[" + Array.getLength(o) + "]";
        return c.getName();
    }

    private static String trunc(String s, int n) {
        return s.length() <= n ? s : s.substring(0, n) + "...";
    }

    private static String esc(String s) {
        return s.replace("\\", "\\\\").replace("\"", "\\\"").replace("\n", "\\n");
    }

    private static String fmt(Object o) {
        if (o == null) return "null";
        if (o instanceof String) return "String \"" + esc(trunc((String) o, 300)) + "\"";
        if (o instanceof Number || o instanceof Boolean || o instanceof Character) {
            return o.getClass().getSimpleName() + " " + o;
        }
        int h = reg(o);
        String brief = "";
        if (!o.getClass().isArray()) {
            try {
                String s = String.valueOf(o);
                if (!s.startsWith(o.getClass().getName() + "@")) brief = " " + esc(trunc(s, 120));
            } catch (Throwable e) {
                brief = " <toString gagal>";
            }
        }
        return "$" + h + " = " + typeName(o) + brief;
    }

    private static Object parse(String t) {
        if (t.equals("null")) return null;
        if (t.equals("true")) return Boolean.TRUE;
        if (t.equals("false")) return Boolean.FALSE;
        if (t.startsWith("$")) return handle(t);
        if (t.length() >= 2 && t.startsWith("\"") && t.endsWith("\"")) return unesc(t.substring(1, t.length() - 1));
        if (t.length() == 3 && t.startsWith("'") && t.endsWith("'")) return Character.valueOf(t.charAt(1));
        try {
            if (t.startsWith("0x") || t.startsWith("-0x")) {
                long v = Long.decode(t).longValue();
                return (v >= Integer.MIN_VALUE && v <= Integer.MAX_VALUE) ? (Object) Integer.valueOf((int) v) : (Object) Long.valueOf(v);
            }
            char last = t.charAt(t.length() - 1);
            if (last == 'L' || last == 'l') return Long.valueOf(t.substring(0, t.length() - 1));
            if (last == 'f' || last == 'F') return Float.valueOf(t.substring(0, t.length() - 1));
            if (t.indexOf('.') >= 0 || t.indexOf('e') >= 0 || t.indexOf('E') >= 0) return Double.valueOf(t);
            long v = Long.parseLong(t);
            return (v >= Integer.MIN_VALUE && v <= Integer.MAX_VALUE) ? (Object) Integer.valueOf((int) v) : (Object) Long.valueOf(v);
        } catch (NumberFormatException e) {
            throw new IllegalArgumentException("argumen tidak dikenal: " + t + " (string harus pakai tanda kutip)");
        }
    }

    private static String unesc(String s) {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < s.length(); i++) {
            char ch = s.charAt(i);
            if (ch == '\\' && i + 1 < s.length()) {
                char n = s.charAt(++i);
                sb.append(n == 'n' ? '\n' : n == 't' ? '\t' : n);
            } else {
                sb.append(ch);
            }
        }
        return sb.toString();
    }

    private static List<String> tokens(String s) {
        List<String> out = new ArrayList<String>();
        StringBuilder cur = null;
        boolean q = false;
        for (int i = 0; i < s.length(); i++) {
            char ch = s.charAt(i);
            if (q) {
                cur.append(ch);
                if (ch == '\\' && i + 1 < s.length()) cur.append(s.charAt(++i));
                else if (ch == '"') q = false;
            } else if (Character.isWhitespace(ch)) {
                if (cur != null) {
                    out.add(cur.toString());
                    cur = null;
                }
            } else {
                if (cur == null) cur = new StringBuilder();
                cur.append(ch);
                if (ch == '"') q = true;
            }
        }
        if (cur != null) out.add(cur.toString());
        return out;
    }

    private static String root(Throwable e) {
        Throwable t = e;
        while ((t instanceof InvocationTargetException || t instanceof ExecutionException) && t.getCause() != null) {
            t = t.getCause();
        }
        return t.getClass().getName() + ": " + t.getMessage();
    }
}
