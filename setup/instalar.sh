#!/bin/sh
# Copia a configuração de agentes, CI e VS Code para as pastas certas.
# Uso (na raiz do projeto): sh setup/instalar.sh
set -e
cd "$(dirname "$0")/.."
for d in claude github vscode; do
    mkdir -p ".$d"
    cp -R "setup/$d/." ".$d/"
    echo "  .$d/ instalado"
done
echo "Pronto. Confira e depois apague a pasta setup/ (rm -rf setup)."
