/* java.util : ArrayList, HashSet, Random. */

public class ArrayList<E> implements Iterable<E> {
    private Object[] data = new Object[8];
    private int count;

    public ArrayList() {}

    public int size() { return count; }
    public boolean isEmpty() { return count == 0; }

    public boolean add(E e) {
        if (count == data.length) {
            Object[] bigger = new Object[count * 2];
            System.arraycopy(data, 0, bigger, 0, count);
            data = bigger;
        }
        data[count++] = e;
        return true;
    }

    public E get(int i) {
        if (i < 0 || i >= count) throw new IndexOutOfBoundsException();
        return (E) data[i];
    }

    public E set(int i, E e) {
        E old = get(i);
        data[i] = e;
        return old;
    }

    public E remove(int i) {
        E old = get(i);
        System.arraycopy(data, i + 1, data, i, count - i - 1);
        count--;
        data[count] = null;
        return old;
    }

    public int indexOf(Object o) {
        for (int i = 0; i < count; i++)
            if (o == null ? data[i] == null : o.equals(data[i])) return i;
        return -1;
    }

    public boolean contains(Object o) { return indexOf(o) >= 0; }

    public void clear() {
        for (int i = 0; i < count; i++) data[i] = null;
        count = 0;
    }

    public Iterator<E> iterator() { return new ArrayListIterator<E>(this); }
}

class ArrayListIterator<E> implements Iterator<E> {
    private ArrayList<E> list;
    private int pos;
    ArrayListIterator(ArrayList<E> list) { this.list = list; }
    public boolean hasNext() { return pos < list.size(); }
    public E next() { return list.get(pos++); }
}

public class IndexOutOfBoundsException extends RuntimeException {}

class HashSetNode {
    Object key;
    HashSetNode next;
    HashSetNode(Object key, HashSetNode next) { this.key = key; this.next = next; }
}

/* Table à chaînage, taille fixe. Protégée par le verrou global : le jeu la modifie
 * depuis le thread d'événements et la lit depuis le thread principal.
 * ponytail: pas de redimensionnement, ajouter un rehash si on stocke beaucoup d'éléments. */
public class HashSet<E> {
    private HashSetNode[] buckets = new HashSetNode[64];
    private int count;

    public HashSet() {}

    private int index(Object o) {
        if (o == null) return 0;
        return (o.hashCode() & 0x7fffffff) % buckets.length;
    }

    private static boolean same(Object a, Object b) {
        return a == b || (a != null && a.equals(b));
    }

    public boolean contains(Object o) {
        Lock.enter();
        boolean found = false;
        for (HashSetNode n = buckets[index(o)]; n != null; n = n.next)
            if (same(n.key, o)) { found = true; break; }
        Lock.exit();
        return found;
    }

    public boolean add(E e) {
        Lock.enter();
        boolean added = false;
        if (!contains(e)) {
            int i = index(e);
            buckets[i] = new HashSetNode(e, buckets[i]);
            count++;
            added = true;
        }
        Lock.exit();
        return added;
    }

    public boolean remove(Object o) {
        Lock.enter();
        int i = index(o);
        HashSetNode prev = null;
        HashSetNode n = buckets[i];
        boolean found = false;
        while (n != null) {
            if (same(n.key, o)) {
                if (prev == null) buckets[i] = n.next;
                else prev.next = n.next;
                count--;
                found = true;
                break;
            }
            prev = n;
            n = n.next;
        }
        Lock.exit();
        return found;
    }

    public int size() { return count; }

    public void clear() {
        Lock.enter();
        for (int i = 0; i < buckets.length; i++) buckets[i] = null;
        count = 0;
        Lock.exit();
    }
}

/* Même algorithme que java.util.Random (générateur congruentiel 48 bits) :
 * à graine égale, le monde et les textures sont identiques à ceux de la JVM. */
public class Random {
    private long seed;
    private static final long multiplier = 0x5DEECE66DL;
    private static final long addend = 0xBL;
    private static final long mask = (1L << 48) - 1;

    public Random() { this(System.nanoTime() ^ 8682522807148012L); }
    public Random(long seed) { setSeed(seed); }

    public void setSeed(long s) { seed = (s ^ multiplier) & mask; }

    protected int next(int bits) {
        seed = (seed * multiplier + addend) & mask;
        return (int) (seed >>> (48 - bits));
    }

    public int nextInt() { return next(32); }

    public int nextInt(int bound) {
        if (bound <= 0) throw new IllegalArgumentException();
        int r = next(31);
        int m = bound - 1;
        if ((bound & m) == 0) {
            r = (int) ((bound * (long) r) >> 31);
        } else {
            for (int u = r; u - (r = u % bound) + m < 0; u = next(31));
        }
        return r;
    }

    public long nextLong() { return ((long) next(32) << 32) + next(32); }
    public boolean nextBoolean() { return next(1) != 0; }
    public float nextFloat() { return next(24) / ((float) (1 << 24)); }
    public double nextDouble() { return (((long) next(26) << 27) + next(27)) * (1.0 / (1L << 53)); }
}
