/* java.awt / javax.swing : le strict nécessaire, dessiné en logiciel dans un tableau d'int
 * puis envoyé à X11 (runtime/x11.c). Les champs internes commencent par "_" pour ne pas
 * masquer les noms du programme utilisateur. */

public class Point {
    public int x;
    public int y;
    public Point() {}
    public Point(int x, int y) { this.x = x; this.y = y; }
}

public class Rectangle {
    public int x, y, width, height;
    public Rectangle(int x, int y, int width, int height) {
        this.x = x; this.y = y; this.width = width; this.height = height;
    }
    public boolean contains(Point p) {
        return p.x >= x && p.y >= y && p.x < x + width && p.y < y + height;
    }
}

public class Color {
    public static final Color white = new Color(255, 255, 255);
    public static final Color WHITE = white;
    public static final Color black = new Color(0, 0, 0);
    public static final Color BLACK = black;
    public static final Color gray = new Color(128, 128, 128);
    public static final Color GRAY = gray;
    public static final Color red = new Color(255, 0, 0);
    public static final Color RED = red;
    public static final Color green = new Color(0, 255, 0);
    public static final Color blue = new Color(0, 0, 255);
    private int _argb;
    public Color(int r, int g, int b) { this(r, g, b, 255); }
    public Color(int r, int g, int b, int a) {
        _argb = ((a & 0xFF) << 24) | ((r & 0xFF) << 16) | ((g & 0xFF) << 8) | (b & 0xFF);
    }
    public int getRGB() { return _argb; }
    public int getRed() { return (_argb >> 16) & 0xFF; }
    public int getGreen() { return (_argb >> 8) & 0xFF; }
    public int getBlue() { return _argb & 0xFF; }
    public int getAlpha() { return (_argb >>> 24); }
    public Color darker() {
        return new Color(Math.max((int) (getRed() * 0.7), 0), Math.max((int) (getGreen() * 0.7), 0),
                         Math.max((int) (getBlue() * 0.7), 0), getAlpha());
    }
}

public class BasicStroke {
    float _width;
    public BasicStroke(float width) { _width = width; }
}

public class Font {
    public static Font getFont(String name) { return null; }
}

public abstract class Image {}

public interface ImageObserver {}

public class DataBuffer {}

public class DataBufferInt extends DataBuffer {
    private int[] _data;
    public DataBufferInt(int[] data) { _data = data; }
    public int[] getData() { return _data; }
}

public class WritableRaster {
    private DataBuffer _db;
    public WritableRaster(DataBuffer db) { _db = db; }
    public DataBuffer getDataBuffer() { return _db; }
}

public class BufferedImage extends Image {
    public static final int TYPE_INT_RGB = 1;
    public static final int TYPE_INT_ARGB = 2;
    int _w, _h, _type;
    int[] _px;
    private WritableRaster _raster;
    public BufferedImage(int w, int h, int type) {
        _w = w;
        _h = h;
        _type = type;
        _px = new int[w * h];
        _raster = new WritableRaster(new DataBufferInt(_px));
    }
    public int getWidth() { return _w; }
    public int getHeight() { return _h; }
    public int getType() { return _type; }
    public void setRGB(int x, int y, int rgb) { _px[x + y * _w] = rgb; }
    public int getRGB(int x, int y) { return _px[x + y * _w]; }
    public WritableRaster getRaster() { return _raster; }
}

public abstract class Graphics {}

public class Graphics2D extends Graphics {
    private int[] _buf;
    private int _bw, _bh;
    private int _color = 0xFF000000;
    private int _stroke = 1;

    Graphics2D(int[] buf, int w, int h) { _buf = buf; _bw = w; _bh = h; }

    public void setColor(Color c) { _color = c.getRGB(); }
    public void setStroke(BasicStroke s) { _stroke = (int) s._width; if (_stroke < 1) _stroke = 1; }
    public void setFont(Font f) {}

    private void blend(int i, int c) {
        int a = c >>> 24;
        if (a == 0) return;
        if (a == 255) { _buf[i] = c; return; }
        int d = _buf[i];
        int r = (((c >> 16) & 255) * a + ((d >> 16) & 255) * (255 - a)) / 255;
        int g = (((c >> 8) & 255) * a + ((d >> 8) & 255) * (255 - a)) / 255;
        int b = ((c & 255) * a + (d & 255) * (255 - a)) / 255;
        _buf[i] = 0xFF000000 | (r << 16) | (g << 8) | b;
    }

    public boolean drawImage(Image img, int x, int y, ImageObserver o) {
        BufferedImage b = (BufferedImage) img;
        return drawImage(img, x, y, x + b._w, y + b._h, 0, 0, b._w, b._h, o);
    }

    public boolean drawImage(Image img, int x, int y, int w, int h, ImageObserver o) {
        BufferedImage b = (BufferedImage) img;
        return drawImage(img, x, y, x + w, y + h, 0, 0, b._w, b._h, o);
    }

    /* copie le rectangle source (sx1,sy1)-(sx2,sy2) dans (dx1,dy1)-(dx2,dy2), au plus proche voisin */
    public boolean drawImage(Image img, int dx1, int dy1, int dx2, int dy2,
                             int sx1, int sy1, int sx2, int sy2, ImageObserver o) {
        BufferedImage b = (BufferedImage) img;
        int dw = dx2 - dx1, dh = dy2 - dy1;
        if (dw <= 0 || dh <= 0) return true;
        boolean opaque = b._type == BufferedImage.TYPE_INT_RGB;
        int y0 = dy1 < 0 ? 0 : dy1, y1 = dy2 > _bh ? _bh : dy2;
        int x0 = dx1 < 0 ? 0 : dx1, x1 = dx2 > _bw ? _bw : dx2;
        int[] src = b._px;
        for (int y = y0; y < y1; y++) {
            int sy = sy1 + (y - dy1) * (sy2 - sy1) / dh;
            if (sy < 0 || sy >= b._h) continue;
            int srow = sy * b._w;
            int drow = y * _bw;
            for (int x = x0; x < x1; x++) {
                int sx = sx1 + (x - dx1) * (sx2 - sx1) / dw;
                if (sx < 0 || sx >= b._w) continue;
                int c = src[srow + sx];
                if (opaque) _buf[drow + x] = c | 0xFF000000;
                else blend(drow + x, c);
            }
        }
        return true;
    }

    public void fillRect(int x, int y, int w, int h) {
        int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
        int x1 = x + w > _bw ? _bw : x + w, y1 = y + h > _bh ? _bh : y + h;
        for (int j = y0; j < y1; j++)
            for (int i = x0; i < x1; i++) blend(j * _bw + i, _color);
    }

    /* contour centré sur le bord, épaisseur = largeur du trait */
    public void drawRect(int x, int y, int w, int h) {
        int s = _stroke, o = s / 2;
        fillRect(x - o, y - o, w + s, s);
        fillRect(x - o, y + h - o, w + s, s);
        fillRect(x - o, y - o + s, s, h - s);
        fillRect(x + w - o, y - o + s, s, h - s);
    }

    public void drawString(String str, int x, int y) {
        int top = y - 7;
        for (int k = 0; k < str.length(); k++) {
            int ch = str.charAt(k);
            if (ch < 32 || ch > 126) ch = '?';
            for (int r = 0; r < 8; r++) {
                int bits = FontData.GLYPHS[(ch - 32) * 8 + r];
                int py = top + r;
                if (py < 0 || py >= _bh) continue;
                for (int c = 0; c < 8; c++) {
                    int px = x + k * 8 + c;
                    if ((bits & (0x80 >> c)) != 0 && px >= 0 && px < _bw) blend(py * _bw + px, _color);
                }
            }
        }
    }
}

public class Cursor {
    boolean _hidden;
    Cursor(boolean hidden) { _hidden = hidden; }
    public static Cursor getDefaultCursor() { return new Cursor(false); }
}

/* ponytail: tout curseur personnalisé est rendu invisible (le jeu utilise une image 1x1 transparente) */
public class Toolkit {
    private static Toolkit _tk = new Toolkit();
    public static Toolkit getDefaultToolkit() { return _tk; }
    public Cursor createCustomCursor(Image img, Point hotspot, String name) { return new Cursor(true); }
}

public class Component {
    Component _parent;
    int _w, _h;
    public int getWidth() { return _w; }
    public int getHeight() { return _h; }
    public void paint(Graphics g) {}
    public void repaint() {
        Component c = this;
        while (c != null && !(c instanceof JFrame)) c = c._parent;
        if (c != null) ((JFrame) c)._present();
    }
    public Toolkit getToolkit() { return Toolkit.getDefaultToolkit(); }
}

public class Container extends Component {
    ArrayList<Component> _children = new ArrayList<Component>();
    public Component add(Component c) {
        c._parent = this;
        c._w = _w;
        c._h = _h;
        _children.add(c);
        return c;
    }
}

public class JPanel extends Container {}

public class JFrame extends Container {
    public static final int EXIT_ON_CLOSE = 3;
    private String _title;
    private Container _content;
    private Cursor _cursor;
    volatile boolean _visible;
    volatile boolean _focused;
    private int[] _buf;
    private Graphics2D _g;
    ArrayList<KeyListener> _keyL = new ArrayList<KeyListener>();
    ArrayList<MouseListener> _mouseL = new ArrayList<MouseListener>();
    ArrayList<MouseMotionListener> _motionL = new ArrayList<MouseMotionListener>();
    ArrayList<FocusListener> _focusL = new ArrayList<FocusListener>();
    ArrayList<MouseWheelListener> _wheelL = new ArrayList<MouseWheelListener>();

    public JFrame(String title) {
        _title = title;
        _content = new Container();
        _content._parent = this;
        setSize(640, 480);
    }

    public void setTitle(String title) {
        _title = title;
        if (_visible) X11.setTitle(title);
    }

    public void setSize(int w, int h) {
        _w = w;
        _h = h;
        _content._w = w;
        _content._h = h;
        for (int i = 0; i < _content._children.size(); i++) {
            Component c = _content._children.get(i);
            c._w = w;
            c._h = h;
        }
    }

    public void setResizable(boolean b) {}
    public void setDefaultCloseOperation(int op) {}
    public void setLocationRelativeTo(Component c) {}
    public Container getContentPane() { return _content; }

    public void addKeyListener(KeyListener l) { _keyL.add(l); }
    public void addMouseListener(MouseListener l) { _mouseL.add(l); }
    public void addMouseMotionListener(MouseMotionListener l) { _motionL.add(l); }
    public void addFocusListener(FocusListener l) { _focusL.add(l); }
    public void addMouseWheelListener(MouseWheelListener l) { _wheelL.add(l); }

    public void setCursor(Cursor c) {
        _cursor = c;
        if (_visible) X11.setCursorHidden(c != null && c._hidden);
    }

    public void setVisible(boolean v) {
        if (!v || _visible) return;
        _buf = new int[_w * _h];
        _g = new Graphics2D(_buf, _w, _h);
        X11.open(_w, _h, _title);
        _visible = true;
        if (_cursor != null) X11.setCursorHidden(_cursor._hidden);
        new Thread(new EventPump(this)).start();
    }

    public boolean isShowing() { return _visible; }
    public boolean isFocused() { return _focused; }
    public Rectangle getBounds() { return new Rectangle(0, 0, _w, _h); }

    void _present() {
        if (!_visible) return;
        for (int i = 0; i < _content._children.size(); i++) _content._children.get(i).paint(_g);
        X11.putImage(_buf, _w, _h);
    }
}

/* Thread qui lit les événements X11 et appelle les écouteurs, comme l'EDT de Swing. */
class EventPump implements Runnable {
    private JFrame f;
    EventPump(JFrame f) { this.f = f; }

    public void run() {
        int[] ev = new int[4];
        while (true) {
            X11.nextEvent(ev);
            int t = ev[0];
            if (t == 1 || t == 2) {
                KeyEvent e = new KeyEvent(ev[1]);
                for (KeyListener l : f._keyL) {
                    if (t == 1) l.keyPressed(e);
                    else l.keyReleased(e);
                }
            } else if (t == 3 || t == 4) {
                MouseEvent e = new MouseEvent(ev[1], ev[2], ev[3]);
                for (MouseListener l : f._mouseL) {
                    if (t == 3) l.mousePressed(e);
                    else { l.mouseReleased(e); l.mouseClicked(e); }
                }
            } else if (t == 5) {
                MouseEvent e = new MouseEvent(0, ev[2], ev[3]);
                for (MouseMotionListener l : f._motionL) l.mouseMoved(e);
            } else if (t == 6 || t == 7) {
                MouseEvent e = new MouseEvent(0, ev[2], ev[3]);
                for (MouseListener l : f._mouseL) {
                    if (t == 6) l.mouseEntered(e);
                    else l.mouseExited(e);
                }
            } else if (t == 8 || t == 9) {
                f._focused = t == 8;
                FocusEvent e = new FocusEvent();
                for (FocusListener l : f._focusL) {
                    if (t == 8) l.focusGained(e);
                    else l.focusLost(e);
                }
            } else if (t == 10) {
                MouseWheelEvent e = new MouseWheelEvent(ev[2], ev[3], ev[1]);
                for (MouseWheelListener l : f._wheelL) l.mouseWheelMoved(e);
            } else if (t == 11) {
                System.exit(0);
            }
        }
    }
}

/* ponytail: coordonnées relatives à la fenêtre partout (Robot, MouseInfo, convertPointToScreen) */
public class MouseInfo {
    public static PointerInfo getPointerInfo() { return new PointerInfo(); }
}

public class PointerInfo {
    public Point getLocation() {
        int[] p = new int[2];
        X11.queryPointer(p);
        return new Point(p[0], p[1]);
    }
}

public class Robot {
    public Robot() {}
    public void mouseMove(int x, int y) { X11.warpPointer(x, y); }
}

public class SwingUtilities {
    public static void convertPointToScreen(Point p, Component c) {}
}

public class AWTException extends Exception {}
public class HeadlessException extends RuntimeException {}

public class AWTEvent {}

public class KeyEvent extends AWTEvent {
    public static final int VK_ENTER = 10, VK_BACK_SPACE = 8, VK_TAB = 9, VK_SHIFT = 16, VK_CONTROL = 17,
        VK_ALT = 18, VK_ESCAPE = 27, VK_SPACE = 32, VK_LEFT = 37, VK_UP = 38, VK_RIGHT = 39, VK_DOWN = 40,
        VK_COMMA = 44, VK_MINUS = 45, VK_PERIOD = 46, VK_SLASH = 47;
    public static final int VK_0 = 48, VK_1 = 49, VK_2 = 50, VK_3 = 51, VK_4 = 52, VK_5 = 53, VK_6 = 54,
        VK_7 = 55, VK_8 = 56, VK_9 = 57;
    public static final int VK_A = 65, VK_B = 66, VK_C = 67, VK_D = 68, VK_E = 69, VK_F = 70, VK_G = 71,
        VK_H = 72, VK_I = 73, VK_J = 74, VK_K = 75, VK_L = 76, VK_M = 77, VK_N = 78, VK_O = 79, VK_P = 80,
        VK_Q = 81, VK_R = 82, VK_S = 83, VK_T = 84, VK_U = 85, VK_V = 86, VK_W = 87, VK_X = 88, VK_Y = 89,
        VK_Z = 90;
    private int _code;
    public KeyEvent(int code) { _code = code; }
    public int getKeyCode() { return _code; }
}

public class MouseEvent extends AWTEvent {
    public static final int BUTTON1 = 1, BUTTON2 = 2, BUTTON3 = 3;
    private int _button, _x, _y;
    public MouseEvent(int button, int x, int y) { _button = button; _x = x; _y = y; }
    public int getButton() { return _button; }
    public int getX() { return _x; }
    public int getY() { return _y; }
    public Point getPoint() { return new Point(_x, _y); }
}

public class MouseWheelEvent extends MouseEvent {
    private int _units;
    public MouseWheelEvent(int x, int y, int units) { super(0, x, y); _units = units; }
    public int getUnitsToScroll() { return _units; }
    public int getWheelRotation() { return _units < 0 ? -1 : 1; }
}

public class FocusEvent extends AWTEvent {}

public interface KeyListener {
    void keyPressed(KeyEvent e);
    void keyReleased(KeyEvent e);
    void keyTyped(KeyEvent e);
}

public interface MouseListener {
    void mousePressed(MouseEvent e);
    void mouseReleased(MouseEvent e);
    void mouseClicked(MouseEvent e);
    void mouseEntered(MouseEvent e);
    void mouseExited(MouseEvent e);
}

public interface MouseMotionListener {
    void mouseMoved(MouseEvent e);
    void mouseDragged(MouseEvent e);
}

public interface FocusListener {
    void focusGained(FocusEvent e);
    void focusLost(FocusEvent e);
}

public interface MouseWheelListener {
    void mouseWheelMoved(MouseWheelEvent e);
}

public abstract class KeyAdapter implements KeyListener {
    public void keyPressed(KeyEvent e) {}
    public void keyReleased(KeyEvent e) {}
    public void keyTyped(KeyEvent e) {}
}

/* interface avec runtime/x11.c */
final class X11 {
    static native void open(int w, int h, String title);
    static native void setTitle(String title);
    static native void putImage(int[] px, int w, int h);
    static native void nextEvent(int[] ev);
    static native void warpPointer(int x, int y);
    static native void queryPointer(int[] out);
    static native void setCursorHidden(boolean hidden);
}
