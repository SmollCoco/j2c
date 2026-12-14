# j2c : un compilateur Java vers exécutable natif

`j2c` compile un sous-ensemble de Java en C, puis appelle `gcc` pour produire un exécutable Linux. Il compile sans modification le jeu [Minecraft4k-Reversed](https://github.com/TheSunCat/Minecraft4k-Reversed) (`game/Minecraft4k.java`) et le binaire obtenu se joue dans une vraie fenêtre.

Le compilateur et le runtime n'utilisent que la bibliothèque standard du C (libc, libm, pthreads). La fenêtre est ouverte en parlant directement le protocole X11 sur un socket, sans libX11 ni SDL.

## Prérequis

- Linux avec `gcc`
- un serveur X11 ou XWayland (variable `DISPLAY` définie)
- Java (`java`) seulement pour lancer les tests : il sert de référence

## Compiler et jouer

```sh
make            # construit le compilateur ./j2c puis le jeu ./minecraft4k
./minecraft4k
```

Commandes du jeu :

| Action | Touche |
|---|---|
| Se déplacer | W A S D |
| Sauter | Espace |
| Casser un bloc | clic gauche |
| Poser un bloc | clic droit |
| Changer de bloc | molette |
| Résolution plus fine / plus grossière | `.` / `,` |

## Compiler un autre programme

```sh
./j2c -o prog Prog.java     # produit l'exécutable ./prog
./prog
```

Options :

| Option | Effet |
|---|---|
| `-o FICHIER` | nom de l'exécutable (par défaut `a.out`) |
| `-S` | écrit seulement le C généré |
| `-k` | garde le C généré à côté de l'exécutable (`FICHIER.c`) |
| `-g` | compile sans optimisation, avec les symboles de débogage |
| `--checks` | vérifie les indices de tableau à l'exécution |
| `-v` | affiche la commande `gcc` utilisée |

Variables d'environnement utiles à l'exécution :

| Variable | Effet |
|---|---|
| `J2C_DUMP=image.ppm` | n'ouvre pas de fenêtre, enregistre l'image numéro `J2C_DUMP_FRAME` (30 par défaut) puis quitte |
| `J2C_STATS=1` | affiche le temps moyen par image toutes les 100 images |

## Tests

```sh
make test
```

Chaque fichier `tests/*.java` est exécuté par la JVM, puis compilé par `j2c`. Les deux sorties doivent être identiques octet par octet.

## Organisation

```
src/        le compilateur (lexer, parser, analyse sémantique, génération de C)
lib/        la bibliothèque Java (java.lang, java.util, java.awt, javax.swing) écrite dans le sous-ensemble
runtime/    le C qui accompagne chaque programme : objets, chaînes, threads, client X11
game/       Minecraft4k.java, copié sans modification
tests/      programmes de test et script de comparaison avec la JVM
docs/       rapport du projet
```

Le fonctionnement interne, les choix de conception et les limites sont décrits dans [docs/rapport/rapport.pdf](docs/rapport/rapport.pdf).
