// Héritage, liaison dynamique, interfaces, constructeurs chaînés, initialisation statique.
public class Objects {
    static int counter = init("counter");
    static String log = "";

    static int init(String what) {
        log = log + what + ";";
        return 7;
    }

    public static void main(String[] args) {
        System.out.println("statique: " + log + " " + counter);
        Shape[] shapes = { new Square(2), new Circle(1), new Rect(2, 3), new Square() };
        float total = 0;
        for (Shape s : shapes) {
            System.out.println(s + " aire=" + s.area() + " nom=" + s.name());
            total += s.area();
        }
        System.out.println("total " + total);
        Named n = shapes[1];
        System.out.println("interface: " + n.name());
        System.out.println("instanceof: " + (shapes[0] instanceof Rect) + " " + (shapes[1] instanceof Rect) + " " + (n instanceof Named));
        Rect r = (Rect) shapes[0];
        System.out.println("cast: " + r.w + "x" + r.h);
        System.out.println("super: " + new Square(5).describe());
        Object o = new Object();
        System.out.println("equals: " + o.equals(o) + " " + o.equals(r) + " " + "abc".equals("ab" + "c"));
        Counter c = new Counter();
        c.add(3).add(4);
        System.out.println("chaînage: " + c.value);
    }
}

interface Named {
    String name();
}

abstract class Shape implements Named {
    abstract float area();
    public String name() { return "forme"; }
    public String toString() { return "Shape(" + name() + ")"; }
}

class Rect extends Shape {
    int w, h;
    Rect(int w, int h) { this.w = w; this.h = h; }
    float area() { return w * h; }
    public String name() { return "rectangle"; }
    String describe() { return "rect " + w + " " + h; }
}

class Square extends Rect {
    Square(int s) { super(s, s); }
    Square() { this(1); }
    public String name() { return "carré"; }
    String describe() { return "carré, " + super.describe(); }
}

class Circle extends Shape {
    float r;
    Circle(float r) { this.r = r; }
    float area() { return 3.14159f * r * r; }
}

class Counter {
    int value;
    Counter add(int x) { value += x; return this; }
}
