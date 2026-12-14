/* java.lang : classes de base. Les méthodes "native" sont écrites en C (runtime/natives.c). */

public class Object {
    public native int hashCode();
    public boolean equals(Object o) { return this == o; }
    public native String toString();
}

public final class String {
    public native int length();
    public native char charAt(int i);
    public native boolean equals(Object o);
    public native int hashCode();
    public native String substring(int begin, int end);
    public String substring(int begin) { return substring(begin, length()); }
    public boolean isEmpty() { return length() == 0; }
    public String toString() { return this; }
    public static String valueOf(int v) { return "" + v; }
    public static String valueOf(long v) { return "" + v; }
    public static String valueOf(float v) { return "" + v; }
    public static String valueOf(double v) { return "" + v; }
    public static String valueOf(boolean v) { return "" + v; }
    public static String valueOf(char v) { return "" + v; }
    public static String valueOf(Object o) { return o == null ? "null" : o.toString(); }
}

public final class Integer {
    public static final int MAX_VALUE = 0x7fffffff;
    public static final int MIN_VALUE = 0x80000000;
    private int value;
    public Integer(int v) { value = v; }
    public static Integer valueOf(int v) { return new Integer(v); }
    public int intValue() { return value; }
    public boolean equals(Object o) { return o instanceof Integer && ((Integer) o).value == value; }
    public int hashCode() { return value; }
    public String toString() { return "" + value; }
    public static String toString(int v) { return "" + v; }
    public static native String toHexString(int v);
}

public final class Math {
    public static final double PI = 3.141592653589793;
    public static final double E = 2.718281828459045;
    public static native double sin(double a);
    public static native double cos(double a);
    public static native double tan(double a);
    public static native double sqrt(double a);
    public static native double pow(double a, double b);
    public static native double floor(double a);
    public static native double ceil(double a);
    public static native double atan2(double y, double x);
    public static native double exp(double a);
    public static native double log(double a);
    public static int abs(int a) { return a < 0 ? -a : a; }
    public static long abs(long a) { return a < 0 ? -a : a; }
    public static float abs(float a) { return a <= 0.0f ? 0.0f - a : a; }
    public static double abs(double a) { return a <= 0.0 ? 0.0 - a : a; }
    public static int max(int a, int b) { return a >= b ? a : b; }
    public static long max(long a, long b) { return a >= b ? a : b; }
    public static float max(float a, float b) { return a >= b ? a : b; }
    public static double max(double a, double b) { return a >= b ? a : b; }
    public static int min(int a, int b) { return a <= b ? a : b; }
    public static long min(long a, long b) { return a <= b ? a : b; }
    public static float min(float a, float b) { return a <= b ? a : b; }
    public static double min(double a, double b) { return a <= b ? a : b; }
    public static int round(float a) { return (int) floor(a + 0.5f); }
    public static long round(double a) { return (long) floor(a + 0.5); }
}

public final class System {
    public static final PrintStream out = new PrintStream(1);
    public static final PrintStream err = new PrintStream(2);
    public static native long currentTimeMillis();
    public static native long nanoTime();
    public static native void arraycopy(Object src, int srcPos, Object dest, int destPos, int length);
    public static native void exit(int status);
}

public class PrintStream {
    private int fd;
    public PrintStream(int fd) { this.fd = fd; }
    private native void write(String s);
    public void print(String s) { write(s); }
    public void print(Object o) { write(String.valueOf(o)); }
    public void print(int v) { write("" + v); }
    public void print(long v) { write("" + v); }
    public void print(float v) { write("" + v); }
    public void print(double v) { write("" + v); }
    public void print(boolean v) { write("" + v); }
    public void print(char v) { write("" + v); }
    public void println() { write("\n"); }
    public void println(String s) { write(s + "\n"); }
    public void println(Object o) { write(String.valueOf(o) + "\n"); }
    public void println(int v) { write(v + "\n"); }
    public void println(long v) { write(v + "\n"); }
    public void println(float v) { write(v + "\n"); }
    public void println(double v) { write(v + "\n"); }
    public void println(boolean v) { write(v + "\n"); }
    public void println(char v) { write(v + "\n"); }
}

public class Runtime {
    private static Runtime current = new Runtime();
    public static Runtime getRuntime() { return current; }
    public native int availableProcessors();
}

public interface Runnable {
    void run();
}

public class Thread implements Runnable {
    private Runnable target;
    public Thread() {}
    public Thread(Runnable target) { this.target = target; }
    public native void start();
    public void run() { if (target != null) target.run(); }
    public static native void sleep(long millis);
}

public interface Iterable<T> {
    Iterator<T> iterator();
}

public interface Iterator<E> {
    boolean hasNext();
    E next();
}

/* Les exceptions existent pour que le code compile ; aucune n'est levée à l'exécution
 * (les erreurs du runtime arrêtent le programme avec un message). */
public class Throwable {
    private String message;
    public Throwable() {}
    public Throwable(String message) { this.message = message; }
    public String getMessage() { return message; }
    public void printStackTrace() { System.err.println(toString()); }
}
public class Exception extends Throwable {
    public Exception() {}
    public Exception(String message) { super(message); }
}
public class RuntimeException extends Exception {
    public RuntimeException() {}
    public RuntimeException(String message) { super(message); }
}
public class InterruptedException extends Exception {}
public class IllegalArgumentException extends RuntimeException {}
public class IllegalStateException extends RuntimeException {}

/* verrou global du runtime (voir natives.c) */
final class Lock {
    static native void enter();
    static native void exit();
}
