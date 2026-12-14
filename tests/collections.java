import java.util.ArrayList;
import java.util.HashSet;
import java.util.Random;

// Bibliothèque : listes, ensembles, Random (doit suivre exactement la JVM), chaînes.
public class Collections {
    public static void main(String[] args) {
        ArrayList<String> list = new ArrayList<String>();
        for (int i = 0; i < 20; i++) list.add("e" + i);
        list.remove(0);
        list.remove(5);
        list.set(0, "premier");
        String all = "";
        for (String s : list) all += s + ",";
        System.out.println(list.size() + " " + all);
        System.out.println(list.get(3) + " " + list.contains("e7") + " " + list.indexOf("e19"));
        list.clear();
        System.out.println("vide: " + list.size() + " " + list.isEmpty());

        HashSet<Integer> set = new HashSet<Integer>();
        for (int i = 0; i < 200; i += 3) set.add(i);
        set.add(3);
        set.remove(9);
        int hits = 0;
        for (int i = 0; i < 200; i++) if (set.contains(i)) hits++;
        System.out.println("ensemble: " + set.size() + " " + hits + " " + set.contains(9) + " " + set.contains(198));

        Random r = new Random(42);
        System.out.println("random: " + r.nextInt() + " " + r.nextInt(10) + " " + r.nextInt(16) + " " + r.nextInt(1000000007) + " " + r.nextFloat() + " " + r.nextDouble() + " " + r.nextLong() + " " + r.nextBoolean());
        r.setSeed(151910774187927L);
        long acc = 0;
        for (int i = 0; i < 1000; i++) acc = acc * 31 + r.nextInt(0x60);
        System.out.println("random 1000: " + acc);

        String s = "Bonjour";
        System.out.println("chaînes: " + s.length() + " " + s.charAt(3) + " " + s.substring(3) + " " + s.substring(1, 4) + " " + s.hashCode() + " " + s.equals("Bon" + "jour") + " " + (s == "Bonjour"));
        Integer boxed = 1234;
        int unboxed = boxed + 1;
        System.out.println("boxing: " + boxed + " " + unboxed + " " + boxed.equals(1234) + " " + boxed.hashCode());
        String n = null;
        System.out.println("null: " + n + " " + String.valueOf(3.5f));
    }
}
