# ADR-003: Licença AGPL-3.0

- Status: proposed (confirmar antes de publicar no GitHub)
- Data: 2026-12-15
- Aprovação: usuário

## Contexto
O JUCE 8 é distribuído sob AGPLv3 ou sob licença comercial. Um projeto aberto que usa o JUCE sem licença comercial precisa ser AGPLv3. O NAM Core (MIT), a Eigen (MPL-2.0) e o json.hpp (MIT) são compatíveis.

## Opções consideradas
1. **AGPL-3.0:** sem custo, mantém o projeto aberto; quem distribuir versões modificadas também precisa abrir o código.
2. **Licença comercial do JUCE (plano gratuito "Starter", com limite de receita):** permite outra licença (ex.: MIT) para o código do Timbrex, mas cria vínculo com os termos da JUCE.

## Decisão proposta
AGPL-3.0, com o arquivo `LICENSE` na raiz.

## Consequências
Dependências novas precisam ser compatíveis com AGPL (MIT, BSD, Apache-2.0, MPL-2.0 e LGPL são; licenças proprietárias não).

## Plano de reversão
Se o projeto virar produto comercial fechado, comprar licença comercial do JUCE e relicenciar o código próprio (todos os contribuidores precisam concordar).
