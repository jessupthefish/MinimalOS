#ifndef GUI_H
#define GUI_H

#define GUI_MAX_WINDOWS  4
#define GUI_MAX_BUTTONS  4
#define GUI_TITLEBAR_HEIGHT 10

typedef struct window window_t;

struct window {
    int x, y, w, h;
    char title[32];
    int active;

    // Draws this window's own content, called every frame after the
    // titlebar/content background/border are already drawn. Optional
    // (NULL for a window with only buttons and no dynamic content).
    void (*on_draw)(window_t *self);

    // Called with content-area-local coordinates whenever the mouse is
    // pressed or held down over the content area and not over a button -
    // repeatedly while held, so a canvas-style window (GUI Phase E's Paint)
    // can implement click-drag drawing. Optional.
    void (*on_content_event)(window_t *self, int local_x, int local_y);

    int button_count;
    struct {
        int x, y, w, h; // relative to the content area origin (below the titlebar)
        char label[16];
        void (*on_click)(void);
    } buttons[GUI_MAX_BUTTONS];
};

// Resets the window list. Call once before adding windows.
void gui_init(void);

// Adds a window at a fixed position/size (no resizing - see docs/PROGRESS.md
// for why that's out of scope). Windows stack in the order they're added,
// later windows drawn on top; there is no click-to-front reordering (a
// deliberate scope trim for this MVP - see PROGRESS.md). Returns a pointer
// into gui.c's internal fixed-size array, valid for the lifetime of the
// current gui_run() call.
window_t* gui_add_window(int x, int y, int w, int h, const char *title, void (*on_draw)(window_t*));

void gui_add_button(window_t *win, int x, int y, int w, int h, const char *label, void (*on_click)(void));
void gui_set_content_handler(window_t *win, void (*handler)(window_t*, int, int));

// Runs the desktop event loop: reads the mouse every frame, hit-tests
// titlebar drag / button clicks / content events, redraws the whole frame
// from scratch each iteration (no damage tracking, simplest correct
// approach at 320x200), until the Quit button is clicked or Esc is
// pressed. Calls vga_gfx_enter() on entry and vga_gfx_exit()+clear_screen()
// before returning, so callers (kernel/shell.c's "gui" command) just call
// this once and continue normally afterward.
void gui_run(void);

#endif
