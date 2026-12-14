public class Vec3Test {
    final static Vec3 YC_DAY = Vec3.fromRGB(0x51BAF7);
    final static Vec3 YC_TWILIGHT = Vec3.fromRGB(0x463C53);
    final static Vec3 YC_NIGHT = new Vec3(0.004f, 0.004f, 0.008f);
    static Vec3 skyColor = new Vec3();

    public static void main(String[] args) {
        System.out.println(YC_DAY);
        System.out.println(YC_TWILIGHT);
        System.out.println(new Vec3());
        System.out.println(new Vec3(2));
        System.out.println(new Vec3(YC_DAY));
        for (int i = 0; i <= 4; i++) {
            float t = i / 4.0f;
            Vec3.lerp(YC_TWILIGHT, YC_NIGHT, t, skyColor);
            Vec3 p = new Vec3(skyColor);
            Vec3.mult(p, 0xFF, p);
            System.out.println(t + " -> " + p + " = " + (((int) p.x) << 16 | ((int) p.y) << 8 | (int) p.z));
        }
        Vec3 r = new Vec3(1, 2, 3);
        Vec3.normalize(r, r);
        System.out.println(r + " len=" + Vec3.length(r) + " dot=" + Vec3.dot(r, YC_DAY) + " zero=" + new Vec3().isZero());
    }
}

class Vec3
{
    float x, y, z;
    
    Vec3(float _x, float _y, float _z)
    {
        x = _x;
        y = _y;
        z = _z;
    }
    
    Vec3(float val)
    {
        x = val;
        y = val;
        z = val;
    }
    
    Vec3(Vec3 copy)
    {
        x = copy.x;
        y = copy.y;
        z = copy.z;
    }
    
    Vec3()
    {
        this(0.0f, 0.0f, 0.0f);
    }
    
    boolean isZero()
    {
        return x == 0 && y == 0 && z == 0;
    }
    
    static void add(Vec3 a, Vec3 b, Vec3 out)
    {
        out.x = a.x + b.x;
        out.y = a.y + b.y;
        out.z = a.z + b.z;
    }
    
    static void sub(Vec3 a, Vec3 b, Vec3 out)
    {
        out.x = a.x - b.x;
        out.y = a.y - b.y;
        out.z = a.z - b.z;
    }
    
    static float dot(Vec3 a, Vec3 b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }
    
    static void mult(Vec3 a, Vec3 b, Vec3 out)
    {
        out.x = a.x * b.x;
        out.y = a.y * b.y;
        out.z = a.z * b.z;
    }
    
    static void mult(Vec3 a, float b, Vec3 out)
    {
        out.x = a.x * b;
        out.y = a.y * b;
        out.z = a.z * b;
    }
    
    static void normalize(Vec3 vec, Vec3 out)
    {
       float length = length(vec);
       
       out.x = vec.x / length;
       out.y = vec.y / length;
       out.z = vec.z / length;
    }
    
    static float length(Vec3 vec)
    {
        return (float) Math.sqrt(vec.x * vec.x + vec.y * vec.y + vec.z * vec.z);
    }
    
    static float length2(Vec3 vec)
    {
        return vec.x * vec.x + vec.y * vec.y + vec.z * vec.z;
    }
    
    static void lerp(Vec3 start, Vec3 end, float t, Vec3 out)
    {
        out.x = start.x + (end.x - start.x) * t;
        out.y = start.y + (end.y - start.y) * t;
        out.z = start.z + (end.z - start.z) * t;
    }
    
    static Vec3 fromRGB(int r, int g, int b)
    {
        return new Vec3(r / 255f, g / 255f, b / 255f);
    }
    
    static Vec3 fromRGB(int rgb)
    {
        return  fromRGB(rgb >> 16 & 0xFF,
                        rgb >> 8 & 0xFF,
                        rgb & 0xFF);
    }
    
    @Override
    public String toString()
    {
        return x + ", " + y + ", " + z;
    }
}