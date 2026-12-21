# PZip 0.1.0 — relatório resumido

21/12/2026. Só entram aqui resultados de fato obtidos.

**Ambiente:** máquina virtual com 2 núcleos, sem placa de vídeo, Ubuntu 24.04, Qt 6.8.2, libarchive 3.7.7,
7-Zip 23.01, sessão X11 virtual e Perspicio UI 0.1.0 sem mudanças. Não é o Debian 13 com Plasma e Wayland.

## Testes automáticos: 228 verificações, nenhuma falha

- **Formatos:** ida e volta em ZIP, 7Z, TAR, TAR.GZ, TAR.XZ, TAR.BZ2, GZ, XZ e BZ2, comparando conteúdo, datas
  e permissões (acentos, emoji, arquivo oculto, vazio, link, pasta vazia). Extração seletiva, adicionar,
  substituir e remover; níveis de compactação; senha certa, errada e ausente.
- **Segurança:** `..`, caminho absoluto, links e hardlinks para fora, cadeia de links, link já existente no
  destino, dispositivo, setuid e bombas de 2 GiB em ZIP, GZ e 7Z.
- **Integridade:** arquivos alterados e cortados são percebidos em ZIP, 7Z, TAR.GZ e TAR.XZ.
- **Conflitos e cancelamento:** substituir, ignorar, manter os dois; cancelar não deixa restos nem altera o original.
- **Terminal:** compactar, extrair, conflitos, senha e códigos de saída.

À parte, amostras reais de RAR 2, 3 e 5 (com e sem senha, sólidas e em volumes) do projeto rarfile. A única
que não abriu com o `7zip-rar` instalado foi uma RAR3 sólida que derruba o próprio 7-Zip 23.01.

Conferidos por captura de tela: temas claro e escuro, menus, todas as janelinhas, senha, conflito, progresso,
cancelamento, arrastar para dentro e para fora, e `--gui`.

## Medições

| | Resultado |
|---|---|
| Instalado / pacote | 0,9 MB / 0,3 MB (sem contar as dependências) |
| Até o primeiro quadro | 80 a 97 ms |
| Memória da janela (PSS) | 62 MB; 88 MB com 50 mil arquivos abertos |

Com o renderizador por software do Qt. Com placa de vídeo a memória muda; para medir: `PZIP_BENCH=1 pzip`.

Texto de 226 MB, nível normal, 2 núcleos (memória = pico, incluindo o 7-Zip):

| Formato | Criar | Extrair | Tamanho |
|---|---|---|---|
| ZIP | 6,4 s, 28 MB | 1,3 s, 28 MB | 132 MB |
| TAR.GZ | 5,9 s, 28 MB | 2,4 s, 29 MB | 132 MB |
| TAR.BZ2 | 14 s, 32 MB | 20,8 s, 30 MB | 92 MB |
| TAR.XZ | 102 s, 295 MB | 4,2 s, 36 MB | 79 MB |
| 7Z | 194 s, 409 MB | 3,1 s, 111 MB | 78 MB |

50 mil arquivos pequenos em ZIP: criar 2,8 s, extrair 1,0 s.

## Não testado

- Debian 13, Plasma, Wayland, desfoque do KWin, placa de vídeo e diálogos de arquivo do KDE.
- 7-Zip mais novo que o 23.01, como o do Debian 13. O `./build-deb.sh` roda os testes com o que estiver instalado.
- Instalação do .deb e `dpkg-buildpackage`.

## Limitações

- RAR com senha ou RAR3 sólido precisa do `7zip-rar` (non-free). O PZip não cria RAR.
- Alterar um TAR compactado refaz o arquivo inteiro. No ZIP com senha acentuada, adicionar também.
- TAR.XZ e TAR.BZ2 são lidos duas vezes ao extrair: uma para listar, outra para extrair.
- Cancelar um XZ pode levar alguns segundos, até o bloco em andamento terminar.
- No TAR.GZ a soma de verificação é única: se falhar, o PZip avisa, mas não sabe qual arquivo foi afetado.
- Nomes com quebra de linha não têm suporte em 7Z.
- Para arrastar para fora, os itens são extraídos antes numa pasta temporária do usuário. Os muito grandes
  exigem segurar o botão até a preparação terminar.
- Os textos estão só em português.

## Para aprovação visual

Ícone; botões de ação na barra de título (`ActionButton`, a pílula da biblioteca com 34 px); lista compacta
com cabeçalho de colunas. O resto usa a Perspicio UI ou cópias idênticas do Fine e da PCalc.
