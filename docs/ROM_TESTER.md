# R2MEGA RomTester

Na pasta `build`, execute `.\R2MEGA-RomTester.exe` para testar a pasta inteira. Para começar com uma amostra, use um destes comandos no PowerShell.

```powershell
.\R2MEGA-RomTester.exe --filter "Madden NFL"
.\R2MEGA-RomTester.exe --limit 10 --seconds 30
.\R2MEGA-RomTester.exe --filter "Sonic" --strategy observe --jobs 1
```

O caminho padrão fica em `Options::directory`, em [RomTester.cpp](../tools/RomTester.cpp). A ferramenta lê os arquivos ZIP, MD, GEN, SMD e BIN diretamente em `E:\Entretenimento\Emuladores\Roms\SMD\USA`, em ordem de nome e sem percorrer subpastas. Cada ZIP usa a primeira ROM compatível. Edições e arquivos duplicados contam separadamente.

## Relatório

Abra o HTML mais recente em `USA\output`. A página funciona offline. Mantenha a pasta `images` ao lado dos HTMLs ao copiar o relatório. Cada execução cria um relatório datado e novos PNGs. Durante o lote, recarregue a página para ver os jogos concluídos.

A busca filtra por nome ou código de produto. Use os filtros de status, clique em uma imagem para ampliá-la e use as setas para navegar pelas capturas dos jogos visíveis. Esc fecha a ampliação.

- **Falhas** identifica erros de leitura, execução, gravação de capturas ou HALT do 68000.
- **Revisar** indica uma suspeita. Confira se a imagem corresponde a um menu, transição ou cena silenciosa. O diagnóstico considera exceções dos vetores 2 a 4, ausência de áudio, falta de resposta visual e sinais de travamento no final do teste.
- **Sem alertas** significa que os indicadores não apontaram problemas. Confira as imagens para distinguir partida, demonstração e menu. A lista de compatibilidade continua manual.

A ferramenta verifica o áudio sem reproduzi-lo. A cada 60 quadros, compara a imagem com a amostra anterior. Em momentos selecionados, repete um segundo sem controle a partir de uma cópia do estado e compara as imagens finais. Os estados são temporários e não sobrescrevem os saves do emulador.

## Opções

| Opção | Padrão | Uso |
| --- | --- | --- |
| `--rom-dir` | Pasta USA | Pasta de entrada |
| `--output` | `output` na entrada | Destino dos HTMLs e da subpasta `images` |
| `--filter` | Todos | Trecho do nome do arquivo |
| `--limit` | Todos | Quantidade máxima após o filtro |
| `--jobs` | 3 | De 1 a 16 ROMs simultâneas |
| `--seconds` | 90 | De 1 a 600 segundos emulados por ROM |
| `--strategy` | `auto` | Sequência do controle de três botões do jogador 1 |

A estratégia `auto` começa com Start, tenta confirmar opções com A e alterna direções e botões. Use `start` para repetir Start ou `a`, `b` e `c` para alternar Start com um botão específico. Use `observe` para assistir à abertura sem comandos.

As capturas ocorrem aos 3, 10, 20, 30, 45, 60 e 90 segundos, até a duração escolhida, e no encerramento. Um lote concluído retorna código zero mesmo que alguns jogos falhem. Consulte o HTML para ver os resultados individuais.

Para compilar a partir da raiz com o CMake já configurado, use `cmake --build build --target R2MEGA-RomTester`. O alvo também funciona com `R2MEGA_BUILD_GUI=OFF`.
