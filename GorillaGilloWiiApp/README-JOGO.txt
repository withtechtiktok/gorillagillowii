GORILLA GILLO PARA WII (homebrew)
=================================

O QUE E
Versao lite do jogo para o Wii, feita em C com a libogc. Roda pelo Homebrew
Channel (ou no emulador Dolphin). Nao precisa de internet.

O QUE TEM
- Ilha 3D com arvores, a instalacao, a montanha e 30 bananas (cada uma da 2 gillo$)
- Gorila sem pernas, fofo, com 6 cores (muda no COMPUTADOR)
- Caverna: abre com 10 bananas. Dentro tem ferro, ouro e diamante
- Ouro precisa de nivel 10 e diamante de nivel 20 (igual ao jogo original)
- Bolsa de 10 minerios. Venda na RECICLADORA e ganhe volts
- Na OFICINA, compre niveis com volts (cada nivel custa 50 + 25 por nivel)
- Progresso salvo no cartao SD (sd:/apps/gorilagillo/save.bin), a cada 30 s e ao sair

O QUE NAO TEM (so existe no jogo de celular/PC)
Online, nickname, chat, modo monstro, sandbox, loja de cosmeticos, picaretas,
bolsas, login, painel admin e itens de Natal/Ano Novo.

CONTROLES
Com Nunchuk (recomendado)
  Stick ............ andar
  A ................ pular
  B ................ usar / minerar (segure pra minerar)
  Setas esq/dir .... girar a camera
  C ou Z ........... camera volta pra tras do gorila
  HOME ............. salvar e sair
Sem Nunchuk (Wiimote sozinho)
  Setas ............ andar
  2 ................ pular
  1 ................ usar / minerar
  + e - ............ girar a camera
  HOME ............. salvar e sair

COMO COMPILAR (precisa do devkitPro)
1. Instale o devkitPro: https://devkitpro.org/wiki/Getting_Started
2. Instale o pacote do Wii:   sudo dkp-pacman -S wii-dev      (no Windows: pacman -S wii-dev)
3. Dentro desta pasta rode:   make
   Se der problema com o Makefile, rode:   ./build.sh
4. Vai aparecer o arquivo boot.dol

COMO INSTALAR NO WII
Copie boot.dol e meta.xml para o cartao SD, na pasta:
   sd:/apps/gorilagillo/
Abra o Homebrew Channel e escolha "Gorilla Gillo".

NO DOLPHIN (PC)
Abra o boot.dol direto no Dolphin (Arquivo > Abrir).
Com o Wiimote emulado, ligue o Nunchuk nas configuracoes de controle.

AVISOS
- Esta versao foi escrita sem acesso ao devkitPro e nunca rodou num Wii nem no
  Dolphin. Eu testei a logica do jogo e o desenho no PC com bibliotecas de teste
  que imitam a libogc, mas o primeiro build de verdade e o seu. Se o compilador
  reclamar de alguma funcao, mande a mensagem de erro completa.
- Em TV 16:9 a imagem pode ficar esticada (o jogo desenha em 4:3).
- Nao tem som.
