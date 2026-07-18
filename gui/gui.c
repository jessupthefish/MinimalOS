#include <stdint.h>
#include <stddef.h>
#include "gui.h"
#include "text.h"
#include "../drivers/vga_gfx.h"
#include "../drivers/vga_text.h"
#include "../drivers/mouse.h"
#include "../drivers/keyboard.h"
#include "../kernel/timer.h"
#include "../lib/string.h"

#define GUI_FRAME_TICKS 2 // ~50fps at the existing 100Hz timer, not a hot spin

static window_t windows[GUI_MAX_WINDOWS];
static int window_count = 0;

static const struct { int x, y, w, h; } quit_btn = {278, 2, 40, 10};

static int hit(int px, int py, int x, int y, int w, int h) {
    return px >= x && px < x + w && py >= y && py < y + h;
}

// A small hardcoded arrow bitmap for the cursor sprite - simplest approach
// consistent with this codebase redrawing the whole frame each iteration
// rather than saving/restoring pixels under the cursor.
static const unsigned char cursor_arrow[10][7] = {
    {1,0,0,0,0,0,0},
    {1,1,0,0,0,0,0},
    {1,1,1,0,0,0,0},
    {1,1,1,1,0,0,0},
    {1,1,1,1,1,0,0},
    {1,1,1,1,1,1,0},
    {1,1,1,1,1,1,1},
    {1,1,1,0,0,0,0},
    {1,0,1,1,0,0,0},
    {0,0,0,1,1,0,0},
};

static void draw_cursor(int x, int y) {
    for (int row = 0; row < 10; row++) {
        for (int col = 0; col < 7; col++) {
            if (cursor_arrow[row][col]) {
                vga_gfx_putpixel(x + col, y + row, 15);
            }
        }
    }
}

void gui_init(void) {
    window_count = 0;
    for (int i = 0; i < GUI_MAX_WINDOWS; i++) {
        windows[i].active = 0;
        windows[i].button_count = 0;
        windows[i].on_draw = NULL;
        windows[i].on_content_event = NULL;
    }
}

window_t* gui_add_window(int x, int y, int w, int h, const char *title, void (*on_draw)(window_t*)) {
    if (window_count >= GUI_MAX_WINDOWS) return NULL;
    window_t *win = &windows[window_count++];
    win->x = x; win->y = y; win->w = w; win->h = h;
    strncpy(win->title, title, sizeof(win->title) - 1);
    win->title[sizeof(win->title) - 1] = '\0';
    win->active = 1;
    win->on_draw = on_draw;
    win->on_content_event = NULL;
    win->button_count = 0;
    return win;
}

void gui_add_button(window_t *win, int x, int y, int w, int h, const char *label, void (*on_click)(void)) {
    if (win->button_count >= GUI_MAX_BUTTONS) return;
    int i = win->button_count++;
    win->buttons[i].x = x; win->buttons[i].y = y; win->buttons[i].w = w; win->buttons[i].h = h;
    strncpy(win->buttons[i].label, label, sizeof(win->buttons[i].label) - 1);
    win->buttons[i].label[sizeof(win->buttons[i].label) - 1] = '\0';
    win->buttons[i].on_click = on_click;
}

void gui_set_content_handler(window_t *win, void (*handler)(window_t*, int, int)) {
    win->on_content_event = handler;
}

static void draw_frame(int mouse_x, int mouse_y) {
    vga_gfx_clear(1); // desktop background (blue)

    for (int i = 0; i < window_count; i++) {
        window_t *w = &windows[i];
        if (!w->active) continue;

        vga_gfx_fill_rect(w->x, w->y, w->w, GUI_TITLEBAR_HEIGHT, 9); // titlebar (light blue)
        gui_draw_string(w->x + 2, w->y + 1, w->title, 15, -1);
        vga_gfx_fill_rect(w->x, w->y + GUI_TITLEBAR_HEIGHT, w->w, w->h - GUI_TITLEBAR_HEIGHT, 7); // content bg (light gray)
        vga_gfx_draw_rect(w->x, w->y, w->w, w->h, 15);

        if (w->on_draw) {
            w->on_draw(w);
        }

        for (int b = 0; b < w->button_count; b++) {
            int bx = w->x + w->buttons[b].x;
            int by = w->y + GUI_TITLEBAR_HEIGHT + w->buttons[b].y;
            vga_gfx_fill_rect(bx, by, w->buttons[b].w, w->buttons[b].h, 8);
            vga_gfx_draw_rect(bx, by, w->buttons[b].w, w->buttons[b].h, 15);
            gui_draw_string(bx + 2, by + 2, w->buttons[b].label, 15, -1);
        }
    }

    vga_gfx_fill_rect(quit_btn.x, quit_btn.y, quit_btn.w, quit_btn.h, 4); // red
    vga_gfx_draw_rect(quit_btn.x, quit_btn.y, quit_btn.w, quit_btn.h, 15);
    gui_draw_string(quit_btn.x + 2, quit_btn.y + 2, "Quit", 15, -1);

    draw_cursor(mouse_x, mouse_y);
}

void gui_run(void) {
    vga_gfx_enter();

    mouse_state_t m;
    mouse_get_state(&m);
    int prev_buttons = m.buttons;

    int dragging_idx = -1;
    int drag_off_x = 0, drag_off_y = 0;
    int painting_idx = -1;

    uint32_t last_frame = timer_get_ticks();
    int running = 1;

    while (running) {
        while (timer_get_ticks() - last_frame < GUI_FRAME_TICKS) {
            asm volatile("hlt");
        }
        last_frame = timer_get_ticks();

        if (keyboard_has_char()) {
            char c = get_char();
            if (c == 27) { // Esc
                running = 0;
            }
        }

        mouse_get_state(&m);
        int just_pressed = (prev_buttons == 0) && (m.buttons & 1);
        int still_down = (m.buttons & 1) != 0;

        if (just_pressed) {
            if (hit(m.x, m.y, quit_btn.x, quit_btn.y, quit_btn.w, quit_btn.h)) {
                running = 0;
            } else {
                for (int i = window_count - 1; i >= 0 && running; i--) {
                    window_t *w = &windows[i];
                    if (!w->active) continue;
                    if (!hit(m.x, m.y, w->x, w->y, w->w, w->h)) continue;

                    if (hit(m.x, m.y, w->x, w->y, w->w, GUI_TITLEBAR_HEIGHT)) {
                        dragging_idx = i;
                        drag_off_x = m.x - w->x;
                        drag_off_y = m.y - w->y;
                    } else {
                        int local_x = m.x - w->x;
                        int local_y = m.y - w->y - GUI_TITLEBAR_HEIGHT;
                        int hit_button = 0;
                        for (int b = 0; b < w->button_count; b++) {
                            if (hit(local_x, local_y, w->buttons[b].x, w->buttons[b].y,
                                    w->buttons[b].w, w->buttons[b].h)) {
                                if (w->buttons[b].on_click) w->buttons[b].on_click();
                                hit_button = 1;
                                break;
                            }
                        }
                        if (!hit_button && w->on_content_event) {
                            painting_idx = i;
                            w->on_content_event(w, local_x, local_y);
                        }
                    }
                    break; // topmost window under the cursor consumes the click
                }
            }
        } else if (still_down) {
            if (dragging_idx >= 0) {
                window_t *w = &windows[dragging_idx];
                int nx = m.x - drag_off_x;
                int ny = m.y - drag_off_y;
                if (nx < 0) nx = 0;
                if (ny < 0) ny = 0;
                if (nx + w->w > VGA_GFX_WIDTH) nx = VGA_GFX_WIDTH - w->w;
                if (ny + w->h > VGA_GFX_HEIGHT) ny = VGA_GFX_HEIGHT - w->h;
                w->x = nx;
                w->y = ny;
            } else if (painting_idx >= 0) {
                window_t *w = &windows[painting_idx];
                if (w->on_content_event) {
                    w->on_content_event(w, m.x - w->x, m.y - w->y - GUI_TITLEBAR_HEIGHT);
                }
            }
        }

        if (!still_down) {
            dragging_idx = -1;
            painting_idx = -1;
        }
        prev_buttons = m.buttons;

        draw_frame(m.x, m.y);
    }

    vga_gfx_exit();
    clear_screen();
}
