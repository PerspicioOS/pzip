// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QStringList>

// O que a linha de comando pediu
struct Request {
    enum Kind { Open, Compress, ExtractHere, ExtractTo };
    Kind kind = Open;
    bool gui = true;
    QStringList files;      // caminhos absolutos
    QString target;         // arquivo de saída ou pasta de destino
};

// Trata --help, --version, erros de uso e as operações no terminal. Devolve -1 quando é para abrir a
// janela (e preenche request); senão, o código de saída: 0 certo, 1 concluído com avisos, 2 uso
// errado, 3 falha.
int runCommandLine(int argc, char *argv[], Request *request);
