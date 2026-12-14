// Structures de contrôle : étiquettes, switch, do/while, for-each, retours au milieu des boucles.
public class Control {
    static String classify(int x) {
        String s = "";
        switch (x) {
            case 0:
                s += "zéro";
                break;
            case 1:
            case 2:
                s += "petit";
            case 3:
                s += "+trois";
                break;
            default:
                s += "grand";
        }
        return s;
    }

    static int find(int[][] grid, int target) {
        for (int i = 0; i < grid.length; i++)
            for (int j = 0; j < grid[i].length; j++)
                if (grid[i][j] == target) return i * 10 + j;
        return -1;
    }

    static String firstWord(String[] words, char c) {
        for (String w : words) {
            String copy = w + "";
            if (copy.charAt(0) == c) return copy;
        }
        return null;
    }

    public static void main(String[] args) {
        for (int i = 0; i < 6; i++) System.out.println(i + " " + classify(i));

        int found = 0;
        OUTER:
        for (int i = 0; i < 10; i++) {
            for (int j = 0; j < 10; j++) {
                if (j > i) continue OUTER;
                if (i * j == 42) { found = i * 100 + j; break OUTER; }
            }
        }
        System.out.println("étiquettes: " + found);

        int n = 0;
        do { n += 3; } while (n < 10);
        System.out.println("do/while: " + n);

        int[][] grid = new int[4][5];
        for (int i = 0; i < 4; i++) for (int j = 0; j < 5; j++) grid[i][j] = i * j;
        System.out.println("find: " + find(grid, 6) + " " + find(grid, 99));

        String[] words = { "pomme", "banane", "cerise" };
        System.out.println("for-each: " + firstWord(words, 'b') + " " + firstWord(words, 'z'));

        int sum = 0;
        for (int i = 0, j = 10; i < j; i++, j--) sum += i * j;
        System.out.println("for multiple: " + sum);

        int k = 0;
        while (true) {
            k++;
            if (k % 2 == 0) continue;
            if (k > 7) break;
        }
        System.out.println("while: " + k);

        boolean b = false;
        int side = 0;
        if (b && (side = 1) == 1) side = 2;
        if (b || (side = 5) == 5) side += 10;
        System.out.println("court-circuit: " + side);

        LABEL: {
            if (sum > 0) break LABEL;
            System.out.println("jamais");
        }
        System.out.println("bloc étiqueté");
    }
}
