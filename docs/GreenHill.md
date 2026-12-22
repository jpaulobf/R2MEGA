# Custo de um quadro de Sonic 1 em Green Hill

Medição de 22/12/2026 em `ebdf73e`, Windows x64, Core Ultra 7 270K Plus,
GCC 15.2.0 com `-O3 -g -DNDEBUG`. O núcleo emulou todos os quadros na
CPU, com áudio e sem filtros, janela, VSync, limite de velocidade ou GPU.
O tempo não inclui apresentação nem reprodução no dispositivo de áudio.

## Resultados

A mediana de controle foi de **3,875 ms por quadro** (258 FPS). Os tempos
por componente são estimativas obtidas multiplicando essa mediana pela
participação média nas amostras. Cada amostra pertence a uma só categoria.

| Componente | Participação | ms/quadro |
|---|---:|---:|
| 68000 | 30,79% | 1,193 |
| VDP | 17,53% | 0,679 |
| Scheduler e laço de avanço da placa | 16,44% | 0,637 |
| Z80 | 15,88% | 0,616 |
| Barramento da placa, cartucho e portas | 5,99% | 0,232 |
| YM2612 e ymfm | 3,96% | 0,154 |
| Mistura e saída de áudio do núcleo | 3,56% | 0,138 |
| Bibliotecas e código sem atribuição | 3,06% | 0,119 |
| SN76489 | 1,45% | 0,056 |
| Atualização do nível de interrupção na placa | 1,33% | 0,051 |

### Onde investigar

- **68000.** As rotinas de pré-busca respondem por 9,16% do quadro e as de
  transferência por 7,85%. O tempo de execução das chamadas feitas por elas
  aparece no componente chamado, inclusive em `Board::observe`.
- **VDP.** Composição e seleção de pixels somam 9,15%, leituras de planos
  e padrões 3,18% e as demais operações 5,20%. No controle pareado, desligar
  a saída de vídeo reduziu a mediana de 3,875 para 3,250 ms (16,1%). A VDP
  continua ativa nesse modo. Esse controle é independente da tabela.
- **Scheduler.** Inclui o laço que chama `advanceToM68KEdge`, a seleção das
  próximas bordas e o despacho dos chips. Os testes de slots atribuídos pelo
  compilador à VDP permanecem na VDP.
- **Z80.** Só `Z80::tick` concentrou 9,85% do quadro. Reduzir em 20% o tempo
  dessa rotina economizaria cerca de 0,076 ms por quadro se os demais custos
  permanecessem constantes.

## Método e limites

1. Carregar `Sonic The Hedgehog (USA, Europe).md` (CRC32 `F9394E97`),
   manter os controles neutros e o limite de sprites do hardware. Avançar
   1.320 quadros, salvar e restaurar esse estado antes de cada rodada.
2. Medir os 480 quadros seguintes da demonstração automática. A cada quadro
   avançar a placa por `masterCyclesPerLine * linesPerFrame` e recolher o
   áudio. Excluir carga, restauração e hash da região medida.
3. Em duas séries, alternar rodadas sem e com amostragem na ordem ABBA,
   três vezes por série. Uma segunda thread coletou o endereço de execução
   da thread de emulação em intervalos aleatórios solicitados de 160 a 420 µs.
   Resolver os endereços com `addr2line -afiC`, incluindo funções inline.
   Calcular a média das porcentagens das 12 rodadas instrumentadas, com
   41.093 amostras ao todo. O compilador pode atribuir trabalho adjacente
   à mesma linha, principalmente no scheduler.
4. A primeira série teve variação de tempo entre rodadas. Na segunda,
   as medianas sem e com amostragem foram 3,867 e 4,172 ms (+7,9%).
   As duas séries atribuíram respectivamente 30,5% e 31,1% ao 68000.
   Para converter as porcentagens em tempo, usamos a mediana com vídeo
   das seis rodadas de controle independentes, alternadas com seis sem vídeo.
5. Todas as rodadas com vídeo terminaram com 22.423.726 instruções acumuladas
   e hash de estado `1b61499c31e4bd5`. Sem vídeo, a contagem permaneceu a mesma
   e o hash foi `f6e8f1d3013135b2`, pois o estado inclui a imagem.

Os resultados descrevem esse trecho e essa máquina. Diferenças pequenas
entre scheduler, VDP e Z80 podem mudar com o jogo ou o processador.

## Primeira otimização do scheduler

Em clock normal, quando a placa começa um intervalo completo de sete ciclos
mestres sem transferência pendente na VDP, ela calcula o avanço até o
68000 uma única vez. Se houver uma borda do Z80 antes disso, a placa
avança a VDP até essa borda, executa o Z80 e completa o intervalo. Quando as
bordas coincidem, a ordem continua sendo VDP, YM2612, 68000 e Z80. Overclock,
intervalos parciais e transferências pendentes seguem o caminho anterior.

Comparação com a base `ebdf73e`, sem amostragem, no mesmo trecho de 480
quadros. Alternamos os executáveis em quatro blocos de três rodadas, começando
pela versão otimizada. O teste guardou o PCM em um buffer pré-alocado e
calculou o hash depois da medição.

| Versão | Mediana por quadro | Mínimo–máximo | FPS equivalentes |
|---|---:|---:|---:|
| Anterior | 3,886 ms | 3,866–3,913 ms | 257,3 |
| Otimizada | 3,792 ms | 3,772–3,804 ms | 263,7 |

O tempo total por quadro caiu 2,43%, equivalente a 2,49% mais quadros por
segundo. As 12 rodadas terminaram com o mesmo hash de estado
(`1b61499c31e4bd5`), o mesmo hash do áudio (`ca48aea1122a5170`) e a mesma
contagem acumulada de 22.423.726 instruções.

## Sequenciador do Z80

A placa usa a mesma implementação de T-state do Z80 com a notificação
vazia de `Z80Bus::clock` eliminada em tempo de compilação. O método
`tick()` mantém as notificações para barramentos que observam os pinos.
Uma tabela constante descreve os sinais, o endereço de refresh, a fase de
WAIT e a ação de cada fase. A CPU ainda executa um T-state por chamada.

As duas versões desta comparação já incluem a otimização do scheduler.
O teste repetiu o trecho de 480 quadros sem janela, com vídeo na CPU e
geração de áudio. A ordem dos quatro blocos de três rodadas foi Z80 novo,
anterior, anterior, novo. As medianas devem ser comparadas dentro desta série.

| Versão | Mediana por quadro | Mínimo–máximo | FPS equivalentes |
|---|---:|---:|---:|
| Scheduler otimizado | 3,776 ms | 3,769–3,817 ms | 264,8 |
| Scheduler e Z80 otimizados | 3,613 ms | 3,610–3,648 ms | 276,8 |

O tempo por quadro caiu 4,33% e a taxa subiu 4,53%. As 12 rodadas
reproduziram os hashes de áudio e estado e a contagem de instruções da
comparação anterior. Os números medem o núcleo inteiro nesse trecho.

Além do teste de regressão em `tests/Z80AuditTests.cpp`, uma comparação
local executou 256 opcodes em sete contextos (sem prefixo, CB, ED, DD,
FD, DD CB e FD CB), com 100 T-states por sequência. Foram aplicados
WAIT, BUSREQ, IRQ e NMI. Os registros dos pinos, limites de instrução,
registradores selecionados e memória final coincidiram com a versão anterior.

## Pré-busca do Motorola 68000

Para uma leitura de palavra alinhada no espaço de programa, a CPU conserva
o endereço lógico da operação em andamento. Na fase 1, ela ativa os sinais
de leitura. Na fase 2, consulta o barramento e permanece nessa fase enquanto
aguarda DTACK. A fase 3 continua sob responsabilidade da instrução. O dado
é lido no ciclo original. O endereço temporário é descartado no reset e na
restauração, sem alterar o formato dos saves.

As duas versões já incluem as otimizações do scheduler e do Z80. Foram
quatro blocos de três rodadas (nova, anterior, anterior, nova), com os mesmos
480 quadros de Green Hill, vídeo na CPU, áudio gerado e sem janela.

| Versão | Mediana por quadro | Mínimo–máximo | FPS equivalentes |
|---|---:|---:|---:|
| Anterior | 3,624 ms | 3,615–3,670 ms | 275,9 |
| Pré-busca otimizada | 3,463 ms | 3,458–3,494 ms | 288,8 |

O tempo total caiu 4,45% e a taxa aumentou 4,66%. Os hashes de estado e
áudio e a contagem de instruções se mantiveram nas 12 rodadas. A comparação
é do núcleo com todos os quadros gerados, separada do avanço rápido com TAB.

Uma verificação diferencial local percorreu os 65.536 valores de opcode
em três cenários (normal, esperas, erro na segunda tentativa de leitura de
palavra). Cada execução terminou no próximo limite de instrução, em parada
ou após 256 ciclos. Pinos, acessos e estado arquitetural acompanhado
coincidiram com a versão anterior em 7.822.639 ciclos. Esse teste verifica
regressões em relação à base e não mede a precisão frente ao hardware.

## Transferências de dados do 68000

A partir da versão com pré-busca otimizada, as transferências comuns de
byte e palavra também reaproveitam os pinos nas fases 1 e 2. A CPU guarda
o endereço lógico para erros de barramento e o valor original da escrita
para selecionar a via correta. A instrução TAS continua com sua sequência
própria. A placa consulta o cartucho diretamente em leituras de palavra
alinhadas na janela da ROM, depois de respeitar a espera periódica.
O tratamento de /VRES só é chamado pelo observador quando o sinal muda.

Repetimos quatro blocos de três rodadas (nova, anterior, anterior, nova)
com os mesmos 480 quadros, áudio e vídeo na CPU, sem janela.

| Versão | Mediana por quadro | Mínimo–máximo | FPS equivalentes |
|---|---:|---:|---:|
| Com pré-busca otimizada | 3,463 ms | 3,460–3,491 ms | 288,8 |
| Com transferências otimizadas | 3,404 ms | 3,399–3,429 ms | 293,8 |

O custo por quadro caiu 1,70% e a taxa aumentou 1,73%. Todas as rodadas
terminaram com 22.423.726 instruções e os mesmos hashes de estado
(`1b61499c31e4bd5`) e de áudio PCM (`ca48aea1122a5170`).

A comparação local com o núcleo anterior cobriu os 65.536 opcodes em
seis cenários. Aos três da pré-busca somamos esperas em leituras e
escritas com endereços iniciais pares e ímpares e um erro de barramento
durante uma transferência de dados. Os pinos, os acessos e o estado
arquitetural acompanhado coincidiram nos 16.634.261 ciclos comparados.

## Perfil após otimizar scheduler, Z80, pré-busca e barramento

Repetimos o método inicial em 22/12/2026, com as alterações locais sobre
`ebdf73e`. As 12 rodadas instrumentadas renderam 36.271 amostras. As medianas
sem e com amostragem foram 3,411 e 3,634 ms na primeira série e 3,412 e
3,668 ms na segunda. O 68000 concentrou 30,53% e 30,03% em cada série.

No controle independente, a mediana com vídeo foi **3,403 ms (293,9 FPS)**.
Em relação aos 3,875 ms iniciais, o tempo caiu 12,2% e a taxa subiu 13,9%.
Sem saída de vídeo a mediana foi 2,790 ms, uma redução de 18,0% no tempo
atual. As 36 rodadas mantiveram as 22.423.726 instruções e os hashes de
estado de referência para cada modo de vídeo.

| Componente | Inicial (ms) | Atual (ms) | Participação atual |
|---|---:|---:|---:|
| 68000 | 1,193 | 1,030 | 30,28% |
| VDP | 0,679 | 0,709 | 20,84% |
| Z80 | 0,616 | 0,535 | 15,71% |
| Scheduler e laço de avanço da placa | 0,637 | 0,430 | 12,64% |
| Barramento da placa, cartucho e portas | 0,232 | 0,196 | 5,77% |
| Mistura e saída de áudio do núcleo | 0,138 | 0,141 | 4,16% |
| Bibliotecas e código sem atribuição | 0,119 | 0,120 | 3,52% |
| YM2612 e ymfm | 0,154 | 0,114 | 3,37% |
| Atualização do nível de interrupção na placa | 0,051 | 0,064 | 1,89% |
| SN76489 | 0,056 | 0,062 | 1,83% |

Os tempos são estimativas por amostragem. A diferença entre vídeo ligado e
desligado ficou próxima da inicial (0,613 contra 0,625 ms). O aumento da
participação da VDP, por si só, não demonstra regressão na renderização.

### O que mudou dentro do 68000

Pelo agrupamento original, as demais operações passaram de 13,78% para
16,05% do quadro. Esse grupo agora inclui `sampleTransfer()` e o trecho
de `clock()` que trata as fases intermediárias do barramento. Separando
essas amostras pelas linhas de origem, obtemos a seguinte estimativa.

| Rotina ou trecho | % do quadro | ms/quadro |
|---|---:|---:|
| `clockPrefetch()`, incluindo decodificação | 7,53% | 0,256 |
| `continuePrefetch()` | 2,89% | 0,098 |
| `transfer<>()` | 3,81% | 0,130 |
| `sampleTransfer()` | 1,76% | 0,060 |
| `clock()` da verificação de `transferLatch_.active` até o retorno desse bloco | 2,69% | 0,091 |
| Restante de `clock()` | 3,42% | 0,116 |
| Outras rotinas do 68000 | 8,19% | 0,279 |

Os dois últimos grupos somam 11,61% do quadro. Entre as outras rotinas,
destacam-se `clockTestClearCompare()` (1,91%), `clockCombinedMove()` (1,67%)
e `clockArithmetic()` (1,03%). A próxima hipótese é medir quanto da rotina
`clockPrefetch()` se deve à classificação e validação dos opcodes antes de
experimentar uma tabela de decodificação. A rotina também trata exceções
e início de instrução, portanto os 7,53% não são todos recuperáveis.

Fora do 68000, `Board::advanceToM68KEdge()` concentrou 9,23% do quadro,
`Z80::tickImpl<false>()` 8,53% e `Board::observe()` 2,79%. Na VDP, composição
e seleção de pixels somaram 10,29%, leituras de planos e padrões 3,66% e
demais operações 6,89%.

## Tabela de decodificação do 68000

A tabela `constexpr` ocupa 64 KiB, um byte para cada opcode. O compilador
avalia as máscaras em ordem de prioridade e valida os operandos de MOVE.
No limite da instrução, `clockPrefetch()` consulta o grupo pelo opcode da
fila. As decisões que dependem do estado da máquina, como privilégio,
trace e interrupções, continuam na CPU. A tabela é compartilhada e não
faz parte do estado salvo.

Comparação com a versão imediatamente anterior, já com o barramento
otimizado. Repetimos quatro blocos de três rodadas (nova, anterior,
anterior, nova), 480 quadros por rodada, vídeo integral na CPU e áudio
sem janela. Usamos a mediana das seis rodadas de cada versão.

| Versão | Mediana por quadro | Mínimo–máximo | FPS equivalentes |
|---|---:|---:|---:|
| Máscaras em tempo de execução | 3,410 ms | 3,403–3,493 ms | 293,2 |
| Tabela de grupos de instruções | 3,283 ms | 3,279–3,291 ms | 304,6 |

A economia foi de 0,127 ms por quadro (3,73%), com ganho de 3,87% na taxa.
As 12 rodadas terminaram com 22.423.726 instruções acumuladas, estado
`1b61499c31e4bd5` e áudio PCM `ca48aea1122a5170`. Os números se referem à
demonstração de Green Hill nesta máquina. O efeito de cache em CPUs mais
antigas ainda precisa ser medido.

Na comparação diferencial local com o decodificador anterior, os 65.536
opcodes nos seis cenários de barramento descritos acima coincidiram nos
16.634.261 ciclos observados, incluindo pinos, acessos e estado arquitetural
acompanhado. A compilação também verifica o tamanho da tabela e exemplos
de DBcc, MOVEP, ILLEGAL e MOVE.B inválido.

## Segundo ajuste de Board::advanceToM68KEdge

A referência já inclui a tabela de decodificação do 68000. Com clock
normal, sete ciclos disponíveis e sem transferência pendente na VDP, a
placa desconta o intervalo inteiro de uma vez. Se a borda do Z80 dividir
o intervalo, a placa consulta a agenda de vídeo para os sete ciclos.
Quando não há evento, avança o contador da linha em duas partes, com o
Z80 na borda original. Caso contrário, usa o avanço normal da VDP em cada
parte. A otimização depende de os acessos atuais do Z80 não modificarem
a agenda da VDP. Bordas coincidentes mantêm a ordem YM2612, 68000 e Z80
após o avanço da VDP. O caminho de overclock continua inalterado.

Em Green Hill, alternamos quatro blocos de três rodadas (nova, anterior,
anterior, nova), com os mesmos 480 quadros, vídeo na CPU e áudio sem janela.

| Versão | Mediana por quadro | Mínimo–máximo | FPS equivalentes |
|---|---:|---:|---:|
| Após decodificação | 3,284 ms | 3,277–3,328 ms | 304,5 |
| Segundo ajuste do scheduler | 3,238 ms | 3,233–3,243 ms | 308,8 |

O tempo do quadro completo caiu 1,38% e a taxa aumentou 1,40%.
As 12 rodadas terminaram com 22.423.726 instruções acumuladas, estado
`1b61499c31e4bd5` e áudio PCM `ca48aea1122a5170`. A comparação da placa
com o avanço ciclo a ciclo também passou a conferir a linha, o ciclo
na linha e o sinal INT do Z80 a cada chamada. O ganho medido se aplica
ao núcleo com vídeo na CPU. O teste de GPU verifica equivalência visual
e de estado, sem medir a taxa de apresentação.

## Z80 em Green Hill após o segundo ajuste do scheduler

Nos 480 quadros, a contagem local dos bytes lidos nas buscas M1 apontou
575.943 ocorrências de `10h` (DJNZ), 526.243 de `7Eh` (LD A,(HL)) e 461.371
de `F2h` (JP P,nn). Essa contagem orienta a escolha de instruções e inclui
bytes em sequências com prefixos.

O sequenciador agora conclui diretamente LD r,(HL), JP nn, JP cc,nn, JR
e DJNZ sem prefixo. Ele usa os operandos já lidos e mantém o ciclo interno
de DJNZ antes do deslocamento. B é decrementado no T8. Se o salto for
tomado, PC e WZ recebem o destino no T13. Os acessos externos continuam
em `tickImpl()` e os caminhos com prefixos ou reconhecimento de interrupção
continuam com o decodificador geral.

Comparação de quatro blocos de três rodadas (nova, anterior, anterior,
nova), com vídeo completo na CPU e áudio, sem janela.

| Versão | Mediana por quadro | Mínimo–máximo | FPS equivalentes |
|---|---:|---:|---:|
| Após segundo ajuste do scheduler | 3,243 ms | 3,235–3,263 ms | 308,4 |
| Z80 com conclusão direta | 2,981 ms | 2,977–2,986 ms | 335,5 |

A economia de 0,262 ms por quadro reduziu o tempo em 8,08% e aumentou a
taxa em 8,79%. Todas as rodadas terminaram com 22.423.726 instruções do
68000, estado `1b61499c31e4bd5` e áudio PCM `ca48aea1122a5170`. O ganho é
específico deste trecho e depende das instruções do programa de som.

A verificação diferencial local comparou 256 opcodes em sete grupos
(sem prefixo, CB, ED, DD, FD, DDCB e FDCB), três estados iniciais e 100
T-states por caso. Os registros de pinos, limites de instrução, estado
arquitetural e resumo da memória final coincidiram com a versão anterior
nos 537.600 T-states examinados, com WAIT, BUSREQ, IRQ e NMI.

## Investigação de laços de espera e comparação com o BlastEm

Em 480 quadros da mesma demonstração, uma cópia instrumentada de
`clockPrefetch()` contou cada consulta à tabela de opcodes. Foram
5.496.731 decodificações e 3.999 combinações distintas de PC e opcode.
Duas posições responderam por 2.780.494 consultas (50,585%).

| PC | Instrução | Decodificações |
|---|---|---:|
| `$0029AC` | `TST.B ($F62A).W` | 1.390.247 |
| `$0029B0` | `BNE.S $0029AC` | 1.390.247 |

A extensão de sinal do endereço curto leva a `$FFF62A` no barramento de
24 bits. Uma segunda sonda registrou 480 saídas pelo salto não tomado e
480 escritas que zeraram o byte durante o intervalo vertical. Em 217.623.854
dos 430.099.200 ciclos mestres (50,599%), o PC no início do avanço estava
numa das duas posições. Isso mede tempo emulado. O custo no processador
hospedeiro ainda precisa de medição própria. Ambos os diagnósticos mantiveram
os hashes finais de estado e áudio. Seus tempos instrumentados ficam fora
das comparações de velocidade.

Na [revisão b910633 do BlastEm Libretro](https://github.com/libretro/blastem/tree/b910633a2564a167939891c1c66b8b8de0c6f22f),
o caminho JIT para x86 traduz sequências de instruções e reutiliza código
nativo. Ver [tradutor do 68000](https://github.com/libretro/blastem/blob/b910633a2564a167939891c1c66b8b8de0c6f22f/m68k_core.c#L1148-L1220),
[saltos do Z80](https://github.com/libretro/blastem/blob/b910633a2564a167939891c1c66b8b8de0c6f22f/z80_to_x86.c#L2164-L2183)
e [sincronização dos chips](https://github.com/libretro/blastem/blob/b910633a2564a167939891c1c66b8b8de0c6f22f/genesis.c#L574-L598).
A revisão exata da DLL local não foi identificada.

Primeiro experimento sugerido para o R2MEGA, ainda sem implementação,
é especializar TST.B absoluto curto e Bcc curto no sequenciador. Manter
as leituras de memória, pré-busca, esperas, amostragem de interrupções e
limites de instrução. Usar os endereços acima somente para diagnóstico.

## TST.B absoluto curto e saltos do 68000

Implementamos o experimento acima. A tabela distingue TST.B (xxx).W,
saltos de deslocamento curto, saltos com extensão e BSR. O teste mantém
as duas buscas de programa e a leitura do byte no barramento. Bcc, DBcc e
Scc consultam uma tabela de condições calculada na compilação para as 16
combinações de NZVC. O sequenciador de saltos conserva o descarte da
primeira leitura quando DBcc expira. Não há identificação de ROM,
eliminação de iterações ou fusão de instruções.

Comparamos a versão após o segundo ajuste do Z80 com a nova, em blocos
de três rodadas, seis por versão e jogo. Usamos a ordem nova, anterior,
anterior, nova em Sonic e a ordem inversa nos outros dois. Cada jogo
avançou 1.320 quadros com controles neutros antes de medir os 480 seguintes,
com áudio e vídeo na CPU, sem janela. Os trechos automáticos de Mega Man
(Genesis Mini) e Streets of Rage 2 (USA) podem incluir telas de apresentação.

| Jogo | Mediana anterior | Mediana nova | FPS anteriores | FPS novos | Ganho |
|---|---:|---:|---:|---:|---:|
| Sonic 1 | 2,990 ms | 2,855 ms | 334,5 | 350,2 | 4,71% |
| Mega Man - The Wily Wars | 2,617 ms | 2,537 ms | 382,2 | 394,2 | 3,14% |
| Streets of Rage 2 | 2,701 ms | 2,498 ms | 370,2 | 400,4 | 8,14% |

Em execução instrumentada separada, contamos consultas à tabela de opcodes.
A última coluna soma as duas formas abaixo, incluindo BRA curto e excluindo
BSR. Ela indica frequência e não representa participação no tempo de CPU.

| Jogo | Decodificações | TST.B (xxx).W | Bcc/BRA curtos | Soma |
|---|---:|---:|---:|---:|
| Sonic 1 | 5.496.731 | 1.399.919 | 1.725.543 | 56,86% |
| Mega Man | 6.508.032 | 0 | 3.035.388 | 46,64% |
| Streets of Rage 2 | 5.427.651 | 2.103.283 | 2.353.479 | 82,11% |

Os hashes de estado e áudio PCM e a contagem de instruções coincidiram por
jogo. O teste diferencial local comparou 16.634.261 ciclos nos seis cenários
com todos os opcodes e outros 15.847.232 ciclos em 5.121 opcodes selecionados
com as 16 combinações de NZVC. O teste de regressão em Moto68000BranchTests
altera o byte após DTACK e verifica os dois caminhos de BNE, os flags e as
leituras da fila de pré-busca.

## Perfil após TST.B e Bcc

Repetição de 22/12/2026 após a tabela de opcodes, o segundo ajuste do
scheduler, os caminhos diretos do Z80 e as especializações do 68000.
Mesmo trecho de Green Hill, 1.320 quadros de aquecimento e 480 medidos
por rodada. As 12 rodadas instrumentadas das duas séries ABBA renderam
30.397 amostras. As medianas sem e com amostragem foram 2,855 e 3,075 ms
na primeira série e 2,864 e 3,059 ms na segunda.

A mediana do controle independente com vídeo integral na CPU foi
**2,838 ms por quadro (352,3 FPS)**, ganho de 19,9% na taxa desde o
segundo perfil e de 36,5% desde o inicial. Como antes, cada custo abaixo
é a mediana de controle multiplicada pela participação média nas amostras.
As colunas de tempo são em milissegundos por quadro.

| Componente | Inicial | Segundo perfil | Atual | % atual |
|---|---:|---:|---:|---:|
| 68000 | 1,193 | 1,030 | 0,781 | 27,52% |
| VDP | 0,679 | 0,709 | 0,667 | 23,50% |
| Z80 | 0,616 | 0,535 | 0,429 | 15,13% |
| Scheduler e laço de avanço da placa | 0,637 | 0,430 | 0,360 | 12,68% |
| Barramento da placa, cartucho e portas | 0,232 | 0,196 | 0,178 | 6,28% |
| Mistura e saída de áudio do núcleo | 0,138 | 0,141 | 0,149 | 5,24% |
| YM2612 e ymfm | 0,154 | 0,114 | 0,112 | 3,94% |
| SN76489 | 0,056 | 0,062 | 0,065 | 2,29% |
| Atualização de interrupção na placa | 0,051 | 0,064 | 0,065 | 2,27% |
| Bibliotecas e código sem atribuição | 0,119 | 0,120 | 0,032 | 1,14% |
| **Quadro** | **3,875** | **3,403** | **2,838** | **100%** |

A função local de avanço entre as bordas do Z80 e do 68000 apareceu
como `operator()` em Board.cpp. As 194 amostras dessas duas linhas foram
atribuídas ao scheduler. Pelo agrupamento automático anterior, ficariam
no barramento (12,04% e 6,91% para scheduler e barramento, respectivamente).
O arredondamento e a atribuição de código inline limitam a comparação.

### Rotinas com maior participação

As porcentagens usam o quadro inteiro como denominador. As rotinas abaixo
já estão incluídas nos componentes da tabela acima.

| Rotina ou grupo | % do quadro |
|---|---:|
| VDP, composição e seleção de pixels | 11,91% |
| Board::advanceToM68KEdge, excluindo a função local | 9,01% |
| Z80::tickImpl<false> | 8,61% |
| Moto68000::clock | 6,67% |
| Board::sampleAudio | 4,59% |
| Moto68000::transfer, ambas as variantes | 4,58% |
| Moto68000::clockPrefetch e continuePrefetch | 4,37% |
| VDP, leituras de planos e padrões | 4,18% |
| Board::observe | 3,36% |
| Z80::continueFetch | 2,57% |
| Moto68000::clockBranch | 1,54% |
| Moto68000::clockTestByteAbsolute | 0,94% |

### Controles de vídeo e meta de 500 FPS

- Sem saída de vídeo, a mediana foi 2,241 ms contra 2,838 ms com todos os
  pixels na CPU. O custo caiu 21,0%. A VDP continuou em execução.
- Em um controle adicional de 12 rodadas alternadas, a CPU preparou os
  dados de composição via `deferComposition(true)` em 2,528 ms por quadro
  para o núcleo completo, contra 2,837 ms com composição na CPU. A economia
  foi de 10,9%. Não houve envio, execução de shaders ou apresentação na GPU.
- As 48 rodadas terminaram com 22.423.726 instruções acumuladas. Os hashes
  de estado foram `1b61499c31e4bd5` com vídeo integral ou composição adiada
  e `f6e8f1d3013135b2` com saída desligada.
- Para 500 FPS, o orçamento é de 2,000 ms. Faltam economizar 0,838 ms
  (29,5%) com composição na CPU. Mesmo sem saída faltam 0,241 ms.
  Isso reforça a prioridade de otimizações que beneficiem os dois modos.

Um próximo experimento pequeno é calcular a contribuição FM de cada canal
(`fm * 3 / 4`) quando a amostra do YM2612 muda e reutilizá-la no mixer,
mantendo a integração do PSG a cada borda do Z80. Conferir truncamento de
valores negativos, reset, restauração e hash PCM. Os 4,59% de sampleAudio
incluem outras tarefas. O ganho dessa hipótese ainda precisa ser medido.
