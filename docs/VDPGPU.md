# Composição do Mega Drive na GPU

Primeiro protótipo em `feature/VDPGPU`, 21/12/2026. A referência foi a implementação do R2SEGA8, incluindo o guia de migração, o backend SDL GPU e o compilador dos presets.

## Uso

No Windows com Direct3D 12, ativar **Options > Display > Render with GPU**. A janela é recriada com o jogo em andamento. Desativar a opção recupera o renderizador anterior. A opção começa desligada. O perfil do emulador ou do jogo pode registrar a escolha como renderer 4. A preferência manual em `resources/renderer.ini` continua sendo a do renderer convencional.

Scanlines, escala, máscaras de camadas e os cinco presets funcionam na composição direta. **Smooth Dithering** e **Enable Transparency** podem ficar ligados juntos ou separadamente. A troca dos filtros mantém a janela e a composição direta.

## Da placa à tela

- `src/Core/VDP/VDP.cpp` mantém o relógio, FIFO, DMA, interrupções, colisões, avaliação de sprites e leituras temporizadas dos planos no núcleo. O VDP guarda os padrões depois do fetch. Isso preserva diferenças entre leituras de VRAM na mesma linha.
- `VideoRaster.h` guarda uma linha por scanline. O prefixo capturado usa um byte por pixel para cor e prioridade do sprite e o bit de exibição. O backdrop, shadow/highlight e as máscaras de camadas ficam na linha. Se algum desses valores, a exibição, a largura ou a CRAM mudar durante a região ativa, a CPU resolve o restante da linha em ARGB. O mesmo mecanismo preserva a imagem durante uma pausa ou save no meio da linha.
- `capturePair` copia os padrões já lidos e mantém os bits de paleta, prioridade e janela. Endereço, inversões e coordenada vertical já foram aplicados na leitura. Os dados completos da emulação continuam disponíveis para os filtros da CPU.
- `packFrame` escreve uma tabela de 224 entradas de 24 bytes. Cada entrada contém quatro deslocamentos em palavras de 32 bits (paleta, plano A, plano B e pixels), os atributos e o comprimento do prefixo, mais os scrolls. Cada plano tem 17 pares em H32 ou 21 em H40. O primeiro par cobre a coluna parcial. O sufixo ARGB começa na primeira palavra livre após o prefixo. A margem invisível de H32 permanece na CPU.
- Paletas, planos e sequências de pixels iguais aos da linha anterior reutilizam o mesmo deslocamento. Linhas parciais mantêm o bloco de pixels exclusivo. Cada envio é autossuficiente, pois a SDL pode alternar os buffers. Apenas os bytes ocupados são enviados, mesmo com a reserva de memória dimensionada para o pior caso.
- `shaders/megadrive.hlsl` é embutido pelo CMake e compilado como DXBC cs_5_1. Uma invocação por pixel, em grupos 16×16, extrai o índice do tile e resolve janela, planos A/B, prioridades, sprites, sombra, realce e scanlines. H32 usa 256×224 e H40 usa 320×224.
- `src/Systems/VDPGPU.cpp` usa o dispositivo emprestado do renderer SDL. O upload precede o compute na mesma fila. A saída RGBA8 tem uma vista SDL reutilizada. O modo normal não lê pixels da GPU. O verificador usa download e fence para comparar com o ARGB da CPU.
- `src/Window/Window.cpp` consome o raster antes de liberar a thread de emulação para o próximo quadro. `NtscShaderPipeline` e `DirectShaderPasses` executam Gauss, HQ2, CRT, CRT 3D e ScaleFX no mesmo dispositivo. Gauss seleciona os presets de 256 ou 320. A LUT do HQ2 usa amostragem pontual. Hyllian preserva os bytes sRGB. ScaleFX conserva alfa nos passes intermediários. O último passe é opaco.
- Saves e rewind continuam armazenando pixels e amostras do núcleo. A reconstrução sob demanda usa a mesma função de composição da CPU. A gravação frequente de estados pode reduzir o ganho. A restauração descarta o raster transitório. O formato dos saves permanece igual.

## Reprodução

Na raiz, com a compilação Release configurada em `build`, executar em PowerShell.

```powershell
cmake --build build --target all vdpgpu_check -j 6
ctest --test-dir build --output-on-failure -j 4
build/vdpgpu_check.exe
build/vdpgpu_check.exe "caminho/para/jogo.zip"
build/vdpgpu_check.exe --benchmark "caminho/para/jogo.zip"
build/vdpgpu_check.exe --benchmark-tab "caminho/para/jogo.zip"
build/vdpgpu_check.exe --benchmark-window "caminho/para/jogo.zip"
build/vdpgpu_check.exe --compare-present "caminho/para/jogo.zip"
Push-Location build
./window_smoke_tests.exe --render-switches
Pop-Location
```

O verificador aceita várias ROMs. Sem ROM, verifica o volume de linhas repetidas, os quatro alinhamentos do prefixo e as linhas compostas pela CPU. Também compara cenas sintéticas com H32, H40, sombra, alteração de CRAM durante a linha e scanlines de 25%. A suíte de janela exige desktop Windows com os renderizadores Software, DirectX 11, OpenGL e Vulkan, além de Direct3D 12 para a nova opção.

## Referência antes da compactação

Passaram os 57 testes CTest e a troca de renderer com os cinco shaders em ambas as larguras. A comparação de pixels antes dos presets cobriu 360 quadros por jogo em Sonic The Hedgehog, Columns, Streets of Rage 2, Castle of Illusion, Mega Man The Wily Wars (Genesis Mini) e Mickey Mania. Foram 2.160 quadros sem divergência. Mega Man apresentou 354 em H32 e seis em H40. Os demais jogos apresentaram H40. Os saves intermediários e finais coincidiram byte a byte. A comparação cobre a execução inicial das ROMs, sem controles automáticos.

O benchmark avança 360 quadros, restaura o mesmo estado para cada rodada e mede 300 quadros por rodada, alternando a ordem dos modos. A tabela mostra a mediana de três rodadas. Inclui emulação, geração de áudio, envio à GPU e espera final. Exclui janela, shaders de apresentação, leitura de volta, rewind e VSync.

| Jogo | CPU (ms/quadro) | GPU (ms/quadro) | Redução do tempo |
|---|---:|---:|---:|
| Sonic The Hedgehog | 4,462 | 4,007 | 10,2% |
| Mega Man The Wily Wars | 3,833 | 3,658 | 4,6% |

## Referência durante o jogo

Antes da compactação, na primeira fase de Green Hill, o usuário mediu 250 FPS em média com a composição pela CPU (4,00 ms por quadro) e 235–240 FPS com a GPU (4,17–4,26 ms por quadro). A taxa caiu de 4% a 6%. O tempo por quadro inclui a emulação e não isola o custo da GPU.

Após a compactação, o usuário repetiu o teste em Green Hill e observou desempenho muito próximo nos dois modos, com pequena vantagem para a CPU. Não houve nova medição numérica de FPS.

O modo `--benchmark` envia cada quadro à GPU. Em avanço rápido com TAB, o Engine apresenta um a cada quatro quadros emulados. Com rewind desligado, pula a geração de vídeo nos três intermediários. Com rewind ligado, produz os pixels para o histórico. Para investigar a queda, repetir o mesmo trecho com os mesmos filtros, shaders e configuração de rewind, medindo separadamente a emulação, o envio e a apresentação.

## Transferência compactada

O verificador informa a média de bytes efetivamente enviados por apresentação. O tamanho reservado para acomodar a linha mais cara não entra nessa média. A versão anterior sempre enviava 495.488 bytes. Na janela de medição após 360 quadros de aquecimento, os resultados foram os seguintes.

| Jogo | Cada quadro | A cada quatro quadros (`--benchmark-tab`) |
|---|---:|---:|
| Sonic The Hedgehog | 108.894 bytes | 109.356 bytes |
| Mega Man The Wily Wars | 12.531 bytes | 12.536 bytes |

A validação após a mudança repetiu os 57 testes, a troca de renderizadores com os cinco shaders e os 2.160 quadros das seis ROMs. Os pixels e os saves continuaram iguais aos da CPU. Nos 360 quadros iniciais de cada jogo, que incluem telas de abertura, as médias por envio foram 22.955 bytes em Sonic, 28.029 em Columns, 13.616 em Streets of Rage 2, 15.541 em Castle of Illusion, 13.742 em Mega Man e 47.562 em Mickey Mania.

O modo `--benchmark-tab` reproduz o descarte de vídeo em três de cada quatro quadros, sem rewind, janela ou sobreposição com a apresentação. Cada rodada mede 300 quadros emulados e 75 envios. O tempo de envio inclui a preparação do buffer e a submissão pelo host. A espera final da GPU entra apenas no tempo total.

Em duas comparações alternadas antes/depois com Sonic, o volume por envio caiu 77,9%. As medianas de tempo total no modo GPU foram de 3,731 para 3,715 ms e de 3,688 para 3,741 ms por quadro emulado. O custo de submissão variou de 82,8 para 56,9 µs e de 51,6 para 70,6 µs. Não houve ganho consistente de tempo. O resultado depende da repetição dos planos e dos sprites na cena. O teste sem janela não mede Green Hill durante o jogo.

## Sincronização, captura e sobreposição

O teste `--benchmark-window` usa a janela SDL, o menu Display e a mesma classe de execução da emulação usada pelo Engine. Para cada modo, restaura o estado após 360 quadros, descarta dez apresentações de aquecimento e mede 75 apresentações (300 quadros emulados). O primeiro quadro descartado de cada grupo avança em paralelo à apresentação. O teste usa a sequência automática da ROM, sem controle do jogador, rewind ou reprodução de áudio. Registra o tempo anterior ao início do trabalho paralelo, a duração de SDL_RenderPresent e o tempo em que a apresentação termina depois da emulação. Os tempos se sobrepõem.

1. **Apresentação.** No teste `--compare-present` com Sonic, MAILBOX consumiu em média 6,52 ms em SDL_RenderPresent com um quadro pendente e 6,31 ms com dois. IMMEDIATE consumiu 0,060 e 0,064 ms respectivamente. Mantivemos o limite de um quadro da SDL. Ao acelerar com TAB ou R2, o renderer GPU tenta IMMEDIATE. Pode ocorrer tearing durante o avanço rápido. Ao soltar, o VSync volta à preferência do usuário. Se estava desligado, restauramos MAILBOX. A alteração de modo ocorre somente nas transições.
2. **Captura.** Após o fetch dos sprites, cada evento da captura direta registra 16 pixels e os dois pares de tiles disponíveis naquele instante. A agenda do VDP conserva os eventos de interrupção e as leituras temporizadas dos planos. Em H32, o agrupamento exige que o atraso de exibição esteja estável. Uma mudança no meio do grupo ou uma leitura do quadro parcial limita a captura aos dots já transcorridos. O restante usa a composição normal. Na comparação sem janela com envio de todos os quadros de Sonic, o custo total do modo GPU caiu de 3,983 para 3,249 ms por quadro.
3. **Sobreposição.** Assim que a cópia compactada está no buffer de transferência da SDL, a janela pode liberar a placa para o próximo quadro. A submissão, os shaders e a apresentação passam a ocorrer em paralelo à emulação. O callback é executado no máximo uma vez. Com o debugger aberto a placa permanece disponível para consulta. Se o envio falhar depois da liberação, a recuperação ocorre no quadro seguinte para evitar leitura concorrente.

Resultados com janela em três execuções alternadas da mesma sequência de Sonic. FPS corresponde a quadros emulados por segundo, com uma apresentação a cada quatro quadros.

| Versão | FPS CPU | FPS GPU | SDL_RenderPresent na GPU | Tempo antes de liberar a placa na GPU |
|---|---:|---:|---:|---:|
| Atual, primeira execução | 273 | 319 | 0,062 ms | 29,9 µs |
| Anterior às três mudanças | 272 | 240 | 6,321 ms | 65,3 µs |
| Atual, segunda execução | 268 | 299 | 0,964 ms | 47,9 µs |

A duração da apresentação ainda varia com a máquina e o compositor da área de trabalho. Após os ajustes de sincronização, captura em grupos e sobreposição, o usuário mediu 260–270 FPS com a GPU em Green Hill (3,70–3,85 ms por quadro). Isso corresponde a um ganho de 4% a 8% sobre a referência anterior de 250 FPS em média na CPU. Com shaders ativados, o usuário também observou 270 FPS em Green Hill, dentro da faixa anterior. A medição não discrimina os presets.

## Filtros de vizinhança

Com os dois filtros desligados, o compositor usa somente o passe original. Ao ativar um filtro pela primeira vez, o renderer compila os programas necessários e reserva 20 planos de 320 × 224 palavras (5,47 MiB) no dispositivo. A primeira ativação pode provocar uma pausa breve. Os passes usam a mesma fila da SDL, sem baixar o quadro para a CPU.

1. O passe de decodificação de `shaders/filters.hlsl` separa o fundo, a origem do pixel e as informações de sprite. Para transparência, preserva os dois planos, inclusive as cores ocultas, e a coordenada Y original de cada par. Linhas parciais levam oito palavras adicionais por pixel no sufixo da CPU. O bit 31 dos atributos da linha indica a presença dos metadados.
2. **Smooth Dithering** alinha as linhas pelo scroll do plano, procura padrões contínuos, pares e linhas esparsas e protege sprites visíveis. Escritas atômicas dão prioridade aos padrões contínuos e preservam a ordem de pintura entre linhas.
3. **Enable Transparency** procura padrões de 4×4 ou 6×4 em cada plano. Depois de resolver sobreposições e suavizar bordas, examina até 32 linhas acima de cada faixa para reconstruir degradês. Dois passes escolhem a origem e aplicam a cor. Como na CPU, é preciso capturar um quadro completo e o modo entrelaçado 2 desativa a transparência. O rewind pode exibir uma imagem já filtrada do histórico.
4. A saída combina o fundo suavizado com a recomposição das regiões translúcidas por prioridade, incluindo janela, sprites, sombra e realce. Scanlines e presets vêm depois.

O comando `build/vdpgpu_check.exe` compara os seis cenários de filtros compartilhados com os testes do núcleo em quatro modos de vídeo e três combinações de filtros. Cada ROM acrescenta 360 quadros normais e 12 quadros com captura de transparência, alternando a suavização. Para medir o custo, usar `build/vdpgpu_check.exe --benchmark-filters "caminho da ROM"`. A mediana de três execuções cobre 300 quadros após 360 de aquecimento, sem janela e com envio de todos os quadros.

### Sonic em Green Hill com todos os filtros

No teste manual com todos os filtros ligados e os shaders desligados, o usuário observou **220–230 FPS na CPU** e **260–270 FPS na GPU**. A GPU manteve a faixa observada antes da ativação dos filtros. Pelos pontos médios das faixas (225 e 265 FPS), a GPU entregou cerca de 18% mais quadros por segundo nesse trecho.

### Sonic sem janela

Medição local com `--benchmark-filters`, em milissegundos por quadro emulado. O teste inclui o núcleo e a espera pela conclusão da fila ao final de cada rodada. Não inclui a apresentação, o VSync ou os presets.

| Filtros | CPU | GPU |
| --- | ---: | ---: |
| Nenhum | 5,362 | 3,678 |
| Smooth Dithering | 5,765 | 3,708 |
| Enable Transparency | 6,119 | 3,692 |
| Ambos | 6,376 | 3,699 |

A diferença observada entre a GPU com ambos e sem filtros foi de 0,021 ms por quadro. A captura de transparência elevou o envio médio de 108.894 para 172.525 bytes por quadro nesse trecho. Os valores medem o intervalo automático da ROM e devem ser avaliados separadamente do teste manual em Green Hill.

## Composição em grupos na CPU

Sem captura de transparência, a CPU também pode avançar em grupos de 16 pixels quando os dois planos já foram lidos. Os pares permanecem disponíveis até o fim da linha, dispensando uma cópia para o raster da GPU. Alterações na paleta, nas camadas, na largura, na intensidade ou na exibição encerram o grupo e compõem somente os pixels cuja posição já passou. Uma leitura de pixels ou um save também resolve o trecho pendente. A captura de transparência na CPU conserva a composição pixel a pixel.

Em Sonic The Hedgehog (USA, Europe), a mediana local caiu de 4,428 para 3,362 ms por quadro (24,1% menos tempo). O teste usou uma cópia temporária de `tests/CoreBenchmark.cpp` em Release, somente a medição de vídeo com áudio, sem janela, filtros ou descarte de quadros. Foram três rodadas de 360 quadros de aquecimento e 240 medidos por versão. A comparação final executou a versão otimizada antes da base `62f4006`. Ambas terminaram com 8.258.741 instruções e o hash de estado `43585a9dcc2117bf`. O trecho é automático e não corresponde ao teste manual com TAB em Green Hill.
