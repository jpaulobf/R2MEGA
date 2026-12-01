# R2MEGA

<div align="center">
  <img src="https://github.com/jpaulobf/R2MEGA/blob/main/assets/r2mega.png" height="380"/>
</div>

<br>

O **R2MEGA** é um emulador de **Sega Mega Drive / Genesis** para revisitar os
jogos do console no computador. Dá para jogar sozinho ou em dupla, usar
teclado ou controle e ajustar a imagem e o som do seu jeito.

## O que melhorou

- **Mais jogos funcionando.** *Beyond Oasis* agora abre, *Blades of Vengeance*
  passa da tela de título e a tela dividida de *Bonanza Bros.* foi corrigida.
- **Mais opções de imagem.** A janela se ajusta ao jogo. Você pode aumentar a
  imagem mantendo os pixels bem definidos, suavizá-la ou usar linhas de
  varredura para lembrar uma TV de tubo.
- **Som estéreo com volume ajustável.** Dá para mudar o volume geral ou
  ajustar e silenciar canais de som individualmente.

O emulador segue em desenvolvimento. Na versão 0.3.5, todos os 23 títulos e
variantes adicionados à lista na letra B chegaram à primeira fase ou ao
primeiro trecho jogável nos testes.
Veja as observações de cada jogo na [lista de compatibilidade](COMPATIBILITY_LIST.md)
e acompanhe as mudanças por versão no [changelog](CHANGELOG.md).

## Como jogar

Baixe o pacote para Windows ou Linux, extraia o arquivo e abra o emulador.
Os downloads ficam na [página de versões do R2MEGA](https://github.com/jpaulobf/R2MEGA/releases).

- Use **File > Open...** ou **Ctrl+O** para abrir uma ROM em `.md`, `.gen`,
  `.bin`, `.smd` ou um `.zip` com uma ROM compatível. O seletor abre na pasta
  do último jogo carregado.
- **File > Recent Files** reabre até dez jogos recentes. Pressione **F12**
  para reiniciar o jogo atual ou use **File > Unload** para voltar à tela inicial.
- Para acelerar o jogo, ative **Hacks > Enable Fast-Forward** e segure **Tab**.

## Controles

Os dois jogadores começam com o teclado, usando o esquema de três botões
do Mega Drive.

| Função | Jogador 1 | Jogador 2 |
| --- | --- | --- |
| Direções | W, S, A, D | Setas |
| A | J | Z |
| B | K | X |
| C | L | C |
| Start | Enter | 1 |

Para usar um controle, escolha o jogador em **Input > Player Controller** e
selecione **Joystick**. Use o direcional ou o analógico esquerdo para se mover.
Os botões da esquerda, de baixo e da direita correspondem a A, B e C. O botão
Start funciona como no console.

Para trocar as teclas, abra **Input > Configure Keyboard...** e clique em
**Save** para guardar suas preferências. **Default** restaura as teclas
originais no diálogo.

## Imagem e som

- **Tamanho da janela.** No menu **Display**, escolha de **1X** a **5X** ou
  use os atalhos de **Ctrl+1** a **Ctrl+5**.
- **Nitidez.** **Display > Integer Scaling** vem ativado e mantém os pixels
  do mesmo tamanho ao ampliar a imagem. **Bilinear Filter** suaviza a imagem
  ampliada.
- **Efeito de TV de tubo.** Ative **Display > Scanlines** e ajuste a
  intensidade em **Scanline Levels**.
- **Sincronização com o monitor.** **Display > VSync** vem ativado e ajuda a
  evitar cortes na imagem durante o movimento.
- **Volume.** No menu **Audio**, ajuste o volume geral em **Master** ou use
  **Mute** para silenciar. Você também pode ajustar cada canal individualmente.

<details>
<summary>Compilação e testes para quem desenvolve</summary>

### Compilação

Requer CMake 3.16+, compilador C++17 e Git. A configuração gráfica obtém zlib,
SDL3 e Dear ImGui na primeira execução.

```sh
cmake -S . -B build -DR2MEGA_BUILD_GUI=ON
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

Para compilar somente o núcleo, use `-DR2MEGA_BUILD_GUI=OFF`.

### Auditoria do MC68000

O alvo `m68k_vector_runner` executa os vetores independentes com a CPU isolada.
Baixe os dois arquivos ZIP nas revisões usadas pela auditoria e salve-os como
`build/680x0.zip` e `build/m68000.zip`.
[SingleStepTests/680x0](https://github.com/SingleStepTests/680x0/archive/e0d5ece9670205cc84a0101081837deb446f86a3.zip)
e [SingleStepTests/m68000](https://github.com/SingleStepTests/m68000/archive/64b253116a3de04aaac4346c43680960dc9b67e5.zip).

```sh
cmake --build build --target m68k_vector_runner --config Debug
python tests/m68000_matrix.py --runner build/m68k_vector_runner --680x0 build/680x0.zip --mame build/m68000.zip --output build/m68000.csv
```

Em Windows, passe o caminho do `m68k_vector_runner.exe`, na subpasta `Debug`
se o gerador CMake usar múltiplas configurações. Use `--opcode 4e76` para
executar apenas os casos de um opcode. O CSV contém as 65.536 palavras, os
totais por fonte e o primeiro caso divergente por opcode.

</details>

## Licença

GNU GPL v3.0. Consulte [LICENSE](LICENSE).

O YM2612 usa [ymfm](https://github.com/aaronsgiles/ymfm/tree/81aec25ccbb98f4873a255f7551ac4dadac59b4a),
de Aaron Giles, sob [licença BSD de 3 cláusulas](third_party/ymfm/LICENSE).
Os pacotes binários incluem essa licença como `LICENSE-ymfm`.
