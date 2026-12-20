# Perfis do R2MEGA

O menu **Profiles** fica entre **Hacks** e **Debug**. Os dois perfis gravam
uma configuração completa. O perfil de jogo substitui os valores da sessão
quando restaurado. Ao abrir uma ROM sem perfil, a sessão continua como está.

## Arquivos

O diretório de preferências da SDL para R2MEGA contém as pastas `profiles`
e `saves`. No Windows, a localização usual é `%APPDATA%\R2MEGA\R2MEGA`.
O identificador de 16 dígitos hexadecimais vem do conteúdo da ROM carregada,
inclusive quando o arquivo de origem é um ZIP.

| Arquivo | Conteúdo |
| --- | --- |
| `profiles/emulator.ini` | Configuração do emulador |
| `profiles/games/<id>.ini` | Configuração do jogo |
| `profiles/preferences.ini` | Auto-Restore do emulador, Auto-Restore de jogos e auto-load global |
| `profiles/autoload/<id>.ini` | Auto-load da ROM |
| `saves/<id>.slot<N>.state` | Estado da placa em um dos três slots |

## Ordem de aplicação

1. A abertura carrega as preferências independentes de teclado e renderizador.
   O perfil global pode substituí-las na sessão. `SDL_RENDER_DRIVER` tem
   prioridade na escolha inicial do renderizador.
2. Após abrir a ROM com sucesso, a janela consulta o perfil por jogo quando
   o Auto-Restore de jogos está ligado. Uma restauração manual que muda a
   região pede confirmação antes de reiniciar o jogo.
3. Se o auto-load global ou individual estiver ligado, o emulador procura
   o slot mais recente pela data de modificação. Em empate, vence o de menor
   número. O slot carregado passa a ser o selecionado para F5 e F6.
   Assim como no carregamento manual, o estado contém a região da placa.
4. Sem um estado válido no slot mais recente, a ROM continua recém-iniciada.
   Erros de leitura automática são informados no console.

Os perfis e as preferências usam versão 1, campos ordenados e checksum.
Um arquivo inválido é rejeitado antes da aplicação. Salvar novamente
substitui o arquivo por gravação atômica. Excluir o perfil global desliga
o Auto-Restore global e o auto-load global. As preferências por ROM são
independentes. A exclusão preserva os ajustes atuais da sessão.

## Manutenção

- Ao alterar Display, Audio, Input ou Hacks, revisar `Profile`,
  `DisplayPreferences`, `captureProfile` e `applyProfile`.
- Atualizar os limites em `ProfileStore.cpp` e a versão do formato afetado.
  Conferir a ordem das enumerações, dos renderizadores e dos canais de áudio.
- Guardar o modo configurado de cada controle. O modo automático deve
  continuar detectando três ou seis botões de acordo com a ROM.
- Cobrir os novos campos em `tests/ProfileTests.cpp`. Após compilar, executar
  `ctest --test-dir build -R "profile_tests|window_smoke_tests|input_tests" --output-on-failure`.
