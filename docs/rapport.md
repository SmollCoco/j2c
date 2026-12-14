# Rapport : compilateur j2c

## 1. Objectif et contraintes

Le but est d'écrire un compilateur simple capable de produire un binaire qui fait tourner [Minecraft4k-Reversed](https://github.com/TheSunCat/Minecraft4k-Reversed). Ce jeu est un seul fichier Java de 1442 lignes. Il utilise Swing et AWT pour la fenêtre, des threads pour le rendu, `ArrayList`, `HashSet` et `Random`.

Contraintes du projet :

- le compilateur est écrit en C ;
- l'analyseur lexical et l'analyseur syntaxique sont écrits à la main, sans flex, bison ou ANTLR ;
- aucune bibliothèque externe en dehors de la bibliothèque standard du C (libc, libm, pthreads, qui font partie de la glibc) ;
- le fichier du jeu est compilé tel quel, sans modification.

Choix principal : `j2c` traduit le Java en C, puis appelle `gcc`. Le C sert de langage d'assemblage portable. On profite ainsi de l'optimiseur de gcc, et le travail du compilateur porte sur ce qui est propre à Java : les classes, la liaison dynamique, la surcharge, la gestion de la mémoire et la sémantique exacte des opérations.

## 2. Architecture

```
 lib/*.java  +  Minecraft4k.java
        |
        v
   [lexer.c]      texte  -> tokens
        |
        v
   [parser.c]     tokens -> classes, champs, méthodes, arbres syntaxiques
        |
        v
   [sema.c]       noms, types, surcharge, conversions, constantes, tables virtuelles
        |
        v
   [codegen.c]    arbres annotés -> un fichier C
        |
        v
   gcc -O2  +  runtime/jrt.h, natives.c, x11.c   ->   exécutable
```

| Fichier | Lignes | Rôle |
|---|---|---|
| `src/lexer.c` | 207 | analyse lexicale |
| `src/parser.c` | 725 | analyse syntaxique par descente récursive |
| `src/sema.c` | 1133 | analyse sémantique |
| `src/codegen.c` | 1014 | génération de C |
| `src/main.c`, `util.c`, `j2c.h` | 460 | pilote, utilitaires, structures communes |
| `runtime/` | 961 | modèle objet, méthodes natives, client X11 |
| `lib/` | 895 | bibliothèque Java écrite dans le sous-ensemble |

La bibliothèque Java (`lib/`) est compilée par `j2c` à chaque compilation, avec le programme. Seules les méthodes marquées `native` sont écrites en C. `ArrayList`, `HashSet`, `Random`, `Graphics2D`, `JFrame` et la boucle d'événements sont donc du Java compilé par notre propre compilateur.

## 3. Analyse lexicale

`lex()` transforme le texte en un tableau de tokens terminé par `TK_EOF`. Elle reconnaît les identifiants, les mots-clés, les littéraux (entiers décimaux, hexadécimaux, octaux et binaires, suffixes `L`, `f`, `d`, flottants, caractères et chaînes avec leurs échappements, `\uXXXX` compris) et les opérateurs. Les commentaires sont ignorés.

Les identifiants et les opérateurs sont internés (`intern()`) : deux chaînes égales ont la même adresse, ce qui permet de comparer des noms par simple égalité de pointeurs dans tout le compilateur.

Un détail concerne les génériques. Dans `ArrayList<ArrayList<String>>`, la fin `>>` doit fermer deux listes de paramètres alors que dans `a >> 2` c'est un décalage. Le lexer ne produit donc jamais `>>` ni `>>>`. Il émet des `>` séparés et marque chaque token qui suit le précédent sans espace (`adj`). Le parser recolle deux ou trois `>` adjacents quand il attend un opérateur de décalage.

## 4. Analyse syntaxique

Le parser est une descente récursive classique. Les expressions sont analysées par niveaux de priorité : affectation, ternaire, `||`, `&&`, `|`, `^`, `&`, égalité, comparaison et `instanceof`, décalages, addition, multiplication, unaires et casts, suffixes (`.`, `[]`, appels, `++`).

Trois ambiguïtés de Java sont levées par une lecture spéculative : on mémorise la position, on essaie une règle, et on revient en arrière si elle échoue.

- Déclaration ou expression : une instruction qui commence par `Type identifiant` est une déclaration de variable. `looks_like_decl()` essaie de lire un type puis regarde si un identifiant suit.
- Cast ou parenthèses : `(Type) x` est un cast si le contenu est un type et si le token suivant peut commencer une opérande (identifiant, littéral, `(`, `!`, `this`, `new`...). Ainsi `(a) - b` reste une soustraction, comme dans javac.
- Génériques ou comparaison : `try_type()` lit `Nom<Args>` et échoue proprement sur `a < b`.

Le parser construit directement les structures `JClass`, `Field` et `Method`. Le corps des méthodes devient un arbre de `Node`. Les blocs `catch` sont lus puis ignorés (voir les limites).

Sous-ensemble accepté : classes et interfaces de premier niveau, héritage simple, interfaces multiples, classes génériques (paramètres effacés), constructeurs surchargés avec `this(...)` et `super(...)`, champs et méthodes statiques ou d'instance, blocs d'initialisation, `final`, `volatile`, `native`, annotations sans argument, tableaux multidimensionnels et initialiseurs, toutes les instructions usuelles (`if`, `while`, `do`, `for`, for-each, `switch`, `break` et `continue` avec étiquette, `return`, `try`, `throw`), `import static X.*`.

## 5. Analyse sémantique

### Résolution des noms

Un nom simple est cherché dans cet ordre : variable locale, champ de la classe ou d'une superclasse, champ statique d'une classe importée par `import static`, nom de classe, et enfin début d'un nom de paquetage. Les chaînes comme `java.awt.Cursor.getDefaultCursor()` sont donc résolues de gauche à droite : `java` puis `java.awt` sont des paquetages, `Cursor` est une classe, `getDefaultCursor` une méthode statique. Les classes sont désignées par leur nom simple : le paquetage est ignoré.

### Types et conversions

Chaque expression reçoit un type. Les conversions implicites de Java sont rendues explicites en insérant des noeuds dans l'arbre :

- élargissement des primitifs (`int` vers `float`, etc.) ;
- promotion numérique binaire (`int + float` donne `float`) et unaire (`byte` devient `int`) ;
- constante entière vers `byte`, `short` ou `char` si la valeur tient (`byte b = 2;`) ;
- boxing et unboxing (`input.contains(KeyEvent.VK_Q)` appelle `Integer.valueOf`).

### Surcharge

Les méthodes candidates sont collectées dans la classe, ses superclasses et ses interfaces. Comme dans la spécification de Java, une première phase n'accepte que l'élargissement et le sous-typage, la seconde ajoute le boxing. Parmi les méthodes applicables on garde la plus spécifique. Par exemple `Math.abs(x - 16)` choisit `abs(int)`, `Vec3.mult(c, 0xFF, c)` choisit `mult(Vec3, float, Vec3)` et `new Vec3(1)` choisit `Vec3(float)` plutôt que `Vec3(Vec3)`.

### Constantes

Les expressions constantes sont calculées à la compilation avec les règles de Java (débordement sur 32 ou 64 bits, calcul en simple précision pour `float`). Un champ `static final` initialisé par une constante devient lui-même une constante. C'est nécessaire pour les `case` : `case KeyEvent.VK_PERIOD:` ou `case AXIS_X:` doivent être des valeurs connues pour devenir un `switch` C.

### Sélecteurs et tables virtuelles

Chaque signature de méthode d'instance (nom et types des paramètres après effacement) reçoit un numéro global, le sélecteur. Chaque classe a une table de taille fixe indexée par sélecteur : la case contient la méthode la plus dérivée. Un même mécanisme sert aux appels virtuels et aux appels d'interface, sans recherche à l'exécution. La table est plus grande qu'une table virtuelle classique (122 cases par classe pour le jeu), ce qui reste négligeable pour 67 classes.

## 6. Génération de code

### Modèle objet

Chaque classe devient une structure C qui reprend les champs de ses ancêtres dans le même ordre, puis les siens. Un pointeur vers une sous-classe peut donc être lu comme un pointeur vers la superclasse.

```c
struct C_Vec3 {
    jobj h;            /* table virtuelle + compteur de références */
    float f_Vec3_x;
    float f_Vec3_y;
    float f_Vec3_z;
};
```

Un appel virtuel lit la case de la table puis appelle la fonction :

```c
((bool (*)(void *))(((jobj *)l_textureColor_229)->vt->tab[SEL_isZero_]))(l_textureColor_229)
```

Les méthodes statiques, privées, les constructeurs et les appels `super.m()` sont des appels directs.

### Mémoire : comptage de références

Le rendu du jeu crée environ 200 000 objets `Vec3` par image. Sans récupération de mémoire, le programme consommerait des centaines de Mo par seconde. Un ramasse-miettes classique doit parcourir les piles de tous les threads, ce qui est délicat sans bibliothèque. Nous avons choisi le comptage de références, déterministe et facile à générer :

- chaque objet porte un compteur, modifié de façon atomique car plusieurs threads partagent des objets ;
- une expression de type référence est soit possédée (+1 : résultat de `new`, d'un appel, d'une concaténation), soit empruntée (lecture d'une variable, d'un champ, d'une case de tableau) ;
- les variables locales, les champs et les cases de tableau possèdent leur valeur. Une affectation retient la nouvelle valeur puis libère l'ancienne ;
- les paramètres sont empruntés, sauf s'ils sont réaffectés dans la méthode : on les retient alors à l'entrée ;
- une méthode rend toujours une valeur possédée ;
- une valeur possédée utilisée comme opérande (par exemple `Vec3.fromRGB(...).x`) est rangée dans un temporaire, libéré à la fin de l'instruction ;
- quand le compteur tombe à zéro, le destructeur généré libère les champs de type référence puis la mémoire.

Exemple d'affectation générée pour `textureColor = new Vec3(1, 1, 1);` :

```c
({ struct C_Vec3 *_n529 = ({ struct C_Vec3 *_o530 = jv_alloc(sizeof(struct C_Vec3), &vt_Vec3);
                             K_Vec3_0(_o530, 1.0f, 1.0f, 1.0f); _o530; });
   struct C_Vec3 *_o529 = l_textureColor_229;
   l_textureColor_229 = _n529;
   jv_release(_o529);
   _n529; })
```

On voit aussi le travail de l'analyse sémantique : les arguments `int` sont devenus des constantes `float`.

Les variables locales d'un bloc sont déclarées en tête du bloc C et libérées à sa fin. `break`, `continue` et `return` deviennent des `goto` (ou un `return`) précédés de la libération des variables des blocs qu'ils quittent. Le compilateur tient pour cela une pile des blocs, boucles et `switch` ouverts. Les étiquettes Java (`continue OUTER;`, `break AXIS;`) se traduisent naturellement par des `goto`.

Mesure sur le jeu : la mémoire reste à 5,4 Mo après 2000 images.

### Sémantique exacte de Java

Le C ne garantit pas les mêmes résultats que Java dans plusieurs cas. Le code généré corrige chacun :

| Cas | Java | Traduction |
|---|---|---|
| débordement d'entier | modulo 2^32 | compilation avec `-fwrapv` |
| décalage `x << n` | `n` pris modulo 32 (ou 64) | `(x << (n & 31))` sur un non signé |
| `>>>` | décalage non signé | conversion en `uint32_t` |
| `(int) f` hors limites ou NaN | saturation, NaN donne 0 | fonction `jv_f2i` |
| `MIN_VALUE / -1`, division par 0 | résultat défini, exception | `jv_div32`, `jv_rem32` |
| `%` sur des flottants | reste | `fmodf`, `fmod` |
| ordre d'évaluation | de gauche à droite | évaluation dans des variables quand plusieurs opérandes ont des effets de bord |
| `Float.toString` | plus courte écriture exacte | réimplémenté dans `str_real` |

L'ordre d'évaluation a été révélé par les tests : `r.nextInt() + " " + r.nextInt(10)` tirait les nombres dans le mauvais ordre, car gcc évalue les arguments de droite à gauche.

## 7. Bibliothèque et runtime

### Bibliothèque Java

`lib/` contient les classes nécessaires au jeu et aux tests : `Object`, `String`, `Integer`, `Math`, `System`, `Thread`, `ArrayList`, `HashSet`, `Random`, `Graphics2D`, `BufferedImage`, `JFrame`, les événements et les écouteurs. `Random` reprend exactement l'algorithme de la JVM (générateur congruentiel sur 48 bits). Le monde et les textures du jeu sont donc identiques à ceux de la version Java : le test `worldgen` compare leur empreinte.

`Graphics2D` dessine en logiciel dans un tableau d'entiers : copie d'image avec mise à l'échelle, transparence, rectangles, et texte avec une police 8x8 extraite des polices console de Linux (`lib/fontdata.java`).

### Threads

`Thread.start()` crée un thread POSIX qui appelle la méthode `run()` de l'objet par la table virtuelle. Le jeu lance un thread de rendu par cœur. La boucle d'événements (`EventPump`) tourne dans son propre thread, comme l'EDT de Swing. `HashSet`, modifié par le thread d'événements et lu par le thread principal, est protégé par un verrou.

### Client X11 sans libX11

`runtime/x11.c` parle directement le protocole X11 sur le socket `/tmp/.X11-unix/X<n>` :

1. établissement de connexion, avec le cookie `MIT-MAGIC-COOKIE-1` lu dans `~/.Xauthority` s'il existe ;
2. création de la fenêtre, titre (`WM_NAME`, `_NET_WM_NAME`), taille fixe (`WM_NORMAL_HINTS`), fermeture propre (`WM_DELETE_WINDOW`) ;
3. affichage de chaque image par `PutImage`, découpée en bandes pour respecter la taille maximale d'une requête ;
4. curseur invisible fabriqué avec un pixmap 1x1 vide ;
5. lecture du pointeur (`QueryPointer`) et recentrage (`WarpPointer`) pour la vue à la souris ;
6. traduction des codes de touches X11 en codes `KeyEvent.VK_*` grâce à la table `GetKeyboardMapping`.

Le client ouvre deux connexions. La première crée la fenêtre et ne fait que recevoir les événements, dans le thread d'événements. La seconde sert au thread principal pour les images et les requêtes qui attendent une réponse. Chaque connexion n'a ainsi qu'un seul lecteur, et une réponse ne peut pas se mélanger à un événement.

## 8. Tests

### Tests système

`tests/run.sh` exécute chaque programme de `tests/` avec la JVM, le compile avec `j2c`, et compare les deux sorties octet par octet.

| Test | Contenu |
|---|---|
| `objects` | héritage, classes abstraites, interfaces, `super`, `this(...)`, `instanceof`, casts, ordre d'initialisation statique |
| `control` | `switch` avec retombée, étiquettes, `do/while`, for-each, retour au milieu de boucles imbriquées, court-circuit |
| `numbers` | débordements, décalages, divisions négatives, conversions saturées, opérateurs composés sur `byte` et `char`, affichage des flottants |
| `collections` | `ArrayList`, `HashSet` avec boxing, séquences de `Random`, méthodes de `String` |
| `memory` | 6 millions d'allocations, listes chaînées, tableaux d'objets, paramètres réaffectés |
| `vec3` | la classe `Vec3` du jeu et le calcul des couleurs du ciel |
| `worldgen` | génération du monde et des textures du jeu (empreinte comparée à la JVM) |

Résultat : 7 tests sur 7 identiques à la JVM.

### Vérification du jeu

- Le monde et l'atlas de textures ont la même empreinte qu'avec la JVM.
- `J2C_DUMP` enregistre une image sans ouvrir de fenêtre : on y voit le terrain, les arbres, les ombres, le soleil, le brouillard, l'inventaire et le texte.
- Dans une vraie fenêtre (XWayland sous niri), le compteur du jeu affiche 111 images par seconde (9 ms de rendu). La boucle principale, ralentie par les pauses prévues dans le code du jeu, affiche une image toutes les 19 ms. L'envoi d'une image au serveur prend 1,3 ms.
- La mémoire reste stable (5,4 Mo).

## 9. Limites connues

- Les exceptions ne sont pas levées : les blocs `catch` sont ignorés, et une erreur d'exécution (division par zéro, `throw`) affiche un message puis arrête le programme. Le jeu n'en dépend pas.
- Pas de classes internes, anonymes ou locales, pas de lambdas, d'`enum`, de varargs ni de méthodes génériques.
- Les génériques sont effacés : un paramètre de type vaut `Object`.
- Le comptage de références ne libère pas les cycles d'objets. Le jeu n'en crée que pour la fenêtre, qui vit jusqu'à la fin.
- La lecture d'un champ partagé entre threads n'est pas protégée pendant qu'un autre thread le remplace. Java le tolère grâce à son ramasse-miettes, nous non. Le jeu ne remplace pas ces champs pendant le rendu.
- Les classes sont initialisées toutes au démarrage (bibliothèque puis programme), et non au premier usage comme dans la JVM.
- Les indices de tableau ne sont vérifiés qu'avec l'option `--checks`.
- Sous Wayland, le recentrage du pointeur dépend de XWayland : si le compositeur le refuse, la vue à la souris s'arrête au bord de l'écran.
