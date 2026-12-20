# Changelog

Todas as mudanças notáveis do R2MEGA são documentadas aqui.

## Em desenvolvimento

- Adicionado **Profiles** com perfis globais e por ROM, restauração manual ou automática e restauração dos padrões de fábrica. Os atalhos **Ctrl+Shift+E** e **Ctrl+Shift+G** salvam os perfis.
- Em **File**, o carregamento automático do último save-state pode ser ativado para todos os jogos ou apenas para a ROM atual. As duas opções começam desligadas.
- Corrigida a reinicialização da placa ao alterar a região do console com um jogo aberto.

- O menu **Display > Shaders** do Windows oferece None, Gauss Scanlines, HQ2, CRT, CRT 3D e ScaleFX. O Gauss Scanlines se adapta aos modos H32 e H40. A seleção permanece ativa ao trocar de renderizador.

- O R2MEGA recria a janela nativa ao trocar de renderizador para evitar falhas de OpenGL para Vulkan e congelamentos da imagem ao voltar ao Software. Se um driver falhar, o menu permite tentar novamente.

- O YM2612 verifica os próximos eventos sem consultar o sintetizador a cada clock. O mixer separa o acúmulo dos níveis de FM e PSG da emissão de amostras a 48 kHz. O benchmark `--fm` ativa os seis canais FM e verifica a repetibilidade do PCM estéreo.
- O VDP usa rotinas especializadas para compor os planos A, B e Window com e sem captura de transparência. A composição continua pixel a pixel e lê a paleta durante a exibição.
- O scheduler agrupa ciclos mestres também com overclock do 68000, respeitando as bordas do YM2612 e da Z80 e os slots do VDP. O benchmark aceita `--z80` seguido da porcentagem do clock do 68000 (100 a 200).
- O 68000 continua pré-buscas, desvios, LEA e operações rápidas longas sem voltar ao decodificador a cada ciclo. Um novo teste cobre uma interrupção de nível 7 durante a espera por DTACK no destino de um desvio.
- A Z80 agenda a busca M1, leituras sequenciais, saltos JR tomados e ciclos de porta imediatos com menos repetições da decodificação. Instruções simples terminam na própria busca M1. A execução continua T-state por T-state e o formato de save state permanece na versão 14.
- O benchmark de núcleo aceita `--z80` para executar a Z80 junto ao 68000 e exibe o hash do estado final.

- O VDP busca os nomes e padrões dos planos A, B e Window em etapas separadas. A composição por pixel mantém as cores da CRAM ao vivo. O formato v14 preserva as buscas parciais durante save states e rewind.
- A FIFO do VDP grava o byte baixo e o alto da VRAM em slots separados. O formato v14 preserva escritas parciais. O modo de 128 KiB permite escritas de um byte por slot na VRAM de 64 KiB pela CPU e pelo DMA de barramento.
- O contador H usa tabelas próprias para H32 e H40, incluindo o divisor variável no sincronismo. O VDP atualiza V e H-INT antes dos últimos pixels da linha e sinaliza V-INT quando H volta a zero.
- O VDP avalia a lista da próxima linha, busca X e atributos em slots separados e lê os padrões por tile no HBlank. Os ciclos internos ainda são aproximados. O formato v14 preserva as três fases durante save states e rewind.
- O cache da SAT preserva Y, tamanho e elos nas mudanças de base. O mascaramento de sprites considera X e o orçamento de pixels da linha anterior em H32 e H40.
- O VDP captura H/V na ativação do bit 1 de R0 e indica VBlank com a exibição desligada. O DMA libera o 68000 após enfileirar a última palavra. A FIFO continua gravando nos slots de vídeo.
- A porta de dados do VDP usa pré-busca temporizada. O 68000 aguarda os slots de leitura, inclusive nos acessos por byte e pelos espelhos. Os save states v14 e o rewind preservam leituras em andamento. O emulador aceita somente o formato v14.
- Corrigidas a leitura de VRAM de 8 bits, a seleção da VSRAM fora dos 40 endereços físicos, as vias de byte na cópia DMA e a interação do DMA Fill com a FIFO.
- O scheduler agrupa clocks entre acessos da FIFO e da DMA do VDP em H32 e H40. A placa continua processando cada transferência no clock previsto e renderizando ponto a ponto.
- O MC68000 agora registra a tentativa de busca em destino ímpar de BRA, Bcc e DBcc. O quadro de exceção preserva o PC da etapa correspondente e DBcc conserva o contador nessa falha.
- MUL e DIV executam a indexação antes da pré-busca e sinalizam leituras desalinhadas no barramento, mantendo os ciclos totais.
- Adicionados um benchmark opcional de emulação e apresentação e uma comparação por vetor das suítes externas do MC68000.

## v0.5.4 — Emulação em duas threads e seleção de renderizador

- A emulação pode avançar em uma segunda thread enquanto a janela apresenta o quadro anterior. O núcleo mantém a ordem dos ciclos e a renderização dot a dot. Com o disassembler aberto, a execução segue sequencial.
- Em um teste sem limitador com **Sonic the Hedgehog** e renderização por software, a taxa passou de 61,80 para 72,07 FPS (+16,6%) ao apresentar todos os quadros. Com Direct3D 11, as duas versões ficaram em 60 FPS ao apresentar todos os quadros.
- `Display > Render` permite alternar durante o jogo entre `Software`, `DirectX` (Direct3D 11), `OpenGL` e `Vulkan`. A escolha fica salva para a próxima abertura.
- Se um renderizador falhar ao iniciar, o R2MEGA volta para `Software` e desativa a opção que falhou até a próxima sessão.
- Corrigida a imagem congelada ao trocar de DirectX para Software no Windows. A janela é recriada e a partida continua do mesmo ponto.

## v0.5.1 — Compatibilidade, Shadow/Highlight e disassembler

- Adicionado o modo **Shadow/Highlight** do VDP. As prioridades dos planos e as cores especiais dos sprites agora escurecem ou clareiam a imagem conforme o efeito usado pelo jogo, inclusive com o filtro de transparência ativo.
- Corrigidos os artefatos na última linha da pista em **Kawasaki Superbike Challenge (USA, Europe)** e as faixas na Industrial Zone de **The Lawnmower Man (USA, Europe)**, com ajustes na rolagem vertical e na temporização da exibição em H32. O Shadow/Highlight também corrigiu a intensidade da mira em **The Lawnmower Man**.
- Corrigido o acesso aos espelhos do contador H/V do VDP (`$C00008–$C0000F`). **Lobo (Proto) (USA)** passou a chegar à primeira luta jogável.
- A triagem inicial da [lista de compatibilidade](COMPATIBILITY_LIST.md) avançou de A–G para A–L.
- O novo menu `Debug > Disassembler`, logo depois de `Input`, mostra as instruções do Motorola 68000, o PC, os registradores e as flags. Use `Pause`, `Continue` e `Step instruction` para controlar a execução. Clique em uma instrução ou informe um endereço hexadecimal para alternar um breakpoint. A janela acompanha a principal pelo lado direito, com 1 pixel entre as bordas.
- O formato de save state passou para a versão 7 para preservar a temporização da exibição do VDP. O emulador continua lendo os estados anteriores da mesma ROM.
- Corrigido o Rewind para voltar a quadros gravados com o filtro de transparência ligado mesmo depois de desativá-lo. Ao reativar o filtro, a imagem filtrada volta a ser exibida após a captura de um quadro completo.

## v0.4.9 — Rewind e sprites ilimitados

- Ative `Hacks > Enable Rewind` para voltar até cerca de 10 segundos de jogo. Mantenha `Caps Lock` no teclado ou `L2` no controle pressionado para retroceder e solte para retomar a partida daquele ponto.
- Em `Hacks > Rewind Level`, escolha com que frequência o emulador registra o estado da partida: `Light` a cada 6 quadros, `Normal` (padrão) a cada 3 ou `Precise` a cada 2.
- `Hacks > Enable Unlimited Sprites` vem ativado por padrão e remove os limites de sprites e de pixels de sprite por linha na imagem para reduzir o flicker. Desative a opção para restaurar o visual original em jogos que usam o limite de propósito, como na tela de título de **Sonic the Hedgehog**.
- Corrigida a trava na inicialização de **Lotus II (USA, Europe)** ao aceitar a escrita no registrador de modo de memória (`$A11000`).

## v0.4.7 — Seletor de região

- Adicionado o seletor de região do console em `Display > Console Region`, com as opções `USA (NTSC-U)` e `Japan (NTSC-J)`.

## v0.4.5 — Compatibilidade

- Corrigida a tela preta na inicialização de **Fatal Rewind (USA, Europe)** e da **Rev 1**. Após habilitar uma interrupção pendente do VDP, o 68000 executa mais uma instrução antes de atendê-la. O VDP reconhece o pedido de maior prioridade.
- Corrigida a linha que piscava no topo da tela em **Ferrari Grand Prix Challenge (USA)**. O contador de interrupções horizontais do VDP agora avança também na primeira linha do VBlank.
- Corrigida a faixa que piscava na quinta linha da imagem em **Formula One (USA)**. O contador horizontal em H32 agora está alinhado com o início da área visível.
- Corrigidas as listras azuis e pretas na inicialização de **Frank Thomas Big Hurt Baseball (USA, Europe)** com a emulação da EEPROM 24C65 do cartucho Acclaim.

## v0.4.4 — Transparência e compatibilidade

- `Display > Enable Transparency` mistura as cores dos elementos translúcidos com as do fundo nas áreas que usam um padrão xadrez para simular transparência.
- Corrigida a inicialização de **Earth Defense ~ Earth Defend, The (Unl) (USA, Asia)** com a emulação do mapeador Realtec.
- Corrigida a tela preta na inicialização de **Exo Squad (USA)**.

## v0.4.3 — Save/Load States

- `File > Save State Slot` permite escolher entre três slots independentes por ROM.
- `File > Save State` (`F5`) grava o estado da emulação no slot selecionado. `File > Load State` (`F6`) restaura o estado salvo nesse slot.

## v0.4.1 — Adicionado suporte ao controle de 6 buttons

- 2 novas entrada no menu `Input`, em `Player Controller` para o `Player 1` e para o `Player 2` foi adicionado `Keyboard 3 buttons` e `Keyboard 6 buttons` que selecionam manualmente qual tipo de controle utilizar.
- A seleção de controle 3 ou 6 botões ocorre automaticamente, a partir do Header da ROM. Mas o usuário pode forçá-la manualmente.
- O Joystick 1 e 2 já permitem uso dos 6 botões mapeados em Y, L1 e R1 (X, Y e Z).

## v0.4.0 — Tela cheia e opções de vídeo

- `Display > Fullscreen` preserva a proporção da imagem e `Display > Fullscreen Stretched` preenche a tela inteira. Use `Ctrl+F` ou `Alt+Enter` para alternar entre a janela e a tela cheia proporcional, e `Esc` para sair de qualquer modo de tela cheia.
- `Display > Fullscreen Resolution` usa a resolução do desktop em tela cheia sem bordas por padrão. Selecionar outra resolução disponível no monitor ativa o modo exclusivo nas duas opções de tela cheia.
- `Display > PixelArt` vem ativado por padrão. Selecionar `Bilinear Filter` troca o filtro de ampliação para o bilinear.
- `Render Sprites` e `Render Layer 1` a `Render Layer 3` permitem ocultar os sprites e os planos A, B e Window individualmente. Todas as opções começam ligadas e afetam apenas a imagem exibida.
- A emulação pausa automaticamente ao abrir um menu ou diálogo e retoma ao fechá-lo, respeitando a pausa manual acionada por `Pause/Break`.
- Corrigida a tela de faixas azuis e pretas na inicialização de **College Slam (USA)** com a emulação da EEPROM 24C65 do cartucho Acclaim.

## v0.3.8 — Desempenho e compatibilidade

- Otimizado o avanço rápido com `Tab`. O VDP compõe apenas o quadro que será exibido a cada quatro, mantendo a emulação do hardware em todos eles. Dois testes sintéticos registraram ganhos de 9% e 13% na taxa de quadros emulados.
- Corrigida a corrupção gráfica na primeira demo automática em tela dividida de **Sonic The Hedgehog 2 (USA, Europe) (Rev A) (Virtual Console)**. O VDP agora renderiza os tiles de 8×16 e os campos alternados do modo entrelaçado 2.

## v0.3.5 — Compatibilidade

- Corrigida a trava após o Start em **Blades of Vengeance (USA, Europe)**. Leituras do Z80 na faixa do seletor de banco (`$6000–$60FF`) agora retornam `$FF`.
- Corrigida a tela de faixas azuis e pretas na inicialização de **Blockbuster World Video Game Championship II (USA)** com a emulação da EEPROM serial e da seleção entre ROM e EEPROM na placa Acclaim.
- Corrigidas as linhas fora de lugar na tela dividida de **Bonanza Bros. (USA, Europe, Korea) (Rev B)**. O VDP agora captura a rolagem horizontal e a vertical de tela inteira no início de cada linha.
- Corrigida a tela de faixas azuis e pretas na inicialização de **Buck Rogers - Countdown to Doomsday (USA, Europe)**. O emulador agora mapeia os 8 KiB de SRAM que o cabeçalho da ROM omite.
- Concluída a triagem inicial da letra B, com 23 novos registros na [lista de compatibilidade](COMPATIBILITY_LIST.md). Todos chegaram à primeira fase ou ao primeiro trecho jogável.

## v0.3.3 — Compatibilidade

- Corrigido o corte no logotipo da Sega na abertura de **Bass Masters Classic - Pro Edition (USA)**. O VDP agora ignora escritas nos registradores exclusivos do Modo 5 enquanto esse modo está desativado.
- Corrigido o travamento na inicialização de **Beyond Oasis (USA)**. Cartuchos sem o mapeador SSF2 agora ignoram escritas nos registradores de seleção de bancos.

## v0.3.2 — Tamanho da janela

- A janela se ajusta automaticamente ao quadro de 256 × 224 em H32 ou 320 × 224 em H40, respeitando a escala do vídeo e reservando espaço para a barra de menu.
- A janela é recentralizada no monitor a cada mudança de tamanho, inclusive ao redimensionar manualmente.
- O menu `Display` oferece escalas de 1× a 5×, com atalhos de `Ctrl+1` a `Ctrl+5`. A escala acompanha as trocas entre H32 e H40.

## v0.3.1 — Filtros de vídeo

- `Display > Bilinear Filter` suaviza a imagem ampliada com o filtro bilinear nativo do SDL3.
- `Display > Scanlines` escurece linhas alternadas da imagem. Com o efeito ativo, `Display > Scanline Levels` permite escolher entre 5%, 10%, 15%, 20% e 25%, com 5% como intensidade inicial.

## v0.2.9 — Compatibilidade

- Corrigido o travamento na inicialização de **Alex Kidd in the Enchanted Castle (USA)** ao encaminhar ao PSG as escritas feitas pela janela de banco do Z80.
- Corrigido o travamento na inicialização de **Alien 3 (USA, Europe)** e da **Rev A**. Escritas do 68000 na área do Z80 sem acesso ao barramento agora são ignoradas, e as leituras retornam o valor de barramento aberto.
- Corrigido o travamento no primeiro ato de **Arcus Odyssey (USA)** durante a reprodução de áudio. Leituras do Z80 na faixa não mapeada `$6100–$7EFF` agora retornam `$FF`, e as escritas são ignoradas.

## v0.2.7 — Estabilidade, áudio e vídeo

- Várias correções de estabilidade e de cadência dos quadros (frame pacing).
- Menu `Audio` com controles de volume e mute para o Master e para cada canal do PSG e do YM2612, com controle independente para o DAC.
- Opção `Display > Integer Scaling` para ampliar a imagem em múltiplos inteiros.

## v0.2.1 — Menu File

- `File > Recent Files` reabre até 10 ROMs carregadas com sucesso, da mais recente à mais antiga, sem duplicatas.
- `File > Open...` e `Ctrl+O` abrem o seletor na pasta da última ROM carregada. O histórico e a pasta ficam em `resources/config.ini` e são restaurados ao iniciar o emulador.
- `File > Reset` ou `F12` reinicia o jogo usando a ROM já carregada em memória.
- `File > Unload` descarrega a ROM, encerra a reprodução do áudio e volta à tela inicial, mantendo o histórico disponível.

## v0.2.0 — Áudio

- Reprodução de áudio estéreo a 48 kHz pelo SDL3, com o PSG SN76489 e a síntese FM e o DAC do YM2612 via ymfm.
- Emulação dos temporizadores e do estado `BUSY` do YM2612, com espelhamento das portas nos barramentos do M68000 e do Z80.
- Amostragem sincronizada com o relógio do console e descarte do áudio enfileirado ao pausar, trocar de ROM ou alternar o avanço rápido.
- Testes de síntese e temporização do YM2612, da fila de áudio do SDL3 e da geração de um tom pelo PSG em uma ROM de diagnóstico.
- Inclusão da licença BSD do ymfm nos pacotes para Windows e Linux.

## v0.1.0 — M68000

- Correções no ajuste decimal, nos indicadores do CCR e na temporização de `ABCD`.
- Correção do pós-incremento em `CMPM.L` quando a primeira leitura usa um endereço ímpar.
- Correções de temporização e do tratamento de acessos desalinhados em `MOVE` para `SR`, `RTE` e `RTR`.
- Ajuste das esperas periódicas do barramento do M68000, incluindo acessos à ROM e interação com o DMA do VDP.
- Testes de regressão das instruções corrigidas e ROM de diagnóstico para verificar as esperas do barramento.

### Funcionalidades de base

- Janela SDL3 com navegador de ROMs e os comandos `File > Open...` e `File > Exit`.
- Carregamento de ROMs em memória, incluindo arquivos ZIP e conversão de SMD.
- Controles de três botões para dois jogadores, com teclado, gamepads SDL e remapeamento persistente.
