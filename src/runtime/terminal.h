#ifndef HELLO_RUNTIME_TERMINAL_H
#define HELLO_RUNTIME_TERMINAL_H

#include "quickjs.h"

/* Módulo hello:terminal, usado pelo app Terminal. */
JSModuleDef *load_terminal_module(JSContext *ctx, const char *name);

#endif
