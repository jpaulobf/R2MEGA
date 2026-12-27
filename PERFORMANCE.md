# R2MEGA · Referência de desempenho

**Sonic The Hedgehog (USA, Europe).md**, 524.288 bytes, CRC32 `F9394E97`, FNV-1a 64 `7251c702939975bb`. Medição local em Windows x64, Intel Core Ultra 7 270K Plus e Radeon RX 6600M, com MinGW GCC em Release. Os resultados são específicos desta ROM, destas cenas e desta máquina.

## Captura de linhas para a GPU · 0.6.7

Em Green Hill, a composição pela GPU passou de **394,94 para 431,82 FPS** (+9,34%). Na mesma compilação, a GPU ficou 6,78% acima da composição pela CPU. A diferença entre os modos inclui a apresentação por APIs distintas.

| Composição | Núcleo antes → depois (ms) | Quadro antes → depois (ms) | FPS antes → depois |
|---|---:|---:|---:|
| CPU · Direct3D 11 | 2,438 → 2,420 | 2,580 → 2,473 | 387,63 → 404,39 |
| GPU · Direct3D 12 | 2,397 → 2,184 | 2,532 → 2,316 | 394,94 → 431,82 |

Comparamos o commit `bb6c150` com a captura por linha usando `frame_benchmark <ROM> paired 5` em Release. Cada rodada repetiu 240 quadros após 960 de aquecimento. Usamos a mediana das médias de cada rodada com a janela já aberta (`steady.csv`), sem VSync. Os FPS medem a capacidade de processamento. As cinco médias da GPU variaram de 2,520 a 2,559 ms antes e de 2,296 a 2,328 ms depois.

O [VDP](src/Core/VDP/VDP.cpp) prepara a linha diretamente no quadro da GPU. Escritas durante a linha continuam respeitando os ciclos das buscas. Quando a rolagem vertical é uniforme e a Window está inativa, cada plano reaproveita o endereço da linha da tabela de nomes. Pausas e savestates concluem só os grupos já alcançados. O formato do estado continua na versão 14.

Os 58 testes passaram. O verificador comparou 168 combinações de filtros e cenas, além dos pixels e estados de Sonic e Mortal Kombat 3. No título e em Green Hill, os pixels, o áudio PCM e os estados finais coincidiram nos testes de 240 quadros por cena. O comando `peripheral_trace check` validou as três gravações de referência de Sonic.

## Mapeamento de memória por páginas · 0.6.5

A [Board](src/Core/Board.cpp) divide os 24 bits de endereço em 256 páginas de 64 KiB. O 68000, o DMA e a janela bancária do Z80 compartilham a tabela de leitura. As páginas completas de ROM e os 32 espelhos da Work RAM permitem leitura direta. O [cartucho](src/Core/Cartridge/Cartridge.cpp) mantém o tratamento das páginas parciais, dos espelhos menores que 64 KiB, do boot Realtec e das regiões com SRAM ou EEPROM. A placa continua verificando alinhamento e esperas do barramento. As escritas de palavras na Work RAM atualizam os dois bytes diretamente.

A tabela ocupa 2 KiB em x64. A placa refaz as 64 entradas do cartucho após escritas de controle nos mapeadores SSF2 e Realtec, reset, troca de ROM, carga de estado e rewind. Os ponteiros ficam fora do savestate.

Medimos cada versão com sete rodadas por cena e modo. A tabela usa a repetição de `paired` com a janela já aberta, a mediana das médias de cada rodada e os tempos sem arredondamento no cálculo dos percentuais.

| Cena e modo | Núcleo antes → depois (ms) | Redução | FPS antes → depois | Variação |
|---|---:|---:|---:|---:|
| Título · Direct3D 11 | 2,168 → 2,124 | 2,03% | 415,14 → 426,53 | +2,74% |
| Título · GPU | 2,083 → 2,040 | 2,05% | 428,57 → 437,14 | +2,00% |
| Green Hill · Direct3D 11 | 2,451 → 2,403 | 1,93% | 372,09 → 378,86 | +1,82% |
| Green Hill · GPU | 2,351 → 2,303 | 2,02% | 384,75 → 395,29 | +2,74% |

Na primeira passagem de Green Hill em Direct3D 11, os FPS caíram de 317,19 para 313,16. O tempo de apresentação subiu de 0,543 para 0,721 ms enquanto o núcleo caiu de 2,468 para 2,422 ms. As pausas de abertura continuam influenciando essa passagem.

Passaram os 58 testes. Os [testes da placa](tests/BoardTests.cpp) conferem as bordas das páginas, cauda ímpar de ROM, troca de cartucho, espelhos de RAM, bancos do Z80, troca de banco SSF2 e restauração. O comando `check` validou os 720 quadros gravados na inicialização, no título e em Green Hill. A verificação separada de pixels e PCM entre CPU e GPU passou nos 480 quadros das duas cenas.

## Previsão de interrupções e reprodução de eventos

A [Board](src/Core/Board.cpp) usa os prazos calculados pelo [VDP](src/Core/VDP/VDP.cpp) para reavaliar o nível de interrupção do 68000 e as duas bordas do pulso do Z80. Os chips continuam avançando na ordem original. A previsão horizontal considera o contador, a mudança de linha e a recarga no VBlank. A vertical respeita as posições distintas de H32 e H40. Escritas relevantes, reconhecimento de interrupções e restauração de estado atualizam ou invalidam os prazos. Enquanto a habilitação de um pedido pendente depende de duas instruções concluídas, a placa continua verificando cada borda do 68000. Os prazos são derivados e o formato do savestate permanece na versão 14.

Para cada cena, executamos primeiro a versão anterior e depois a nova. A tabela usa a segunda passagem de cada par em `paired`, com a janela já aberta, sete rodadas por combinação e gravação de eventos desativada. Os tempos são medianas das médias de cada rodada. Os FPS vêm do tempo total e a redução refere-se ao núcleo.

| Cena e modo | Núcleo antes → depois (ms) | Redução | FPS antes → depois |
|---|---:|---:|---:|
| Título · Direct3D 11 | 2,201 → 2,169 | 1,44% | 409,01 → 414,25 |
| Título · GPU | 2,123 → 2,085 | 1,77% | 420,51 → 428,69 |
| Green Hill · Direct3D 11 | 2,474 → 2,448 | 1,05% | 367,47 → 371,71 |
| Green Hill · GPU | 2,373 → 2,348 | 1,05% | 381,16 → 384,45 |

As diferenças são pequenas e incluem a variação entre execuções. O teste com a Radeon conferiu pixels e PCM em 480 quadros. Passaram os 58 testes, incluindo H32/H40, clock a 100%, 137% e 200%, habilitação tardia, prioridade externa, reset do Z80 e rewind durante o pulso vertical.

### Gravações de referência

Antes de ativar a previsão, gravamos 240 quadros por cena pelo clock mestre. Conferimos as três gravações com a nova versão em `check`, `replay`, `video` e `audio`. Os 910.447 eventos coincidiram, incluindo o ciclo e a ordem de cada acesso observado. A comparação por quadro dos níveis de interrupção, pixels, PCM e estado da máquina também passou.

| Cena | Primeiro quadro | Eventos | Palavras DMA |
|---|---:|---:|---:|
| Inicialização | 0 | 134.879 | 81.536 |
| Título sem comandos | 540 | 297.229 | 199.680 |
| Green Hill | 960 | 478.339 | 272.912 |

### Uso de peripheral_trace

O [utilitário](tests/PeripheralTrace.cpp) funciona sem SDL, com `BUILD_TESTING=ON`, inclusive em uma compilação sem interface. Cada arquivo contém um estado inicial, comandos do controle, eventos com ciclo mestre, verificações por quadro e um checksum. Use a mesma ROM e uma versão compatível com o savestate. Mantenha os arquivos locais, pois contêm dados do jogo.

```powershell
$rom = 'C:\Roms\Sonic The Hedgehog (USA, Europe).zip'
cmake --build build-perf --target peripheral_trace
$tool = '.\build-perf\peripheral_trace.exe'
$file = '.\build-perf\green-hill.r2trace'
& $tool record $rom $file 240 960
& $tool check  $rom $file
& $tool replay $rom $file
& $tool video  $rom $file
& $tool audio  $rom $file
```

- `record` recebe quantidade de quadros e aquecimento opcional. O aquecimento usa avanço agrupado. A captura usa o clock mestre e força a amostragem de interrupções em cada borda. A entrada segue o roteiro de Sonic descrito abaixo. Para o título, use `240 540 --idle`. Para a inicialização, use `240 0`. Escolha um nome novo a cada gravação. Os limites são 3.600 quadros gravados, 3.600 de aquecimento e 256 MiB por arquivo.
- `check` executa a placa completa com avanço agrupado e compara os eventos de VDP, DMA, FM e PSG. Compara ainda os hashes FNV-1a dos pixels, PCM e estado e um resumo dos níveis de interrupção amostrados nas bordas do 68000. O primeiro erro identifica o quadro relativo à gravação.
- `replay` reproduz VDP, FM, PSG e mistura de áudio sem executar as CPUs. Os dados das leituras DMA vêm do arquivo. `video` e `audio` isolam cada parte. A ordem no ciclo compartilhado é VDP, FM, acessos do 68000, amostragem de áudio, PSG e acessos do Z80.
- Os tempos do utilitário incluem validação e processamento dos eventos. A medição de desempenho do aplicativo continua no `frame_benchmark`.

## Abertura da janela e apresentação no Direct3D 11

O modo `paired` mede a mesma cena duas vezes na mesma janela. A primeira passagem segue o protocolo de `bench`, incluindo 20 apresentações de aquecimento antes dos 240 quadros medidos. Na segunda, restauramos a placa ao estado inicial da cena e repetimos os 240 quadros com os mesmos comandos, a mesma thread e o mesmo renderizador. O VSync permanece desligado durante as duas medições. Guardamos todos os tempos, inclusive as pausas.

Cada linha reúne sete pares de passagens, com 1.680 quadros por passagem e por modo. As setas indicam a primeira medição e a repetição no **mesmo executável**. Os tempos são medianas das médias de cada rodada. Os FPS vêm do inverso do tempo total por quadro.

| Cena e modo | FPS | Núcleo (ms) | SDL_RenderPresent (ms) | Apresentações > 10 ms |
|---|---:|---:|---:|---:|
| Título · Direct3D 11 | 342,37 → 410,65 | 2,235 → 2,199 | 0,554 → 0,122 | 21 → 0 |
| Título · GPU | 422,21 → 422,55 | 2,132 → 2,120 | 0,063 → 0,063 | 0 → 0 |
| Green Hill · Direct3D 11 | 315,79 → 368,98 | 2,499 → 2,471 | 0,596 → 0,121 | 21 → 0 |
| Green Hill · GPU | 381,74 → 381,92 | 2,381 → 2,372 | 0,064 → 0,063 | 0 → 0 |

No Direct3D 11, as 42 apresentações acima de 10 ms ocorreram entre os índices 85 e 103 no título e entre 77 e 94 em Green Hill, contando a partir de zero em cada rodada. Na repetição, nenhum quadro completo ultrapassou 10 ms em qualquer modo. Os estados finais coincidiram byte a byte nas 28 passagens por cena. O teste separado de pixels e PCM confirmou os 480 quadros.

Em um diagnóstico local com três sessões de 1.200 quadros de Green Hill, chamamos `SDL_FlushRenderer` logo antes de `SDL_RenderPresent`. Nas nove pausas medidas, o envio dos comandos levou até 0,01 ms na precisão do registro. A apresentação seguinte levou de 16,65 a 34,30 ms. As nove ocorreram nos índices 73 a 83. Em outras três sessões, iniciamos com VSync ligado e o desligamos após 60 apresentações. Também houve pausas de 33 a 68 ms antes da troca.

O custo transitório de apresentação explica boa parte da diferença de FPS entre as passagens nesta máquina. A origem exata da espera dentro do sistema gráfico continua em aberto. Aumentar a fila do Direct3D 11 e desativar as transições visuais da janela não eliminaram as pausas nos testes locais. Mantivemos o comportamento do aplicativo. Para comparar otimizações do núcleo, use a repetição e acompanhe a primeira passagem separadamente.

## Z80 e transferências de memória

O [sequenciador do Z80](src/Core/CPU/Z80/Z80Clock.cpp) agora agenda diretamente as escritas `LD (HL),r` e as leituras e escritas entre registradores e memória com um prefixo DD ou FD. Assim evita repetir a decodificação ao buscar o deslocamento, calcular o endereço e acessar a memória. Os cinco ciclos internos da operação indexada continuam visíveis no barramento. As demais sequências de prefixos seguem pelo decodificador geral.

### Tempo do Z80 isolado

Em um teste local, registramos os dados das leituras, o nível de IRQ e o pedido de barramento em cada ciclo do Z80 durante 240 quadros por cena. Um barramento simulado reproduziu essas entradas a partir do estado inicial de cada versão. Antes de medir, conferimos os pinos e o PC da reprodução contra a placa rodando ciclo a ciclo. A tabela mostra a mediana de sete rodadas após uma de aquecimento. Esse tempo inclui o fornecimento das entradas gravadas e exclui a execução dos demais componentes.

| Cena | Antes (ms/quadro) | Depois (ms/quadro) | Redução |
|---|---:|---:|---:|
| Título | 0,31580 | 0,25254 | 20,0% |
| Green Hill | 0,29634 | 0,25596 | 13,6% |

### Emulação com janela

Para cada cena, medimos novamente o executável da etapa do VDP e depois o novo, com sete rodadas em cada modo. O tempo do núcleo inclui toda a emulação do quadro e a retirada do áudio. Os percentuais usam os tempos sem arredondamento.

| Cena e modo | Núcleo antes → depois (ms) | Redução | FPS antes → depois | Variação |
|---|---:|---:|---:|---:|
| Título · padrão | 2,349 → 2,233 | 5,0% | 328,53 → 343,74 | +4,6% |
| Título · GPU | 2,246 → 2,131 | 5,1% | 401,93 → 421,30 | +4,8% |
| Green Hill · padrão | 2,590 → 2,511 | 3,1% | 303,68 → 314,41 | +3,5% |
| Green Hill · GPU | 2,471 → 2,389 | 3,3% | 367,27 → 379,25 | +3,3% |

Repetimos o título após observar pausas nos dois modos. A primeira série registrou 384,26 → 405,46 FPS no padrão e 392,86 → 416,63 com GPU. Na repetição da tabela, o Direct3D 11 voltou a passar de 10 ms dentro de `SDL_RenderPresent` em 22 quadros de cada versão. Em Green Hill foram 21 antes e 22 depois. A GPU não teve quadros acima de 10 ms na série da tabela. Essa variação na apresentação limita a comparação dos FPS com as etapas anteriores.

### Validação do Z80

- Os 57 testes passaram. Os novos casos de [auditoria](tests/Z80AuditTests.cpp) verificam H/L com IX e IY, deslocamento negativo, retorno ao fim do espaço de endereços, temporização de WZ, WAIT, BUSREQ e restauração de estado.
- Em duas verificações locais entre versões, os registradores e os pinos coincidiram nos 28.673.280 ciclos do Sonic. Outros 10.752 casos de leitura e escrita cobriram os sete registradores, HL, IX e IY, os 256 valores de deslocamento nas operações indexadas e retomadas após esperas.
- Os pixels e o áudio coincidiram entre CPU e GPU nos 480 quadros. Os hashes finais das duas cenas permanecem iguais aos da referência. Em Green Hill, a comparação byte a byte entre versões também confirmou os pixels, o áudio, o estado inicial e oito estados intermediários por modo.

## VDP e composição dos planos na CPU

O [VDP](src/Core/VDP/VDP.cpp) decodifica os planos A e B em grupos de oito pixels. Uma tabela de 4 KiB transforma cada byte do padrão em dois índices de cor com paleta e prioridade. A composição usa os padrões que o VDP já buscou durante a linha. Isso preserva o momento em que uma escrita na VRAM se torna visível. O caminho geral continua atendendo a Window do Mega Drive, o modo sombra/luz, as camadas desativadas e a captura de transparência na CPU.

Repetimos a medição do executável anterior, que já incluía as mudanças no 68000, imediatamente antes da versão nova em cada cena. A tabela mostra a mediana das médias de sete rodadas por combinação. A redução se refere ao tempo de emulação do quadro inteiro. Os percentuais usam os tempos sem arredondamento.

| Cena e modo | Núcleo antes → depois (ms) | Redução | FPS antes → depois | Variação |
|---|---:|---:|---:|---:|
| Título · padrão | 2,554 → 2,326 | 8,9% | 352,91 → 385,98 | +9,4% |
| Título · GPU | 2,258 → 2,249 | 0,4% | 397,57 → 398,52 | +0,2% |
| Green Hill · padrão | 2,809 → 2,570 | 8,5% | 324,85 → 351,80 | +8,3% |
| Green Hill · GPU | 2,493 → 2,474 | 0,8% | 363,40 → 365,86 | +0,7% |

A composição com GPU usa o mesmo shader de antes. As diferenças menores que 1% nesse modo são inconclusivas. As pausas longas de apresentação do Direct3D 11 registradas na etapa do 68000 não reapareceram em nenhuma das duas versões nesta comparação. Por isso, os FPS da versão anterior aqui são maiores do que na tabela da etapa anterior.

No modo padrão, o VDP ocupou 14,25% das 1.467 amostras no título e 13,01% das 1.053 em Green Hill. Isso corresponde a aproximadamente 0,33 ms por quadro nas duas cenas. Na etapa do 68000, as estimativas eram 0,55 e 0,54 ms. A amostragem desta rodada teve menos observações. Os tempos do núcleo na tabela foram medidos diretamente.

### Validação do VDP

- Os 57 testes passaram. Os novos casos de [composição dos planos](tests/VDPPlaneTests.cpp) comparam a imagem bruta e filtrada com a composição ponto a ponto em H32 e H40. Incluem os 16 deslocamentos finos, empates de prioridade, sprites, inversões e interrupções da linha em diferentes posições.
- A comparação entre CPU e GPU confirmou os pixels e o áudio nos 480 quadros do Sonic. Os hashes finais das duas cenas permanecem iguais aos da referência. Em Green Hill, os pixels, o áudio e os estados amostrados também coincidiram byte a byte entre as versões.
- Um teste local adicional comparou 24 quadros com conteúdo pseudoaleatório de VRAM e CRAM nos dois tamanhos de linha, em vídeo progressivo e entrelaçado. Os pixels brutos e filtrados coincidiram com a composição ponto a ponto.

## Motorola 68000 e barramento

O [68000](src/Core/CPU/Moto68000/Moto68000.cpp) continua atualizando os pinos a cada ciclo. Nas fases 1 e 2 das transferências comuns, a [Board](src/Core/Board.cpp) dispensa a chamada ao observador. Nessas fases, o endereço já foi anunciado, os dados de leitura ainda não estão válidos e o sinal de reset permanece estável. O caminho público `Moto68000::clock()` conserva a observação de todos os ciclos. O tratamento de erros de barramento também mantém a notificação.

Repetimos a medição da versão anterior, já com a primeira otimização da Board, e em seguida a do novo 68000. Foram sete rodadas por combinação de cena e modo em cada versão. A redução se refere ao tempo do núcleo inteiro e usa as médias antes do arredondamento. O p50 mede a duração típica de um quadro completo, incluindo a apresentação.

| Cena e modo | Núcleo antes → depois (ms) | Redução | p50 antes → depois (ms) | FPS antes → depois |
|---|---:|---:|---:|---:|
| Título · padrão | 2,624 → 2,581 | 1,7% | 2,834 → 2,777 | 303,76 → 296,18 |
| Título · GPU | 2,297 → 2,256 | 1,8% | 2,505 → 2,475 | 393,14 → 398,61 |
| Green Hill · padrão | 2,888 → 2,839 | 1,7% | 3,083 → 3,018 | 280,81 → 282,25 |
| Green Hill · GPU | 2,537 → 2,489 | 1,9% | 2,749 → 2,694 | 359,23 → 365,54 |

A primeira medição do novo executável em Direct3D 11 atingiu 353,00 FPS no título e 324,16 em Green Hill, sem quadros acima de 10 ms. Repetimos o teste porque as pausas da referência anterior tinham desaparecido. Na repetição da tabela, o modo padrão teve 53 quadros acima de 10 ms antes e 51 depois. No título, o tempo médio de apresentação por rodada passou de 0,548 para 0,735 ms na mediana. Isso ajuda a explicar a queda de FPS apesar da redução no núcleo e no p50. Nenhum quadro com GPU ultrapassou 10 ms nessa repetição.

Em Green Hill, o perfil do novo executável atribuiu 28,90% das amostras do núcleo ao 68000 no padrão e 31,47% com GPU. A distribuição entre funções depende das decisões de compilação. Para avaliar o ganho, usamos os tempos medidos diretamente na tabela.

### Validação do 68000

- Os 57 testes passaram. A [ROM de diagnóstico](tests/BoardDiagnosticRomTests.cpp) agora compara o estado completo a cada fase de uma leitura e de uma escrita de RAM com duas esperas, inclusive após restaurar o estado salvo no início da transferência.
- Em um teste local de 240 quadros de Green Hill por frequência, comparamos os sinais dos pinos entre as duas versões em cada borda do 68000. As 30.721.372 bordas a 100%, 42.088.279 a 137% e 61.442.743 a 200% coincidiram.
- A 100%, os pixels e o PCM de 480 quadros coincidiram entre os modos de vídeo. Os hashes finais das duas cenas permanecem iguais aos da referência. Em Green Hill, a comparação byte a byte entre versões também confirmou o estado inicial, os pixels, o áudio e oito estados intermediários por modo.

## Primeira otimização da Board e da sincronização

O tempo do núcleo caiu entre 0,109 e 0,121 ms por quadro nas duas cenas do Sonic. Repetimos as sete rodadas por combinação de cena e renderizador, com os mesmos comandos e afinidades da referência inicial abaixo. As variações usam os valores antes do arredondamento.

| Cena e modo | Núcleo antes → depois (ms) | Redução | FPS antes → depois | Ganho |
|---|---:|---:|---:|---:|
| Título · padrão | 2,750 → 2,630 | 4,3% | 292,40 → 303,18 | 3,7% |
| Título · GPU | 2,419 → 2,298 | 5,0% | 374,24 → 394,14 | 5,3% |
| Green Hill · padrão | 2,999 → 2,887 | 3,7% | 273,17 → 280,88 | 2,8% |
| Green Hill · GPU | 2,649 → 2,540 | 4,1% | 345,43 → 359,32 | 4,0% |

A [Board](src/Core/Board.h) usa a tabela existente do Scheduler e avança o VDP até cada borda na ordem original. O compilador incorporou o caminho de clock normal ao laço de emulação. O [avanço por evento](src/Core/Board.cpp) continua atendendo transferências do VDP, fases parciais, fim de orçamento e overclock. O divisor do PSG agora chama a rotina dos canais uma vez a cada 16 clocks de entrada.

Em Green Hill, o custo estimado da Board caiu de 0,830 para 0,762 ms no padrão e de 0,798 para 0,739 ms com GPU. O perfil inclui na Board a função `advance` do benchmark, que agora contém o trecho incorporado. O Motorola 68000 passou a ocupar a maior parcela nessa cena, com 29,35% e 33,81% das amostras. No título, a Board segue em primeiro com 28,37% e 31,15%. Os tempos do núcleo na tabela são medições diretas e independem da classificação dos símbolos.

Os 57 testes passaram. Os pixels da CPU e da GPU e o PCM coincidiram nos 480 quadros verificados e os hashes das duas cenas permaneceram iguais aos da referência. Em Green Hill também comparamos as duas versões byte a byte, incluindo o estado inicial, os pixels e o áudio de 240 quadros e oito estados intermediários por modo.

As pausas de apresentação persistem. No padrão, 54 quadros ultrapassaram 10 ms e em 42 deles o próprio `SDL_RenderPresent` passou de 10 ms. Com GPU, nenhum quadro passou de 10 ms. O núcleo ficou abaixo de 10 ms em todos os casos.

## Referência inicial de tempo por quadro

O modo padrão compõe os pixels na CPU e apresenta com Direct3D 11. **Render with GPU** usa a camada GPU do SDL com Direct3D 12. Ambos apresentam todos os quadros sem limite de velocidade, com VSync desligado, Integer Scale e Pixel Art. Os FPS medem a capacidade de processamento. O avanço rápido do aplicativo pode pular apresentações.

| Cena e modo | Núcleo (ms) | Total (ms) | FPS | p50 (ms) | p95 (ms) | p99 (ms) | Quadros > 10 ms |
|---|---:|---:|---:|---:|---:|---:|---:|
| Título · padrão | 2,750 | 3,420 | 292,40 | 2,963 | 3,418 | 33,428 | 27 |
| Título · GPU | 2,419 | 2,672 | 374,24 | 2,635 | 3,041 | 3,373 | 0 |
| Green Hill · padrão | 2,999 | 3,661 | 273,17 | 3,203 | 3,723 | 33,625 | 25 |
| Green Hill · GPU | 2,649 | 2,895 | 345,43 | 2,867 | 3,349 | 3,626 | 0 |

Cada linha resume sete rodadas de 240 quadros. Alternamos a ordem dos modos em cada par. Usamos a mediana das médias por rodada para os tempos do núcleo e total. FPS = 1.000 / tempo total em ms. Os percentis são medianas dos percentis de cada rodada e a última coluna soma as ocorrências nos 1.680 quadros da linha.

Em Green Hill a GPU aumentou os FPS em 26,4% e reduziu o tempo do núcleo em 11,7%. O custo estimado do VDP na CPU caiu de 0,546 para 0,229 ms. A apresentação também pesou. Dos 52 quadros acima de 10 ms no modo padrão, 42 passaram mais de 10 ms dentro de `SDL_RenderPresent`. Nenhum passou de 10 ms no núcleo. A causa dessas pausas permanece em aberto. Como também mudamos a API de apresentação, o ganho total não pode ser atribuído apenas à composição na GPU.

| Etapa em Green Hill (ms) | Padrão | GPU |
|---|---:|---:|
| Eventos, interface e preparo até liberar a placa | 0,107 | 0,117 |
| Despacho da emulação até o retorno da renderização | 0,588 | 0,111 |
| Parcela dessa etapa dentro de SDL_RenderPresent | 0,582 | 0,062 |
| Emulação simultânea do próximo quadro e retirada do áudio | 2,999 | 2,649 |

A janela libera a placa após consumir os dados de vídeo. A apresentação se sobrepõe ao trabalho da thread de emulação. O total inclui a espera pela tarefa. Os intervalos não são aditivos e não medem o tempo isolado de execução dos shaders.

## Componentes da emulação antes da otimização

| Componente | Título padrão | Título GPU | Jogo padrão | Jogo GPU | Jogo padrão (ms) | Jogo GPU (ms) |
|---|---:|---:|---:|---:|---:|---:|
| Board e sincronização | 31,96% | 34,39% | 27,68% | 30,11% | 0,830 | 0,798 |
| Motorola 68000 | 21,25% | 24,32% | 27,77% | 31,25% | 0,833 | 0,828 |
| VDP | 19,63% | 10,24% | 18,19% | 8,63% | 0,546 | 0,229 |
| Z80 | 14,75% | 18,66% | 15,42% | 17,41% | 0,463 | 0,461 |
| YM2612 e ymfm | 3,94% | 3,68% | 3,81% | 3,79% | 0,114 | 0,101 |
| SN76489 | 2,89% | 2,38% | 2,41% | 2,65% | 0,072 | 0,070 |
| Barramento | 2,08% | 2,36% | 2,15% | 2,41% | 0,064 | 0,064 |
| Cartucho | 0,81% | 0,73% | 0,71% | 1,04% | 0,021 | 0,028 |
| Mistura do áudio | 0,43% | 0,38% | 0,31% | 0,27% | 0,009 | 0,007 |
| Controles | 0,02% | — | — | — | — | — |
| Outros | 2,22% | 2,87% | 1,55% | 2,43% | 0,047 | 0,064 |

O símbolo — indica ausência de amostras. O perfil é coletado separadamente na thread de emulação, sem apresentação, por 12 repetições em cada modo. Foram 4.183 e 3.693 amostras no título e 4.519 e 4.032 no jogo, respectivamente. Multiplicamos a fração de cada grupo pelo tempo do núcleo medido com janela. As funções incorporadas pelo compilador ficam atribuídas ao símbolo que as contém. As colunas GPU representam o trabalho da CPU para gerar as camadas. Diferenças pequenas de porcentagem são inconclusivas.

Antes da otimização, `Board::advanceToM68KEdge` concentrou 20,65% e 22,84% das amostras do jogo e 24,86% e 27,65% no título.

## Cenas e precisão

- Região EUA, clock normal, sprites ilimitados, janela inicial de 960 × 720, sem filtros adicionais, perfis ou rewind. Cada quadro avança 262 × 3.420 ciclos mestres. O teste recolhe áudio estéreo a 48 kHz sem reprodução.
- No título, os comandos permanecem soltos desde o início. Medimos os quadros 540 a 779. No jogo, pressionamos Start nos quadros 640 a 645, mantemos direita a partir de 840 e acionamos C quando `quadro % 70 < 13`. Medimos os quadros 960 a 1.199. A numeração começa em zero.
- Cada rodada restaura o estado da cena em memória e aquece a janela por 20 apresentações sem avançar o jogo. Os estados finais coincidiram byte a byte nas 14 rodadas por cena.
- A verificação separada comparou os pixels nativos da Radeon com a composição da CPU e os valores PCM entre os modos. Os 480 quadros coincidiram. Houve 225 mudanças de imagem no título e 240 no jogo. A leitura da textura ficou fora da medição.
- Os 12 testes selecionados de Board, agendamento, CPUs, VDP e YM2612 passaram.

| Cena | FNV-1a 64 do estado final | FNV-1a 64 do PCM |
|---|---|---|
| Título | `3ee104912373c18a` | `976eadf01c38abc9` |
| Green Hill | `4d59e78e4649471c` | `9d06e59b02c8eb0c` |

## Reprodução no Windows x64

O alvo opcional [frame_benchmark](tests/FrameBenchmark.cpp) usa a janela e a thread de emulação do R2MEGA. O [analisador](tools/frame_report.py) requer Python 3.9 ou superior e GNU nm e objdump no PATH. Execute na raiz do projeto com PowerShell, CMake, Ninja e MinGW x64. Ajuste o caminho da ROM. Nesta máquina usamos os processadores lógicos 10 e 12 para a janela e a emulação. Remova os dois números em outra máquina para deixar o Windows escolher.

```powershell
$rom = 'C:\Roms\Sonic The Hedgehog (USA, Europe).zip'
cmake -S . -B build-perf -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ '-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG -g' -DBUILD_TESTING=ON -DR2MEGA_BUILD_GUI=ON
cmake --build build-perf --target frame_benchmark
Push-Location build-perf
foreach ($scene in 'title','game') {
    $options = @()
    if ($scene -eq 'title') { $options = @('--idle') }
    New-Item -ItemType Directory -Force -Path $scene | Out-Null
    Push-Location $scene
    ..\frame_benchmark.exe $rom verify 1 10 12 @options
    ..\frame_benchmark.exe $rom paired 7 10 12 @options
    ..\frame_benchmark.exe $rom sample 12 10 12 @options
    Pop-Location
}
python ../tools/frame_report.py --paired title game
python ../tools/frame_report.py title game
Pop-Location
```

O comando `paired` grava a primeira passagem em `frames.csv` e a repetição em `steady.csv`. O relatório `--paired` precisa somente desses dois arquivos. O relatório convencional usa `frames.csv` e as amostras do núcleo. Para executar apenas a primeira passagem, use `bench` no lugar de `paired` e omita o relatório `--paired`.

Guarde o executável junto com as pastas `title` e `game` antes de repetir o teste. Guarde também `cpu.pc` e `gpu.pc` de cada cena. Os endereços amostrados dependem do executável usado. O teste exige os dois renderizadores e interrompe a execução se detectar troca para outro backend.
