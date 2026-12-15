# R2MEGA — Relatório de auditoria técnica: MC68000 e VDP

**Data:** 15 de dezembro de 2026  
**Revisão auditada:** [`041fbfffee1c51d259e83fa621cf549707c88c5d`](https://github.com/jpaulobf/R2MEGA/tree/041fbfffee1c51d259e83fa621cf549707c88c5d)  
**Escopo:** núcleo MC68000 próprio, VDP Mode 5 NTSC, interfaces de barramento, scheduler e testes.  
**Objetivo:** fornecer ao João e ao Codex um backlog técnico reproduzível, priorizado e orientado à fidelidade do hardware, sem regressões de compatibilidade ou desempenho.

> Este é um relatório de auditoria, não um patch. Nenhuma alteração foi feita no repositório. As notas são avaliações qualitativas, não percentuais de compatibilidade. Resultados de MAME são referências diferenciais, não prova definitiva do comportamento do silício. Antes de alterar o núcleo, confirmar se o HEAD atual ainda corresponde ao código analisado.

## 1. Resumo executivo

| Componente | Avaliação | Evidência | Principal oportunidade |
|---|---:|---|---|
| MC68000 | **8,8/10** | 29/29 executáveis de teste internos; 60.000 vetores externos executados | Exceções de endereço em branches e sequência de micro-operações de MUL/DIV |
| VDP | **8,2/10** | 6/6 executáveis de teste internos/de integração; sondagens sintéticas adicionais | Read buffer, SAT cache, sprite masking e alinhamento H/V |

**Conclusão:** não há motivo para substituir os núcleos próprios. Ambos têm uma base muito promissora. O M68000 está particularmente avançado na precisão de instruções e ciclos; o VDP já renderiza dot a dot, mas ainda aproxima o pipeline e alguns estados internos do chip.

### Convenções de prioridade e evidência

- **P0:** corrigir falhas reproduzíveis ou comportamento que pode comprometer a execução da ROM.
- **P1:** aperfeiçoar precisão temporal/interna com regressões automatizadas.
- **P2:** ampliar cobertura, observabilidade ou arquitetura.
- **Confirmado:** comportamento observado em código executado nesta auditoria.
- **Diferencial:** diferença observada contra uma referência de software.
- **A validar:** hipótese da leitura do código/ documentação; necessita de ROM de teste ou hardware.

## 2. MC68000 — avaliação

Arquivos: [`Moto68000.cpp`](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/CPU/Moto68000/Moto68000.cpp) (4.066 linhas), [`Moto68000.h`](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/CPU/Moto68000/Moto68000.h), [`M68KBus.h`](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/Bus/M68KBus.h).

### 2.1. Pontos fortes a preservar

- Execução ciclo a ciclo, com máquinas de estados por família de instruções, em vez de execução atômica seguida da soma de ciclos.
- Transferências de barramento em quatro fases (pares S0–S7), seleção UDS/LDS, function codes, espera DTACK, read-modify-write, erros de endereço e de barramento.
- Prefetch de duas palavras e sequenciamento de palavras de extensão, leituras e escritas.
- MUL/DIV com tempos dependentes dos operandos, inclusive overflow antecipado.
- Tratamento cuidadoso de X/N/Z/V/C, Z cumulativo, BCD, A7 com incremento de byte especial, MOVEM e MOVEP.
- Exceções, SSP/USP, trace, interrupções mascaráveis, nível 7, autovetor, vetor de dispositivo e spurious interrupt.
- Serialização explícita de micro-operações em andamento, estado da fila e ciclos de barramento: fundamental para rewind, save states e determinismo.

### 2.2. Testes internos

Compilei o núcleo e o disassembler com GCC 14.2 em Linux e executei **29/29** programas `tests/Moto68000*Tests.cpp` com sucesso. Isso não equivale a uma cobertura exaustiva dos opcodes.

Uma forma equivalente de repetir os testes a partir do repositório:

```bash
cmake -S . -B build -DR2MEGA_BUILD_GUI=OFF -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build -R '^m68k_.*tests$' --output-on-failure
```

### 2.3. Testes diferenciais externos

Usei o próprio [`Moto68000VectorRunner.cpp`](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/tests/Moto68000VectorRunner.cpp) e 24 grupos de 2.500 vetores do [SingleStepTests/m68000](https://github.com/SingleStepTests/m68000/tree/64b253116a3de04aaac4346c43680960dc9b67e5), produzidos pelo núcleo microcodificado do MAME. Comparei registradores, SR, PC/prefetch, memória esperada, ciclos, transações e conclusão da instrução. A tradução local ajustou o PC MAME (next-prefetch address, PC efetivo + 4 em fronteiras normais) e normalizou endereço/byte e UDS/LDS.

| Grupo | Total | Correspondência exata | Divergências |
|---|---:|---:|---:|
| NOP | 2.500 | 2.500 | 0 |
| MOVE.q | 2.500 | 2.500 | 0 |
| MOVE.b | 2.500 | 2.500 | 0 |
| MOVE.l | 2.500 | 2.500 | 0 |
| ADDX.l | 2.500 | 2.500 | 0 |
| SUBX.w | 2.500 | 2.500 | 0 |
| ABCD | 2.500 | 2.500 | 0 |
| SBCD | 2.500 | 2.500 | 0 |
| DIVS | 2.500 | 1.308 | 1.192 (trace) |
| DIVU | 2.500 | 1.309 | 1.191 (trace) |
| MULS | 2.500 | 1.339 | 1.161 (trace) |
| MULU | 2.500 | 1.283 | 1.217 (trace) |
| MOVEM.l | 2.500 | 2.500 | 0 |
| MOVEP.w | 2.500 | 2.500 | 0 |
| Bcc | 2.500 | 1.830 | 670 |
| DBcc | 2.500 | 1.868 | 632 |
| JSR | 2.500 | 2.500 | 0 |
| RTE | 2.500 | 2.500 | 0 |
| ILLEGAL_LINEA | 2.500 | 2.500 | 0 |
| CLR.l | 2.500 | 2.500 | 0 |
| LEA | 2.500 | 2.500 | 0 |
| **Subtotal considerado** | **52.500** | **46.437 (88,45%)** | **6.063** |
| TAS (excluído da nota) | 2.500 | 392 | 2.108 |
| TRAPV (excluído da nota) | 2.500 | 2.500 | 0 |
| STOP (excluído da nota) | 2.500 | 1.270 | 1.230 |
| Total bruto | 60.000 | 50.599 | 9.401 |

Dos 52.500 vetores considerados, **51.198 (97,52%)** coincidem em estado final e ciclos. Os 4.761 casos de MUL/DIV divergentes diferem exclusivamente no trace. Os 1.302 casos Bcc/DBcc divergem também em memória e/ou registradores, além dos ciclos.

TAS e TRAPV foram excluídos porque o README do conjunto MAME alerta para limitações nesses testes (TAS não representa corretamente o ciclo RMW especial; TRAPV tem uma ressalva do mantenedor). STOP foi excluído por divergência de convenção do PC durante o estado parado: na amostra, o R2MEGA avança PC em 4 enquanto o PC normalizado de MAME permanece na instrução e o prefetch permanece igual. Isso requer validação específica; não é uma confirmação de bug na CPU. Os números acima caracterizam **uma amostra**, não a matriz completa.

### 2.4. Reprodução da amostra externa (sem depender do `m68000_matrix.py`)

Se o script completo de auditoria estiver disponível localmente, preferi-lo. Caso contrário, o conversor abaixo reproduz a comparação desta auditoria usando o runner do R2MEGA, o `decode.py` fornecido pelo repositório SingleStepTests/m68000 e os arquivos `v1/*.json.bin` da revisão fixada. Salvar ao lado do `decode.py` como `audit_sample.py`, passando o caminho do executável `m68k_vector_runner`.

```python
import collections, pathlib, struct, subprocess, sys
from decode import decode_test, REG_ORDER

pack = lambda *xs: struct.pack('<' + 'I'*len(xs), *xs)
kinds = {'n':0, 'r':1, 'w':2, 't':3, 're':4, 'we':5}

def snapshot(s):
    regs = [((s[k]-4) & 0xffffffff) if k == 'pc' else s[k]
            for k in REG_ORDER]
    return (pack(*regs, *s['prefetch'], len(s['ram'])) +
            b''.join(pack(a,v) for a,v in s['ram']))

def transaction(t):
    k = kinds[t[0]]
    if k == 0:
        return pack(0,t[1],0,0,0,0)
    _, cycles, fc, addr, size, val, uds, lds = t
    if k >= 4:
        addr &= ~1; val = 0
    elif size == '.b':
        if lds and not uds:
            addr |= 1; val &= 0xff
        elif uds and not lds:
            addr &= ~1; val >>= 8
    return pack(k,cycles,fc,addr,2 if size=='.w' else 1,val)

for group in sys.argv[2:]:
    content = pathlib.Path('v1',group+'.json.bin').read_bytes()
    magic, count = struct.unpack_from('<II',content)
    assert magic == 0x1a3f5d71
    ptr, payload, names = 8, [], []
    for _ in range(count):
        ptr,t = decode_test(content,ptr)
        if not t['length']:
            continue
        # Heurística da amostra; não é oráculo definitivo para STOP.
        stopped = (group=='STOP' and bool(t['initial']['sr']&0x2000)
                   and len(t['transactions'])==1)
        payload.append(pack(t['length'],int(stopped)) +
            snapshot(t['initial']) + snapshot(t['final']) +
            pack(len(t['transactions'])) +
            b''.join(transaction(x) for x in t['transactions']))
        names.append(t['name'])
    result = subprocess.run([sys.argv[1]], input=b''.join(payload),
                            capture_output=True, check=True).stdout
    assert len(result)==len(names)
    hist = collections.Counter(result)
    print(group,len(result),'exact=',hist[0],dict(sorted(hist.items())))
    print('first mismatches:',[(n,m) for n,m in zip(names,result) if m][:3])
```

Exemplo (a partir da pasta que contém os dados de referência):

```bash
python audit_sample.py /caminho/m68k_vector_runner NOP MOVE.q MOVE.b MOVE.l ADDX.l SUBX.w ABCD SBCD DIVS DIVU MULS MULU MOVEM.l MOVEP.w TAS Bcc DBcc JSR RTE TRAPV ILLEGAL_LINEA CLR.l LEA STOP
```

Bitmask do runner: `1` registradores, `2` SR, `4` PC/prefetch, `8` RAM esperada, `16` ciclos, `32` trace, `64` execução/boundary, `128` STOP. As diferenças são combinadas por OR (por exemplo, 56 = RAM + ciclos + trace; 57 inclui registradores). O conversor tem a mesma normalização da amostra; confirmar formatos de outros oráculos separadamente.

## 3. Backlog técnico — MC68000

### CPU-01 — Address error em Bcc/DBcc [P0, diferencial confirmado]

**Onde:** [`beginFault()` L429–556](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/CPU/Moto68000/Moto68000.cpp#L429), [`clockException()` L558](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/CPU/Moto68000/Moto68000.cpp#L558), decode de branches L3099–3152 e prefetch L3945.

**Problema observado:** `branchActive_` não é explicitamente contemplado na condição `accurateAddress` de `beginFault()`. O caminho de erro pode usar `legacyLongWords`, salvar a posição incorreta do PC e omitir a transação de tentativa com AS desativado. DBcc também modifica o contador antes de confirmar a primeira busca do destino.

**Vetor 1** — arquivo `v1/Bcc.json.bin`, nome `001 Bcc -85 69ab` (BVS.S), opcode `$69AB`, PC inicial efetivo `$00BADCB2`, SR `$220A`, destino ímpar `$00BADC5F`:

| Elemento | R2MEGA | Referência MAME |
|---|---|---|
| Clocks totais | 52 | 60 |
| PC no frame de exceção | `$00BADCB2` | `$00BADCB4` |
| Transação de endereço inválido | Não observada como tal | Read address error, 4 clocks, FC=6, endereço físico `$BADC5E` |
| Escritas do frame | Sequência legacy | Ordem de palavras específica do address error |
| PC final do handler | `$51C02176` | `$51C02176` |

**Vetor 2** — `v1/DBcc.json.bin`, `000 DBcc D7, # 5ecf`, opcode `$5ECF`, PC efetivo `$001D782A`, displacement `$97FD`, SR `$A102`:

- R2MEGA: 52 ciclos; MAME: 60 ciclos.
- PC salvo: `$001D782A` vs `$001D782E`.
- Registrador do loop, memória do frame e trace também diferem.
- Destino ímpar `$001D1029`; tentativa de acesso no endereço físico alinhado `$001D1028`.

**Implementação proposta:**

- [ ] Modelar especificamente o estágio de fault da sequência de branch (tomado e DBcc expirado), não apenas adicionar indiscriminadamente oito ciclos.
- [ ] Preservar PC/IR e SSW adequados à fase do erro; verificar a ordem de escrita do quadro de 14 bytes e os function codes.
- [ ] Representar os quatro ciclos de tentativa no barramento com AS desativado quando pertinente.
- [ ] Determinar exatamente quando DBcc altera a palavra baixa do contador em cada caminho; preserve a palavra alta de Dn.
- [ ] Acrescentar regressões para Bcc e DBcc em supervisor/usuário, destino par/ímpar, condição verdadeira/falsa, contador expirado e word/byte displacement.

**Aceitação:** reduzir/eliminar as 670 divergências Bcc e 632 DBcc na amostra, justificar eventuais diferenças da referência e manter todas as suítes internas aprovadas. Confirmar o frame e os ciclos em hardware real quando possível.

### CPU-02 — MUL/DIV: posição dos ciclos internos e tentativa de leitura ímpar [P1, diferencial confirmado]

**Onde:** [`clockMultiplyDivide()` L1514](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/CPU/Moto68000/Moto68000.cpp#L1514), estágios `Extensions`, `AddressIdle`, `Read` (especialmente L1697–1700) e parâmetros de decode.

**Importante:** todos os 10.000 vetores MUL/DIV coincidiram em estado final e ciclos totais. Não reescrever a matemática nem alterar globalmente as latências. A falha está no **ordenamento** das operações do barramento.

| Instrução | Divergências trace | Com address error na referência | Sem address error |
|---|---:|---:|---:|
| DIVS | 1.192 | 982 | 210 |
| DIVU | 1.191 | 954 | 237 |
| MULS | 1.161 | 952 | 209 |
| MULU | 1.217 | 999 | 218 |
| **Total** | **4.761** | **3.887** | **874** |

**Caso com acesso válido** — `v1/MULS.json.bin`, `003 MULS (d8, A2, Xn), D3 c7f2`:

```text
R2MEGA: READ.P 4 @D5B2DC → IDLE 2 → READ.D 4 @16AB62 → READ.P 4 @D5B2DE → IDLE 46
MAME:   IDLE 2 → READ.P 4 @D5B2DC → READ.D 4 @16AB62 → READ.P 4 @D5B2DE → IDLE 46
Total: 60 clocks em ambos. SR, PC e registradores coincidem.
```

**Caso adicional:** `v1/DIVS.json.bin`, `025 DIVS (d8, PC, Xn), D1 83fb` apresenta a mesma troca dos dois ciclos ociosos e do primeiro prefetch.

**Caso com acesso ímpar** — `v1/MULS.json.bin`, `000 MULS (A0), D7 cfd0`:

```text
R2MEGA: IDLE 12 → empilhamento do frame de address error...
MAME:   READ ADDRESS ERROR 4 @3B40A0 FC=5 → IDLE 8 → mesmo empilhamento...
Total: 58 clocks em ambos; o trace diverge.
```

**Implementação proposta:**

- [ ] Reposicionar os dois clocks de indexação antes do prefetch nas formas relevantes, incluindo PC-indexed; verificar se outros modos têm sequências próprias.
- [ ] Fazer a tentativa de leitura ímpar ser observável como address error sem AS ativo, usando ou adaptando `clockAddressError`.
- [ ] Compensar os ciclos ociosos subsequentes quando necessário; não aumentar o total dos casos que já coincidem.
- [ ] Cobrir casos normais, overflow, divisão por zero, acesso ímpar e acessos com wait states.

**Aceitação:** conservar 10.000/10.000 correspondências de estado e ciclos e aumentar a correspondência do trace até a referência (ou documentar diferenças validadas no hardware).

### CPU-03 — Amostragem de IPL, trace e interações de exceção [P1, a validar]

**Onde:** [`clockPrefetch()` L2911–2953](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/CPU/Moto68000/Moto68000.cpp#L2911), `driveInterruptLevel()`, `clockInterruptAcknowledge()`, integração em `Board`.

O atendimento é decidido na fronteira das instruções. É uma base funcional, mas o instante de **amostragem** de IPL e o latch do pedido podem ser distintos do instante de atendimento. Ainda não há uma divergência independente confirmada para esse item.

- [ ] Testar transições IPL ciclo a ciclo durante instruções curtas, longas, acessos com DTACK e STOP.
- [ ] Verificar borda de nível 7, atualização da máscara do SR, RTE, trace simultâneo, IACK, falha durante o reconhecimento, H-INT e V-INT simultâneos.
- [ ] Validar o atraso ao habilitar uma interrupção já pendente e preservar os casos de compatibilidade existentes (ex.: Fatal Rewind).
- [ ] Rever os caminhos generic/legacy de bus error (vetor 2) e address error (vetor 3) não cobertos pelos casos especializados.

**Aceitação:** testes distinguem amostragem e atendimento; resultados comparados com documentação/medição, não apenas com expectativas do próprio núcleo.

### CPU-04 — Matriz de testes reproduzível e CI [P2, confirmado]

O README documenta `tests/m68000_matrix.py`, mas o arquivo estava ausente na revisão pública e consta de `.gitignore`. Se for uma exclusão intencional, substituir por um runner/manifesto redistribuível. Fixar versões dos oráculos e publicar CSV de resultados por grupo/opcode, com primeira divergência por categoria. Não versionar arquivos de teste volumosos nem ROMs comerciais.

- [ ] Integrar [SingleStepTests/680x0 (revisão e0d5ece)](https://github.com/SingleStepTests/680x0/tree/e0d5ece9670205cc84a0101081837deb446f86a3) e [SingleStepTests/m68000 (revisão 64b2531)](https://github.com/SingleStepTests/m68000/tree/64b253116a3de04aaac4346c43680960dc9b67e5).
- [ ] Distinguir registradores, SR, PC/prefetch, RAM, ciclos, trace e boundary/halt no relatório (bitmask já existe no runner).
- [ ] Tratar TAS, STOP e TRAPV como casos específicos, com ressalvas transparentes, não como exclusões silenciosas.
- [ ] Usar amostra rápida em PRs e matriz extensa em execução agendada/manual. Acrescentar testes multi-instrução, interrupções e acessos aos periféricos.

## 4. VDP — avaliação

Arquivos: [`VDP.cpp`](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/VDP/VDP.cpp) (1.428 linhas), [`VDP.h`](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/VDP/VDP.h), [`Board.cpp`](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/Board.cpp), [`BoardState.cpp`](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/BoardState.cpp).

### 4.1. Pontos fortes a preservar

- Raster acionado por clocks mestres e composição dot a dot (`clockDot()`), em H32/H40, com otimização de avanço por lotes em períodos sem transferências.
- Planos A/B/Window, rolagem horizontal por linha/célula/tela, vertical por coluna/tela, prioridade, flip, wrap e interlace 2.
- FIFO de quatro palavras contendo código, endereço, dados e número de slots; slots externos distintos em H32/H40; DMA Bus, Fill e Copy.
- Prioridades de sprite, orçamento de quantidade e pixels, colisão, overflow, opção de sprites ilimitados que procura manter o estado de hardware independente da apresentação.
- Shadow/Highlight com cores especiais `$3E`/`$3F`; metadados de origem para dithering e transparência opcionais.
- Serialização de raster, memórias, sprites, FIFO e DMA, com compatibilidade de versões do save state.

### 4.2. Testes internos

Foram compilados com GCC 14.2 em Linux e executados **6/6** testes internos/de integração: `VDPTests`, `VDPPlaneTests`, `VDPSpriteTests`, `BoardTests`, `BoardDiagnosticRomTests` e `SchedulerTests`. As suítes de planos e placa precisam dos diretórios de fixture passados pelo CTest.

```bash
cmake -S . -B build -DR2MEGA_BUILD_GUI=OFF -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build -R '^(vdp(_plane|_sprite)?_tests|board(_diagnostic_rom)?_tests|scheduler_tests)$' --output-on-failure
```

Também foram executados pequenos programas C++ de sondagem, independentes das expectativas existentes no repositório (resultados abaixo). Não foram executadas ROMs de diagnóstico externas nem comparadas capturas com o console físico.

## 5. Backlog técnico — VDP

### VDP-01 — Read buffer temporizado e arbitragem de leitura [P0, confirmado]

**Onde:** [`tryReadData()` e `readData()` L1303–1337](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/VDP/VDP.cpp#L1303); `writeControl()`, `clockAccessSlot()`, `hasPendingTransfer()`, `Board::tryReadWord()`.

**Observado:** com exibição ativa H32, FIFO vazia no ciclo mestre 511, configurei o comando de leitura de VRAM `$0000`. Uma chamada imediata a `tryReadData()` retornou `true`, valor `$ABCD`, sem avançar um clock. O núcleo só testa se a FIFO está vazia; ainda não modela pré-busca nem espera pelos slots de leitura.

Notas de hardware ([Kabuto](https://plutiedev.com/mirror/kabuto-hardware-notes), [MD VDP Research](https://board.mddc.dev/threads/md-vdp-research-thread.76/)) indicam que o VDP busca dados após receber o comando de leitura, coloca-os num buffer e prepara a leitura seguinte após o consumo. O endereço é incrementado no processo de fetch, com efeitos de corrida em comandos subsequentes.

**Implementação proposta:**

- [ ] Estado de read buffer (valor, validade, endereço/código latched, progresso de slots) distinto da FIFO de escrita.
- [ ] Agendar leitura após o comando, com arbitragem com FIFO, DMA, refresh e timings de H32/H40/blanking.
- [ ] Em `tryReadData()`, retornar `false` até o buffer estar pronto; depois consumir e agendar o próximo fetch. Preservar a via síncrona de diagnóstico se necessário, sem usá-la na execução real.
- [ ] Incorporar transferência de leitura pendente em `hasPendingTransfer()` para o scheduler não saltar eventos.
- [ ] Testar cancelamento/troca de comando, auto-incremento, VRAM/CRAM/VSRAM, acesso durante DMA e save/load durante o fetch.
- [ ] Validar o número e a ordem de slots contra hardware e ROM de diagnóstico; não presumir que todo modo de leitura utiliza a mesma sequência.

**Aceitação:** leitura não responde antes da palavra estar pronta; leituras consecutivas e FIFO cheia têm contenção reproduzível; ROM VDP Port Access Test melhora sem regressões nos jogos e nos testes existentes.

### VDP-02 — Sprite masking X=0 e estado entre linhas [P0, confirmado]

**Onde:** [`prepareSpriteLine()` L408–485](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/VDP/VDP.cpp#L408), condição `if (positionX == 0) break;`.

A condição do R2MEGA mascara incondicionalmente todos os sprites seguintes. Há situações reais em que o primeiro sprite da linha com X=0 não deve provocar masking (a presença de sprite anterior com X não zero e o estado de overflow de pixels podem alterar o resultado).

**Sondagem reproduzida:** dois sprites de 8×8 na linha 0, modo H32, sprite ilimitado desligado. Primeiro sprite com X bruto 0 (fora da tela) e link 1; segundo com X bruto 128 (pixel visível 0), Y=128, tile vermelho opaco, link 0.

- X do primeiro sprite = 0: pixel (0,0) do R2MEGA = `$FF000000` (fundo; segundo sprite perdido).
- Alterar somente X do primeiro sprite para 1: pixel (0,0) = `$FFFC0000` (vermelho).
- Para o caso sem masking prévio, a expectativa de referência é que o sprite posterior permaneça visível mesmo com o primeiro X=0. Verificar os casos de borda com a suíte de Nemesis.

**Implementação proposta:**

- [ ] Emular latch/condições de masking, inclusive o caso proveniente de esgotamento do orçamento de pixels da linha anterior.
- [ ] Distinguir mascarar desenho de interromper parsing/fetch; sprites mascarados ainda podem consumir recursos dependendo do circuito.
- [ ] Separar o cálculo de estado visível ao jogo do hack de sprites ilimitados. Não permitir que a opção altere flags indevidamente.
- [ ] Testar X=0 primeiro, depois de X diferente de zero, múltiplos X=0, limites de link e loops, overflow de sprites/pixels, H32/H40, display enable e colisão.

**Aceitação:** reproduzir casos do [VDP Sprite Masking Test ROM](https://techdocs.exodusemulator.com/Console/SegaMegaDrive/Software.html), com regressão específica para o cenário acima. Preservar os testes de unlimited sprites.

### VDP-03 — SAT cache e pipeline de avaliação/fetch de sprites [P1, ausência confirmada no código; comportamento a validar]

**Onde:** `prepareSpriteLine()`, `writeDataAt()`, caminhos de `clockDma()` e mudanças do registrador 5.

O núcleo lê os quatro words da entrada SAT diretamente da VRAM no início da área ativa. O hardware possui cache interna write-through de Y e Size/Link, atualizada por escritas na região SAT atual. Alterar a base da SAT não recarrega essa cache automaticamente. A avaliação de visibilidade, leitura de X/atributos e fetch dos padrões de sprite são etapas em momentos distintos do raster (Kabuto, seção *Precise details of sprite rendering*).

- [ ] Criar cache SAT persistente, com atualizações por byte/word nos caminhos CPU, DMA Fill, DMA Copy e DMA Bus.
- [ ] Auditar o endereço e máscara de SAT em H32/H40; mudança de base não deve popular a cache a partir da nova VRAM.
- [ ] Pipeline em fases: avaliação a partir de Y/size/link, fetch de atributos/X e leitura de padrões para line buffer; modelar os slots reais progressivamente.
- [ ] Registrar collision/overflow no instante correto, preservando o resultado com a apresentação desligada/fast-forward.
- [ ] Serializar cache, lista intermediária, line buffer e fase do pipeline; versionar estados quando necessário.

**Aceitação:** testes para mudanças de base sem reescrita dos campos cached, escritas na SAT em diferentes instantes, links circulares, limites e read-modify-write dos padrões, comparados com referência real. Não confundir saída dot a dot com precisão do pipeline interno.

### VDP-04 — H/V counter, HBlank/VBlank e pontos de interrupção [P1, diferencial confirmado]

**Onde:** [`readHvCounter()` L255–275](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/VDP/VDP.cpp#L255), `readStatus()`, `clockRaster()`, constantes em `VDP.h`, `advanceRaster()`.

O núcleo usa 3.420 clocks/linha e uma área ativa iniciada no clock 860 nos dois modos. O H counter usa uma distribuição proporcional, com fase H32 `$8C`, porém fase H40 zero.

**Sondagem:** com R1=`$44`, R12=`$01` (H40), avancei até o clock mestre 860 (primeiro pixel produzido pelo núcleo). `readHvCounter()` retornou `$0035`. Medição publicada de hardware real em [MD VDP Research](https://board.mddc.dev/threads/md-vdp-research-thread.76/) indica H próximo a `$0D` no começo da área ativa. A comparação é de posição visual, evitando misturar diferentes convenções de início de linha.

Além disso, a janela HBlank em `readStatus()` é fixa `[280, 860)` para H32/H40, e o comentário reconhece que é inicial; H40 alterna divisores na região do sincronismo. As fases de slots/refresh durante blanking também são explicitamente estimadas.

- [ ] Construir tabelas de master cycle → H counter específicas de H32/H40, com divisores, transições e saltos medidos no sincronismo.
- [ ] Alinhar bordas/área ativa, HBlank, VBlank, incremento do V counter e H/V interrupt com a mesma origem de tempo.
- [ ] Revisar `externalAccessSlot()` no blanking para usar refreshes medidos. Manter as larguras corretas dos modos e as transferências em andamento.
- [ ] Revisar as tabelas de `advanceRaster()` após qualquer mudança de timing, e comparar stepping de um clock com lotes.
- [ ] Testar compatibilidade do raster com os casos corrigidos no CHANGELOG, em especial H32 e jogos de split-screen.

**Aceitação:** conserto do desalinhamento H40, validação de transições de status e counter em pontos medidos, e equivalência do scheduler otimizado com stepping simples. Evitar apenas alterar a fase para satisfazer um único valor.

### VDP-05 — Leituras especiais/indefinidas e integração das portas [P0, confirmado]

**Onde:** [`readData()` L1312](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/VDP/VDP.cpp#L1312), [`Board::readByte()` L315](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/Board.cpp#L315) e `tryReadByte()`.

| Entrada reproduzida | Resultado observado |
|---|---|
| VSRAM read, endereço `$0050` (índice 40, após 40 words físicos) | `logic_error`: Endereço de VSRAM fora da área física |
| VRAM 8-bit read, código `$0C` | `logic_error`: Modo de leitura de dados do VDP ainda não implementado |
| `Board::readByte(0xC00000)` | Exceção de host: R2MEGA machine emulation is not implemented yet |

O hardware não lança uma exceção C++: dependendo do acesso e da revisão do VDP, pode devolver dados do barramento/espelho, combinar bits, ignorar ou bloquear o acesso. É preciso reproduzir o comportamento específico, não devolver zero indiscriminadamente.

- [ ] Implementar 8-bit VRAM read (`$0C`) com valor/lane correto.
- [ ] Determinar comportamento de leituras VSRAM fora da área física e bits não implementados de CRAM/VSRAM/status; modelar open bus/latch conforme a evidência.
- [ ] Roteamento de leituras por byte de data port e espelhos por `Board::tryReadByte`, sem duplo consumo do read buffer nem bypass de DTACK.
- [ ] Para comandos inválidos, emular stall/lockup ou valor real quando documentado, em vez de propagar exceção de host. Investigar DMA inválido e nova DMA durante DMA ativa; evitar mascarar erros internos do emulador.
- [ ] Testar word/byte, espelhos, comando parcial, cancelamento e read-modify-write. Garantir que o host continue responsivo mesmo se o hardware emulado travar.

**Aceitação:** os três casos deixam de produzir exceção C++ originada por um acesso emulado e seus resultados são determinados por testes de hardware; preservar os acessos normais e o comportamento da CPU.

### VDP-06 — Escrita VRAM em dois slots fisicamente distintos [P1, comportamento confirmado; correção exata a validar]

**Onde:** [`clockFifo()` L1290](https://github.com/jpaulobf/R2MEGA/blob/041fbfffee1c51d259e83fa621cf549707c88c5d/src/Core/VDP/VDP.cpp#L1290), `queueDataWrite()`, `writeDataAt()`.

A FIFO reserva corretamente dois slots para VRAM, mas grava os dois bytes somente no segundo. O manual Sega distingue acessos de 8 bits para VRAM e de 16 bits para CRAM/VSRAM. O estado entre slots pode ter importância quando o raster ou outra transferência observa os dados.

**Reprodução:** H32, display ativo, FIFO vazia, autoincremento 2, comando write VRAM `$0000`, `tryWriteData($ABCD)`.

| Momento | VRAM[0] | VRAM[1] |
|---|---:|---:|
| Inicial | 00 | 00 |
| Após primeiro slot (clock 230, estado em 231) | 00 | 00 |
| Após segundo slot (clock 510, estado em 511) | AB | CD |

- [ ] Determinar a ordem física dos bytes (inclusive endereço ímpar, fill/copy e eventuais modos especiais) no hardware.
- [ ] Modelar commits individuais em cada slot, mantendo a entrada FIFO ocupada até o final. Preservar incrementos, flags e DMA remaining.
- [ ] Testar acesso intermediário, escrita concorrente e save state no meio da palavra. Não alterar CRAM/VSRAM para dois slots.

**Aceitação:** estado intermediário e ordem de commits coincidem com medições; as taxas globais de DMA continuam corretas.

### VDP-07 — Latch dos tiles/planos e pipeline real de fetch [P1, a validar]

**Onde:** `fetchTileRow()`, `fetchPlaneRow()`, `planePixel()`, `windowPixel()`, `invalidateTileRows()`, `writeDataAt()` e `writeControl()`.

O renderer produz pixels dot a dot, mas busca a linha do tile quando necessária e invalida caches quando VRAM/VSRAM/registradores mudam. Isso pode permitir uma escrita posterior ao fetch físico modificar pixels que no hardware já estavam latched. O teste interno de alteração em meio à linha verifica o modelo atual, não necessariamente o timing real.

- [ ] Separar fetch e shift/render de tiles, usando grupos de células e slots de name/pattern apropriados.
- [ ] Distinguir alterações de tabelas/patterns, scroll e paleta; aplicar cada latch no momento correto.
- [ ] Validar Window com scroll fino e células parciais, prioridades em pixels transparentes, modos de dimensões não usuais e mudanças mid-line.
- [ ] Registrar os estados intermediários nos save states.

**Aceitação:** ROMs sintéticas modificando name table, pattern, VSRAM, H-scroll e Window em posições de raster conhecidas produzem os pixels previstos em hardware. Manter o renderer dot a dot.

### VDP-08 — CRAM dots, shadow/highlight e saída analógica [P2, a validar]

- [ ] Modelar interferência de escritas CRAM na saída (CRAM dots), considerando slots e bordas; comparar com CRAM Flicker Test.
- [ ] Auditar combinações de prioridade, cores de controle `$3E`/`$3F` e estados de intensidade, inclusive casos em que planos de alta prioridade são transparentes.
- [ ] Se desejado, separar DAC/paleta analógica (curvas de níveis e perfis de revisão do console) da lógica digital e das melhorias modernas.

**Aceitação:** padrões de teste de prioridade e intensidade; screenshots/capturas de hardware em modo fiel. O filtro de dithering/transparência deve permanecer opcional.

### VDP-09 — HV counter latch e interrupção externa [P2, ausência do latch confirmada]

Reg. 0 bit 1 é o controle de latch H/V. Na sondagem, com R0=`$02`, o valor do contador continuou mudando de `$0035` para `$003B` após 100 clocks mestres. Isso confirma que ainda não há estado latched no núcleo, mas não determina sozinho a semântica exata de captura pelo hardware.

- [ ] Modelar o latch e a origem do evento (inclusive entrada externa, quando aplicável), conforme referência do chip, e distinguir o contador interno do valor exposto às portas.
- [ ] Implementar interrupt externo de nível 2 com integração em `Board`, mascaramento, prioridade e IACK adequados, especialmente para periféricos como light guns.

### VDP-10 — PAL/240 linhas e Mode 4 [P2, ampliação de escopo]

Constantes atuais fixam NTSC 262 linhas, 224 visíveis. A ausência de PAL e Mode 4 não é um bug da emulação Mode 5 NTSC que foi auditada.

- [ ] PAL 50 Hz: relógio mestre e número de linhas, V28/V30 (224/240), V counter/status PAL, DMA, interrupções, scheduler/áudio e dimensões de vídeo.
- [ ] Estudar efeitos de troca mid-frame entre modos verticais como item separado.
- [ ] Mode 4/Master System: expansão posterior, com arquitetura e testes próprios; não misturar com correções de Mode 5.

## 6. Reproduções rápidas da VDP (C++)

Este snippet concentra as sondagens executadas; use como base para criar testes com expectativas separadas por referência de hardware. Os `assert`s confirmam **a revisão antiga**, não representam comportamento desejado. Ao corrigir, substituir por asserts de regressão que representem resultados corretos.

```cpp
#include "Core/VDP/VDP.h"
#include <cassert>
#include <cstdint>
#include <stdexcept>
using R2MEGA::Core::VDP;

void reg(VDP& v, unsigned i, unsigned n) {
    v.writeControl(0x8000 | (i << 8) | n);
}
void cmd(VDP& v, unsigned addr, unsigned code) {
    v.writeControl((addr & 0x3fff) | ((code & 3) << 14));
    v.writeControl((addr >> 14) | ((code & 0x3c) << 2));
}
void wr(VDP& v, unsigned addr, unsigned n) {
    cmd(v, addr, 1); v.writeData(n);
}
void tick(VDP& v, unsigned n) { while (n--) v.clock(); }

void reproduceFifoAndReadBuffer() {
    VDP v; reg(v,1,0x44); reg(v,15,2);
    cmd(v,0,1); assert(v.tryWriteData(0xabcd));
    tick(v,231);
    assert(v.vramByte(0)==0 && v.vramByte(1)==0);
    tick(v,280);
    assert(v.vramByte(0)==0xab && v.vramByte(1)==0xcd);
    cmd(v,0,0);
    uint16_t value=0;
    assert(v.tryReadData(value) && value==0xabcd); // atual: imediato
}
void reproduceHv() {
    VDP v; reg(v,1,0x44); reg(v,12,1);
    tick(v,860); assert(v.readHvCounter()==0x0035);
    reg(v,0,2); auto old=v.readHvCounter();
    tick(v,100); assert(old!=v.readHvCounter());
}
uint32_t masking(unsigned firstX) {
    VDP v; v.setSpriteUnlimited(false);
    reg(v,1,0x44); reg(v,2,0x30); reg(v,4,6);
    reg(v,5,0x70); reg(v,13,0x3c);
    cmd(v,2,3); v.writeData(0x000e);
    for (unsigned i=32; i<64; i+=2) wr(v,i,0x1111);
    // SAT em E000; sprite 0 aponta ao sprite 1.
    wr(v,0xe000,128); wr(v,0xe002,1);
    wr(v,0xe004,1); wr(v,0xe006,firstX);
    wr(v,0xe008,128); wr(v,0xe00a,0);
    wr(v,0xe00c,1); wr(v,0xe00e,128);
    tick(v,861); return v.pixels()[0];
}
void reproducePortErrors() {
    VDP v; reg(v,1,4); uint16_t unused;
    for (auto code : {4u,12u}) {
        cmd(v,code==4 ? 0x50 : 0,code);
        bool caught=false;
        try { v.tryReadData(unused); }
        catch (const std::logic_error&) { caught=true; }
        assert(caught);
    }
}
int main() {
    reproduceFifoAndReadBuffer(); reproduceHv(); reproducePortErrors();
    assert(masking(0)==0xff000000);
    assert(masking(1)==0xfffc0000);
}
```

Compile sem a interface gráfica, por exemplo, salvando o snippet como `tests/VDPAuditRepro.cpp` numa cópia de trabalho:

```bash
g++ -std=c++17 -O2 -I src tests/VDPAuditRepro.cpp src/Core/VDP/VDP.cpp -o /tmp/vdp-audit
/tmp/vdp-audit
```

## 7. Plano de ação sugerido ao Codex

1. **Baseline:** registrar revisão atual e resultados internos; executar as duas suítes CPU externas quando disponíveis; reproduzir os casos apontados.
2. **PR CPU-01:** corrigir os faults de branch (sem mexer em MUL/DIV no mesmo PR). Comparar frames, PC, contador, tempos e traces. Adicionar vetores mínimos como regressões.
3. **PR CPU-02:** corrigir ordem de micro-operações de MUL/DIV; proteger as 10.000 correspondências de estado e ciclos.
4. **PR VDP-01/05:** read buffer e acessos especiais. Modelar transferências pendentes no scheduler e save states; testar FIFO, DMA e port accesses.
5. **PR VDP-02:** corrigir masking com testes de casos de borda; distinguir hacks de flags de hardware.
6. **PR VDP-04:** alinhar counters/blanking/IRQ e, progressivamente, os slots. Usar testes por clock e regressões de jogos.
7. **PR VDP-03/06/07:** evoluir SAT cache, pipeline de sprites, granularidade VRAM e pipeline dos tiles em alterações pequenas e verificáveis.
8. **Auditoria contínua:** CI de vetores, ROMs de diagnóstico redistribuíveis, testes de determinismo e save/load mid-instruction/mid-raster; só então ampliar PAL/240 linhas ou Mode 4.

### Regras de implementação

- Não substituir o núcleo MC68000, VDP ou adotar grandes refactors antes de demonstrar os defeitos e corrigi-los incrementalmente.
- Não otimizar para passar exclusivamente os vetores observados. Preservar comportamento arquitetural e verificar documentação/medição.
- Bugs antigos de compatibilidade documentados no CHANGELOG devem ganhar regressões quando a alteração puder afetá-los.
- Em cada PR executar os testes internos, os vetores relevantes, e registrar antes/depois (estado, ciclo e trace, quando aplicável). Distinguir defeito confirmado de hipótese.
- Preservar `clock()` como unidade de progresso temporal, wait states, funcionamento sem vídeo e comportamento determinístico do rewind. Novos estados intermediários devem participar da serialização; incrementar e migrar versão de save state conforme o caso.
- Testar o modo de fidelidade sem hacks; transparência, dithering e unlimited sprites não devem alterar o estado de hardware observado pela ROM.
- Medir performance em cenários equivalentes antes/depois (emulação headless e apresentação). Não inferir performance pela precisão temporal.
- Após correções isoladas, considerar separar logicamente transferências, raster, sprites e enhancements em arquivos próprios, preservando as interfaces públicas.

### Critério de maturidade futura

**MC68000:** matriz de instruções e traces praticamente integral, exceções e sampling IPL verificadas e testes multi-instrução/contensão.  
**VDP:** read buffer, sprites/cache, ports e latches com timing validado, testes de raster/pipeline e ROMs de diagnóstico confrontados com hardware.  
Essas evoluções tornam plausível aproximar os núcleos de uma avaliação qualitativa **9,5/10**, mas essa nota exigirá nova auditoria.

## 8. Referências técnicas

- [MC68000 Family Reference — Motorola](https://bitsavers.trailing-edge.com/components/motorola/68000/M68000_Family_Reference_1988.pdf) — sinais, bus errors e interrupções.
- [SingleStepTests/m68000 — revisão auditada](https://github.com/SingleStepTests/m68000/tree/64b253116a3de04aaac4346c43680960dc9b67e5) — vetores MAME e ressalvas da suíte.
- [SingleStepTests/680x0](https://github.com/SingleStepTests/680x0) — segundo oráculo de instruções.
- [Sega Genesis Software Manual](https://nemesis.hacking-cult.org/MegaDrive/Documentation/GenesisSoftwareManual.pdf) — registradores, interrupções, DMA, partilha de memória, FIFO.
- [Kabuto — Mega Drive / Genesis hardware notes](https://plutiedev.com/mirror/kabuto-hardware-notes) — read buffer, port timing, SAT cache e pipeline de sprites.
- [MD VDP Research thread](https://board.mddc.dev/threads/md-vdp-research-thread.76/) — observações de hardware de portas e medições H/V em H40.
- [SpritesMind — discussões sobre sprite masking](https://gendev.spritesmind.net/forum/viewtopic.php?p=30895) — casos de X=0 e ordem de sprites; confirmar com hardware.
- [Genesis Plus GX — vdp_ctrl.c](https://github.com/ekeeke/Genesis-Plus-GX/blob/master/core/vdp_ctrl.c) — referência de implementação, inclusive slots e temporização. Não tomar outra implementação como autoridade absoluta nem copiar código sem respeitar a licença.
- [Exodus — Development Tools/Software](https://techdocs.exodusemulator.com/Console/SegaMegaDrive/Software.html) — **VDP Port Access Test ROM**, **VDP Sprite Masking Test ROM** e **CRAM Flicker Test**, de Nemesis. Priorizar a obtenção e execução dessas três ROMs de diagnóstico.

---

**Mensagem final:** a precisão já alcançada pelo R2MEGA justifica investir nos núcleos próprios. A maioria das melhorias propostas é uma evolução natural da arquitetura que o João já construiu. O objetivo aqui é refinar as peculiaridades ocultas do hardware, mantendo compatibilidade e desempenho — e se divertir com a engenharia reversa! :)
