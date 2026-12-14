// Arithmétique selon les règles de Java : débordements, décalages, conversions, formats.
public class Numbers {
    public static void main(String[] args) {
        int big = 2147483647;
        System.out.println("débordement: " + (big + 1) + " " + (big * 2) + " " + (-big - 2));
        long l = 1L << 40;
        System.out.println("long: " + l + " " + (l * l) + " " + (Long_MIN() - 1));
        System.out.println("décalages: " + (-16 >> 2) + " " + (-16 >>> 28) + " " + (1 << 33) + " " + (1L << 33) + " " + (-1L >>> 60));
        System.out.println("division: " + (-7 / 2) + " " + (-7 % 2) + " " + (7 % -2) + " " + (-7.5f % 2) + " " + (7.0 / 2));
        System.out.println("casts: " + (int) 3.99f + " " + (int) -3.99 + " " + (int) 1e20 + " " + (int) Float_NaN() + " " + (long) -1e30 + " " + (byte) 200 + " " + (short) 70000 + " " + (char) 65);
        byte bt = 100;
        bt += 100;
        int i = 10;
        i *= 2.5;
        i -= 0.7f;
        short sh = 1;
        sh <<= 15;
        char ch = 'a';
        ch += 2;
        System.out.println("composés: " + bt + " " + i + " " + sh + " " + ch + " " + (int) ch);
        System.out.println("char: " + ('a' + 1) + " " + (char) ('a' + 1) + " " + 'x');
        System.out.println("float: " + 0.1f + " " + (0.1f + 0.2f) + " " + 1e10f + " " + 123456789f + " " + 0.001f + " " + 0.0001f + " " + (-0.0f) + " " + (1 / 0.0f));
        System.out.println("double: " + 0.1 + " " + (0.1 + 0.2) + " " + 1e-5 + " " + 1234567.0 + " " + 12345678.9 + " " + Math.PI);
        System.out.println("math: " + Math.abs(-5) + " " + Math.abs(-2.5f) + " " + Math.max(3, 9) + " " + Math.min(2.5, 1.5) + " " + Math.round(2.5f) + " " + Math.round(-2.5f) + " " + Math.round(2.4) + " " + Math.sqrt(2) + " " + Math.pow(2, 10) + " " + Math.floor(-1.5));
        System.out.println("hexa: " + 0xFF + " " + 0xFFFFFFFF + " " + 0x7fffffffffffffffL + " " + 017 + " " + 0b101 + " " + 1_000_000);
        int x = 5;
        int y = x++ + ++x;
        System.out.println("incréments: " + x + " " + y);
        float f = 1;
        f++;
        f /= 4;
        System.out.println("float++: " + f);
        final int K = 3;
        System.out.println("ternaire: " + (x > K ? "oui" : "non") + " " + (x < 0 ? 1 : 2.5));
        System.out.println("bits: " + (6 & 3) + " " + (6 | 3) + " " + (6 ^ 3) + " " + (~6) + " " + (true ^ true) + " " + (true & false));
    }

    static long Long_MIN() { return 0x8000000000000000L; }
    static float Float_NaN() { return 0.0f / 0.0f; }
}
