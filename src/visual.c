/*
 * ncurses controller display.
 *
 * SPDX-License-Identifier: MIT
 */

#include <string.h>
#include <ncurses.h>

#include "visual.h"

/* ── ncurses visualizer ──────────────────────────────────────────── */

/*
 * Map a signed axis value [-32767..+32767] to a position within [0..size-1].
 */
static int axis_to_pos(int val, int size)
{
    int pos = (val + 32767) * (size - 1) / 65534;
    if (pos < 0) pos = 0;
    if (pos >= size) pos = size - 1;
    return pos;
}

/*
 * Draw a horizontal bar: filled portion based on val [-32767..+32767].
 */
static void draw_bar(int row, int col, int width, int val, const char *label)
{
    int fill = axis_to_pos(val, width);
    mvprintw(row, col, "%s ", label);
    int bar_col = col + (int)strlen(label) + 1;
    for (int i = 0; i < width; i++) {
        if (i == width / 2)
            mvaddch(row, bar_col + i, (i <= fill) ? ACS_BLOCK | A_BOLD : ACS_VLINE);
        else if (i <= fill)
            mvaddch(row, bar_col + i, ACS_BLOCK);
        else
            mvaddch(row, bar_col + i, ACS_BULLET);
    }
}

/*
 * Draw a stick box with a moving crosshair.
 * h,v are axis values [-32767..+32767].
 */
static void draw_stick(int top, int left, int box_w, int box_h,
                       int h_val, int v_val, const char *label)
{
    /* Border */
    for (int r = 0; r < box_h; r++) {
        for (int c = 0; c < box_w; c++) {
            int ch = ' ';
            if (r == 0 && c == 0)           ch = ACS_ULCORNER;
            else if (r == 0 && c == box_w-1) ch = ACS_URCORNER;
            else if (r == box_h-1 && c == 0) ch = ACS_LLCORNER;
            else if (r == box_h-1 && c == box_w-1) ch = ACS_LRCORNER;
            else if (r == 0 || r == box_h-1) ch = ACS_HLINE;
            else if (c == 0 || c == box_w-1) ch = ACS_VLINE;
            else ch = ' ';
            mvaddch(top + r, left + c, ch);
        }
    }

    /* Center crosshair lines (faint) */
    int mid_r = top + box_h / 2;
    int mid_c = left + box_w / 2;
    for (int c = left + 1; c < left + box_w - 1; c++)
        mvaddch(mid_r, c, ACS_HLINE | A_DIM);
    for (int r = top + 1; r < top + box_h - 1; r++)
        mvaddch(r, mid_c, ACS_VLINE | A_DIM);
    mvaddch(mid_r, mid_c, ACS_PLUS | A_DIM);

    /* Cursor position */
    int cx = axis_to_pos(h_val, box_w - 2) + left + 1;
    int cy = axis_to_pos(v_val, box_h - 2) + top + 1;
    mvaddch(cy, cx, ACS_DIAMOND | A_BOLD);

    /* Label below */
    mvprintw(top + box_h, left + (box_w - (int)strlen(label)) / 2, "%s", label);
}

/*
 * Draw a button indicator: highlighted when pressed.
 */
static void draw_button(int row, int col, const char *label, int pressed)
{
    if (pressed) {
        attron(A_REVERSE | A_BOLD);
        mvprintw(row, col, " %s ", label);
        attroff(A_REVERSE | A_BOLD);
    } else {
        attron(A_DIM);
        mvprintw(row, col, " %s ", label);
        attroff(A_DIM);
    }
}

/*
 * Full controller visualization.
 */
static void draw_controller(const rc_state_t *s)
{
    erase();

    int top = 1;
    int left = 2;

    /* Title */
    attron(A_BOLD);
    mvprintw(top, left, "DJI RC RM330");
    attroff(A_BOLD);
    mvprintw(top, left + 14, "(%s)", s->ip);

    top += 2;

    /* Mode switch: C / N / S  (Cinema left, Normal center, Sport right) */
    const char *labels[] = {"C", "N", "S"};
    int mode_values[]    = { 2,   1,   0 };
    mvprintw(top, left + 16, "Mode:");
    for (int i = 0; i < 3; i++) {
        int active = (s->mode == mode_values[i]);
        if (active) attron(A_REVERSE | A_BOLD);
        else attron(A_DIM);
        mvprintw(top, left + 22 + i * 4, " %s ", labels[i]);
        if (active) attroff(A_REVERSE | A_BOLD);
        else attroff(A_DIM);
    }
    top += 2;

    /* Sticks */
    int stick_w = 17;
    int stick_h = 9;
    int gap = 8;

    draw_stick(top, left, stick_w, stick_h, -s->lh, s->lv, "LEFT STICK");
    draw_stick(top, left + stick_w + gap, stick_w, stick_h, -s->rh, s->rv, "RIGHT STICK");

    top += stick_h + 2;

    /* Wheels */
    int bar_w = 16;
    draw_bar(top, left, bar_w, s->lw, "LW");
    draw_bar(top, left + stick_w + gap, bar_w, s->rw, "RW");
    top += 2;

    /* Buttons row */
    int bcol = left;
    draw_button(top, bcol, "RTH", s->b_rth);       bcol += 6;
    draw_button(top, bcol, "REC", s->b_rec);        bcol += 6;
    draw_button(top, bcol, "CAM", s->b_cam_h);      bcol += 6;
    draw_button(top, bcol, "CAM!", s->b_cam_f);     bcol += 7;
    draw_button(top, bcol, "C1", s->b_c1);          bcol += 5;
    draw_button(top, bcol, "C2", s->b_c2);
    top += 2;

    /* Status line */
    attron(A_DIM);
    mvprintw(top, left, "%.0f Hz  |  errors: %lu  |  Ctrl+C to quit", s->hz, s->errors);
    attroff(A_DIM);

    refresh();
}

/* ── Terminal lifecycle ───────────────────────────────────────────── */

void visual_start(void)
{
    initscr();
    noecho();
    curs_set(0);
    nodelay(stdscr, TRUE);
    keypad(stdscr, TRUE);
    clear();
    refresh();
}

void visual_stop(void)
{
    endwin();
}

void visual_draw(const rc_state_t *st)
{
    draw_controller(st);
}

int visual_poll_quit(void)
{
    int key = getch();
    return (key == 'q' || key == 'Q');
}
