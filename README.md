# PZip — Perspicio Zip

Gerenciador de arquivos compactados do **Perspicio OS** (versão 0.1.0).
C++17, Qt 6, QML e Perspicio UI. Licença MIT.

![Tema claro](docs/images/claro.png)

- Cria, abre, altera e extrai **ZIP, 7Z e TAR** (puro ou com GZ, XZ e BZ2); cria e extrai GZ, XZ e
  BZ2 de um arquivo só; extrai **RAR**.
- Senha em ZIP e 7Z (AES-256; no 7Z os nomes também ficam protegidos).
- Extração completa ou dos itens escolhidos, arrastar e soltar para dentro e para fora.
- Sem telemetria e sem internet.

## Instalar no Perspicio OS (Debian 13)

```sh
./build-deb.sh
sudo apt install ../pzip_0.1.0_amd64.deb
```

Só compilar e testar: `./build.sh`. O Ark não é removido nem alterado.
RAR com senha precisa do pacote `7zip-rar`, da seção non-free do Debian.

## Linha de comando

```sh
pzip arquivo.zip                          # abre na janela
pzip --compress saida.7z pasta foto.jpg   # o formato vem da extensão
pzip --extract-here arquivo.zip           # vários itens no topo ganham uma pasta própria
pzip --extract-to destino arquivo.zip
```

Para menus de contexto (futura integração com o Fine), acrescente `--gui`: a operação roda numa janela,
com progresso e perguntas, e a janela fecha sozinha quando a extração termina bem. Vários arquivos podem ir
de uma vez. Demais opções: `pzip --help`.

## Segurança

Nada é gravado fora da pasta escolhida: caminhos com `..` e links para fora são recusados, e links que já
existem no destino não são atravessados. Dispositivos e bits setuid não são recriados. A extração para se o
conteúdo passar de 1 GiB **e** de 200 vezes o tamanho do arquivo (dá para autorizar), ou se restarem menos de
200 MB no disco. Arquivos extraídos nunca são abertos nem executados. As senhas não são guardadas nem
aparecem na lista de processos.

## Estrutura

`src/core` motor, sem interface · `src/app` ligação com a janela · `src/cli.cpp` terminal · `qml` interface ·
`tests` testes (ctest)

Usa libarchive (BSD), zlib e o programa 7-Zip (LGPL), todos do sistema.
Testes, medições e limitações: [docs/RELATORIO.md](docs/RELATORIO.md).
