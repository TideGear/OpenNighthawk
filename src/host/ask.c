/* ask.c - the question before the game starts (ask.h). */
#include "ask.h"
#include "settings.h"

enum { X0 = 80, Y0 = 40, PW = 480, PH = 320, COLUMNS = 56, LINES = 11, ANSWER_Y = Y0 + 228, ANSWER_H = 28 };

void ask_press(ask_state *s, ask_key k)
{
    if (k == ASK_ACCEPT) s->done = 1;
    else s->choice = k == ASK_DOWN;
}

void ask_point(ask_state *s, int x, int y, int click)
{
    if (x < X0 + 8 || x >= X0 + PW - 8) return;
    for (int i = 0; i < 2; i++)
        if (y >= ANSWER_Y + i * ANSWER_H && y < ANSWER_Y + (i + 1) * ANSWER_H) {
            s->choice = i;
            if (click) s->done = 1;
        }
}

void ask_render(const ask_state *s, uint32_t *px)
{
    for (int y = 0; y < ASK_H; y++)
        for (int x = 0; x < ASK_W; x++) {
            const int in = x >= X0 && x < X0 + PW && y >= Y0 && y < Y0 + PH;
            const int edge = in && (x < X0 + 2 || x >= X0 + PW - 2 || y < Y0 + 2 || y >= Y0 + PH - 2);
            px[y * ASK_W + x] = edge ? 0xFFA0A0A0u : in ? 0xFF101820u : 0xFF000000u;
        }
    settings_text_at(px, ASK_W, ASK_H, X0 + 16, Y0 + 14, s->title, 0xFFFFFFFFu);
    settings_wrapped_at(px, ASK_W, ASK_H, X0 + 16, Y0 + 42, s->text, COLUMNS, LINES, 0xFFD0D0D0u);
    for (int i = 0; i < 2; i++) {
        const int on = i == s->choice, y = ANSWER_Y + i * ANSWER_H;
        if (on)
            for (int r = 0; r < ANSWER_H - 4; r++)
                for (int x = X0 + 8; x < X0 + PW - 8; x++) px[(y + r) * ASK_W + x] = 0xFF283848u;
        settings_text_at(px, ASK_W, ASK_H, X0 + 16, y + 4, on ? ">" : " ", 0xFFFFE060u);
        settings_text_at(px, ASK_W, ASK_H, X0 + 32, y + 4, s->answer[i], on ? 0xFFFFE060u : 0xFFD0D0D0u);
    }
    settings_text_at(px, ASK_W, ASK_H, X0 + 16, Y0 + PH - 24, "Arrows and Enter, a click, or a gamepad's D-pad and A", 0xFF909090u);
}
