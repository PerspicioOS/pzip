#!/bin/sh
# Linha de comando de ponta a ponta, sem tela.
set -eu
P=$1
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT; cd "$D"
fail() { echo "FALHOU: $1" >&2; exit 1; }
code() { want=$1; shift; got=0; "$@" >/dev/null 2>&1 </dev/null || got=$?; [ "$got" = "$want" ] || fail "código $got em vez de $want: $*"; }

[ "$("$P" --version)" = "pzip 0.1.1" ] || fail version
"$P" --help | grep -q -- --extract-here || fail help
mkdir -p docs/sub; echo um > docs/um.txt; echo dois > docs/sub/dois.txt; echo solto > solto.txt
for e in zip 7z tar tar.gz tar.xz tar.bz2; do
    code 0 "$P" --compress "x.$e" docs solto.txt
    code 3 "$P" --compress "x.$e" docs
    code 0 "$P" --extract-to "out-$e" "x.$e"
    diff -r docs "out-$e/docs" || fail "$e"
    code 3 "$P" --extract-to "out-$e" "x.$e"
    code 0 "$P" --overwrite --extract-to "out-$e" "x.$e"
done
mkdir aqui; cp x.zip aqui/pacote.zip; code 0 "$P" --extract-here aqui/pacote.zip
[ -f aqui/pacote/docs/um.txt ] || fail "extrair aqui"
printf 'abc\n' | "$P" --password-stdin -c s.7z docs >/dev/null
code 3 "$P" -t s s.7z
printf 'abc\n' | "$P" --password-stdin -t s s.7z >/dev/null; diff -r docs s/docs || fail senha
code 2 "$P" --nada; code 2 "$P" -x; code 2 "$P" -c x.rar docs; code 2 "$P" -l 12 -c y.zip docs; code 3 "$P" -x nada.zip
echo "linha de comando: certo"
