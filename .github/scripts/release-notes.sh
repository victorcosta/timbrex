#!/bin/sh
# Confere a tag de uma versão e imprime as notas dela, tiradas do CHANGELOG.md. Uso: release-notes.sh v0.2.0
set -eu

tag=$1
version=$(sed -n 's/^project(Timbrex VERSION \([0-9][0-9.]*\) .*/\1/p' CMakeLists.txt)

if ! printf '%s\n' "$tag" | grep -Eq '^v[0-9]+\.[0-9]+\.[0-9]+$'; then
    echo "::error::A tag precisa ser vX.Y.Z: $tag" >&2
    exit 1
fi
if [ "$tag" != "v$version" ]; then
    echo "::error::A tag $tag não bate com a versão $version do CMakeLists.txt" >&2
    exit 1
fi

# Do título "## [X.Y.Z]" até o próximo "## ", sem as linhas vazias do começo.
notes=$(awk -v title="## [$version]" '/^## /{ on = index($0, title) == 1; next } on && (NF || seen) { seen = 1; print }' CHANGELOG.md)
if [ -z "$notes" ]; then
    echo "::error::O CHANGELOG.md não tem notas para a versão $version" >&2
    exit 1
fi
printf '%s\n' "$notes"
