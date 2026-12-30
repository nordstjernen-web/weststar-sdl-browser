/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#define SDL_MAIN_HANDLED
#include <SDL.h>

enum { WIDTH = 588, HEIGHT = 318, URL_CAP = 1024 };
enum operation { IDLE, LOAD, FOLLOW, BACK, SCROLL, STOP };
/* Only the worker touches the document. The main loop reads the frame and
 * result after the worker releases it by setting command back to IDLE. */
typedef struct {
    SDL_atomic_t command;
    int x, y, delta;
    char request[URL_CAP];
    char url[URL_CAP];
    char message[128];
    SDL_Surface *frame;
    int scroll, limit, loaded, error, painted;
} Reader;

int page_worker(void *arg);
