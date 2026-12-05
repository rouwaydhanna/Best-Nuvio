#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
flags=(-O1 -g -Wall -Wextra -Isrc -Wno-macro-redefined -Wno-deprecated-declarations)
if [ "${SANITIZE:-0}" = 1 ]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
# syncprog.c talks to the account through sessao_rpc and to the app through
# progresso.c and catalogo.c; the test provides sessao_rpc, dados_*, perfis_ativo
# and the two catalog functions. js.c/jsw.c are the real ones — the contract is
# the text.
cc ${flags[@]+"${flags[@]}"} src/syncprog.c src/progresso.c src/js.c src/jsw.c tests/syncprog.c -o /tmp/nuvio-syncprog-tests
/tmp/nuvio-syncprog-tests
