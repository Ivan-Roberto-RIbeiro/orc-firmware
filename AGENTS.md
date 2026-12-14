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

Por solicitação do usuário, leia [context_prompt.md](context_prompt.md) antes de
trabalhar neste projeto (skill `/contexto-ler`); a referência técnica de hardware
e protocolo fica em [docs/contexto-tecnico.md](docs/contexto-tecnico.md).
Toda intervenção de IA deve ser registrada no topo de
[docs/ai-log.md](docs/ai-log.md): objetivo, arquivos/comportamentos alterados,
parâmetros antes/depois com unidades e motivo, bibliotecas/drivers e versões
verificadas ou faixas declaradas, impactos entre projetos, verificações feitas,
limitações e pendências. Atualize os documentos técnicos afetados em `docs/` e,
ao fim, o `context_prompt.md` (skill `/atualizar-contexto`) antes de entregar. Não declare testes que não executou.
Se a mudança afetar firmware/workstation/gateway, sincronize a documentação dos
projetos afetados quando autorizado ou registre a sincronização pendente.
Esta regra não autoriza builds, flash ou testes vedados pelo usuário/AGENTS.
