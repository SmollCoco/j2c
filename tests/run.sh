#!/bin/sh
# Tests système : chaque tests/*.java est exécuté par la JVM puis compilé par j2c ;
# les deux sorties doivent être identiques.
cd "$(dirname "$0")/.." || exit 1
mkdir -p tests/out
pass=0
fail=0
for f in tests/*.java; do
    name=$(basename "$f" .java)
    want=tests/out/$name.want
    got=tests/out/$name.got
    if ! java "$f" > "$want" 2>&1; then
        echo "ÉCHEC  $name (la JVM refuse le test)"
        fail=$((fail + 1))
        continue
    fi
    if ! ./j2c --checks -o "tests/out/$name" "$f" 2> "tests/out/$name.err"; then
        echo "ÉCHEC  $name (compilation)"
        sed 's/^/        /' "tests/out/$name.err" | head -5
        fail=$((fail + 1))
        continue
    fi
    timeout 20 "tests/out/$name" > "$got" 2>&1
    if cmp -s "$want" "$got"; then
        echo "ok     $name"
        pass=$((pass + 1))
    else
        echo "ÉCHEC  $name (sortie différente)"
        diff "$want" "$got" | head -8 | sed 's/^/        /'
        fail=$((fail + 1))
    fi
done
echo "$pass réussis, $fail échoués"
[ "$fail" -eq 0 ]
