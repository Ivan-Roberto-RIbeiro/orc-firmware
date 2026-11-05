# AGENTS.md

## Project
Zephyr/NCS firmware for Tiresias DK.

## Agent Rules
- Never run builds, flash commands, or hardware tests. The developer does those manually.
- Keep changes scoped to the requested files/behavior.
- Prefer compile-time/devicetree configuration over runtime parsing when simple.
- Preserve existing Zephyr style and error handling patterns.
- Do not rewrite public APIs unless explicitly requested.
- Do not revert unrelated worktree changes.

## Useful Checks
Allowed:
- `git diff --check`
- `clang-format -i <edited files>`
- `rg`/`sed`/`git diff` for inspection

Not allowed unless explicitly requested:
- `west build`
- `cmake --build`
- `ninja`
- flashing/debugging commands

## Contexto persistente e documentação obrigatória por IA

Por solicitação do usuário, leia [resumo_agente.md](resumo_agente.md) antes de
trabalhar neste projeto. Toda intervenção de IA deve ser registrada no projeto:
objetivo, arquivos/comportamentos alterados, parâmetros antes/depois com unidades
e motivo, bibliotecas/drivers e versões verificadas ou faixas declaradas,
impactos entre projetos, verificações feitas, limitações e pendências.
Atualize o resumo e os documentos técnicos afetados em `docs/`, acrescentando
uma entrada de histórico antes de entregar. Não declare testes que não executou.
Se a mudança afetar firmware/workstation/gateway, sincronize a documentação dos
projetos afetados quando autorizado ou registre a sincronização pendente.
Esta regra não autoriza builds, flash ou testes vedados pelo usuário/AGENTS.
