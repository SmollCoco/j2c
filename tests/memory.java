// Comptage de références : beaucoup d'allocations, réaffectations, listes chaînées, tableaux d'objets.
public class Memory {
    static Node head;

    public static void main(String[] args) {
        long sum = 0;
        for (int i = 0; i < 3000000; i++) {
            Node a = new Node(i, null);
            Node b = new Node(i * 2, a);
            a = b;
            sum += a.next.value + b.value;
        }
        System.out.println("boucle: " + sum);

        for (int round = 0; round < 50; round++) {
            head = null;
            for (int i = 0; i < 10000; i++) head = new Node(i, head);
        }
        int len = 0;
        for (Node n = head; n != null; n = n.next) len++;
        System.out.println("liste: " + len);
        head = null;

        Node[] arr = new Node[1000];
        for (int round = 0; round < 1000; round++)
            for (int i = 0; i < arr.length; i++) arr[i] = new Node(round + i, arr[(i + 1) % arr.length]);
        long t = 0;
        for (Node n : arr) t += n.value;
        System.out.println("tableau: " + t);

        String s = "";
        for (int i = 0; i < 2000; i++) s = s + (i % 10);
        System.out.println("chaîne: " + s.length());
        System.out.println("param: " + reassign(new Node(7, null)));
    }

    static int reassign(Node n) {
        n = new Node(n.value + 1, n);
        return n.value + n.next.value;
    }
}

class Node {
    int value;
    Node next;
    Node(int value, Node next) { this.value = value; this.next = next; }
}
