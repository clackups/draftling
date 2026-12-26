/*
 * Boards that need no code of their own: every hook of board.h at its
 * default. The pins still come from the board header (app_config.h).
 */
#include "board.h"

extern const board_ops_t board_ops = {};
