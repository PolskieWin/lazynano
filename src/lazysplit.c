/**************************************************************************
 *   lazysplit.c  --  Split View (^D, customizable via Config Mode)       *
 *                    Supports horizontal (top/bottom) & vertical (L/R)   *
 *                    panes, pane switching, opening files, & mouse click.*
 *                                                                        *
 *   Copyright (C) 2026 lazynano contributors                             *
 *   Licensed under the GNU General Public License, version 3 or later.   *
 **************************************************************************/

#include "prototypes.h"

#include <ctype.h>
#include <string.h>

/* Active split view state. */
bool lazy_split_active = FALSE;
bool lazy_split_vertical = FALSE;
int lazy_split_focus = 0;  /* 0 = top/left active, 1 = bottom/right active */
openfilestruct *lazy_split_other = NULL;
WINDOW *splitwin = NULL;
WINDOW *splitdiv = NULL;

/* Destroy split subwindows safely if allocated. */
void lazy_split_free_windows(void)
{
	if (splitwin != NULL) {
		delwin(splitwin);
		splitwin = NULL;
	}
	if (splitdiv != NULL) {
		delwin(splitdiv);
		splitdiv = NULL;
	}
}

/* Return whether split view can actually be drawn at current terminal size. */
static bool split_can_fit(void)
{
	return (lazy_split_active && LINES >= 10 && COLS >= 24 &&
			!inhelp && !ISSET(ZERO));
}

/* Return whether vertical (side-by-side) layout should be used right now. */
static bool split_is_vertical_now(void)
{
	return (split_can_fit() && lazy_split_vertical && COLS >= 40);
}

/* Return the column width available to the active edit window (midwin). */
int lazy_active_pane_cols(void)
{
	if (!split_is_vertical_now())
		return COLS;

	int left_cols = (COLS - 1) / 2;
	int right_cols = COLS - 1 - left_cols;

	return (lazy_split_focus == 0) ? left_cols : right_cols;
}

/* Configure midwin, splitwin, and splitdiv inside the edit region.
 * Returns TRUE if split layout was created, FALSE for single-pane fallback. */
bool lazy_split_init_windows(int toprows, int bottomrows)
{
	lazy_split_free_windows();

	if (!split_can_fit())
		return FALSE;

	int total_rows = LINES - toprows - bottomrows;
	if (total_rows < 5)
		return FALSE;

	if (split_is_vertical_now()) {
		int left_cols = (COLS - 1) / 2;
		int right_cols = COLS - 1 - left_cols;

		editwinrows = total_rows;
		if (lazy_split_focus == 0) {
			midwin = newwin(total_rows, left_cols, toprows, 0);
			splitdiv = newwin(total_rows, 1, toprows, left_cols);
			splitwin = newwin(total_rows, right_cols, toprows, left_cols + 1);
		} else {
			splitwin = newwin(total_rows, left_cols, toprows, 0);
			splitdiv = newwin(total_rows, 1, toprows, left_cols);
			midwin = newwin(total_rows, right_cols, toprows, left_cols + 1);
		}
	} else {
		int top_h = (total_rows - 1) / 2;
		int bot_h = total_rows - 1 - top_h;
		int div_y = toprows + top_h;

		if (top_h < 2 || bot_h < 2)
			return FALSE;

		if (lazy_split_focus == 0) {
			editwinrows = top_h;
			midwin = newwin(top_h, COLS, toprows, 0);
			splitdiv = newwin(1, COLS, div_y, 0);
			splitwin = newwin(bot_h, COLS, div_y + 1, 0);
		} else {
			editwinrows = bot_h;
			splitwin = newwin(top_h, COLS, toprows, 0);
			splitdiv = newwin(1, COLS, div_y, 0);
			midwin = newwin(bot_h, COLS, div_y + 1, 0);
		}
	}

	if (splitwin != NULL)
		wbkgd(splitwin, ' ' | interface_color_pair[EDITOR_CANVAS]);
	if (splitdiv != NULL)
		wbkgd(splitdiv, ' ' | interface_color_pair[TITLE_BAR]);

	return TRUE;
}

/* Format a short display name for a buffer in the split divider/header. */
static const char *split_buf_label(const openfilestruct *buf)
{
	if (buf == NULL || buf->filename == NULL || buf->filename[0] == '\0')
		return _("New Buffer");
	return tail(buf->filename);
}

/* Return the active key label bound to Split View (e.g. "^D" or custom key). */
static const char *split_key_hint(void)
{
	const keystruct *sc = first_sc_for(MMAIN, do_lazy_split);
	return (sc != NULL && sc->keystr != NULL && sc->keystr[0] != '\0') ? sc->keystr : "^D";
}

/* Render the inactive split pane and divider bar.
 * Called inside edit_refresh() BEFORE midwin cursor placement & wnoutrefresh. */
void lazy_split_draw_inactive(void)
{
	if (!split_can_fit() || splitwin == NULL || splitdiv == NULL || lazy_split_other == NULL)
		return;
	if (currmenu & (MBROWSER | MGOTODIR | MWHEREISFILE))
		return;

	openfilestruct *other = lazy_split_other;
	int wrows = 0, wcols = 0;
	int start_row = 0;

	getmaxyx(splitwin, wrows, wcols);
	if (wrows <= 0 || wcols <= 0)
		return;

	const char *other_name = split_buf_label(other);
	const char *mod_tag = other->modified ? " [+]" : "";
	bool vertical = split_is_vertical_now();

	/* Draw divider bar (and vertical pane header). */
	if (vertical) {
		int drows = 0, dcols = 0;
		getmaxyx(splitdiv, drows, dcols);
		(void)dcols;
		wattron(splitdiv, interface_color_pair[TITLE_BAR]);
		for (int r = 0; r < drows; r++) {
#ifdef ENABLE_UTF8
			if (using_utf8)
				mvwaddstr(splitdiv, r, 0, "\xE2\x94\x82");
			else
#endif
				mvwaddch(splitdiv, r, 0, '|');
		}
		wattroff(splitdiv, interface_color_pair[TITLE_BAR]);

		/* Draw 1-row header at top of inactive vertical pane. */
		char hdr[256];
		snprintf(hdr, sizeof(hdr), " [%s] %s%s",
				(lazy_split_focus == 0) ? "Right" : "Left",
				other_name, mod_tag);
		wattron(splitwin, interface_color_pair[TITLE_BAR]);
		mvwhline(splitwin, 0, 0, ' ', wcols);
		mvwaddnstr(splitwin, 0, 0, hdr, wcols);
		wattroff(splitwin, interface_color_pair[TITLE_BAR]);
		start_row = 1;
	} else {
		char bar[256];
		const char *active_side = (lazy_split_focus == 0) ? "Top*" : "Bot*";
		const char *other_side = (lazy_split_focus == 0) ? "Bot" : "Top";

		if (COLS >= 56)
			snprintf(bar, sizeof(bar), " [Split %s] %s: %s%s  (%s: menu)",
					active_side, other_side, other_name, mod_tag, split_key_hint());
		else
			snprintf(bar, sizeof(bar), " [%s] %s: %s%s",
					active_side, other_side, other_name, mod_tag);

		wattron(splitdiv, interface_color_pair[TITLE_BAR]);
		mvwhline(splitdiv, 0, 0, ' ', COLS);
		mvwaddnstr(splitdiv, 0, 0, bar, COLS);
		wattroff(splitdiv, interface_color_pair[TITLE_BAR]);
	}

	/* Render visible lines of the inactive buffer into splitwin. */
	int in_margin = 0;
#ifdef ENABLE_LINENUMBERS
	if (ISSET(LINE_NUMBERS) && other->filebot != NULL) {
		int needed = digits(other->filebot->lineno) + 1;
		if (needed <= wcols - 4)
			in_margin = needed;
	}
#endif
	int textcols = wcols - in_margin;
	if (textcols < 1)
		textcols = 1;

	linestruct *line = other->edittop ? other->edittop : other->filetop;

	for (int r = start_row; r < wrows; r++) {
		wmove(splitwin, r, 0);
		wclrtoeol(splitwin);
		if (line == NULL)
			continue;

#ifdef ENABLE_LINENUMBERS
		if (in_margin > 0) {
			wattron(splitwin, interface_color_pair[LINE_NUMBER]);
			mvwprintw(splitwin, r, 0, "%*zd", in_margin - 1, line->lineno);
			wattroff(splitwin, interface_color_pair[LINE_NUMBER]);
			waddch(splitwin, ' ');
		}
#endif
		char *converted = display_string(line->data, 0, (size_t)textcols, FALSE, FALSE);
		mvwaddnstr(splitwin, r, in_margin, converted, actual_x(converted, (size_t)textcols));
		free(converted);

		line = line->next;
	}

	wnoutrefresh(splitdiv);
	wnoutrefresh(splitwin);
}

/* Swap keyboard focus between the active and inactive split panes. */
void lazy_split_switch_pane(void)
{
	if (!lazy_split_active || lazy_split_other == NULL)
		return;

	if (openfile != lazy_split_other) {
		openfilestruct *prev = openfile;
		openfile = lazy_split_other;
		lazy_split_other = prev;
	}
	lazy_split_focus = !lazy_split_focus;

	window_init();
#ifdef ENABLE_LINENUMBERS
	confirm_margin();
#endif
#ifndef NANO_TINY
	ensure_firstcolumn_is_aligned();
#endif
	prepare_for_display();
	draw_all_subwindows();
	refresh_needed = TRUE;
}

/* Cleanly close split view and restore full-screen single-pane editing. */
void lazy_split_close(void)
{
	if (!lazy_split_active)
		return;

	lazy_split_active = FALSE;
	lazy_split_other = NULL;
	lazy_split_focus = 0;

	lazy_split_free_windows();
	window_init();
#ifdef ENABLE_LINENUMBERS
	confirm_margin();
#endif
#ifndef NANO_TINY
	ensure_firstcolumn_is_aligned();
#endif
	draw_all_subwindows();
	refresh_needed = TRUE;
}

/* Repair or close split state after a buffer has been closed so no pointer dangles. */
void lazy_split_after_close(const openfilestruct *closed_buf)
{
	if (!lazy_split_active)
		return;

	if (openfile == NULL || openfile == openfile->next) {
		lazy_split_close();
		return;
	}

	if (lazy_split_other == closed_buf || lazy_split_other == NULL ||
			lazy_split_other == openfile)
		lazy_split_other = openfile->next;

	window_init();
#ifdef ENABLE_LINENUMBERS
	confirm_margin();
#endif
	draw_all_subwindows();
	refresh_needed = TRUE;
}

/* If a mouse click landed in the inactive split pane, switch focus to it. */
bool lazy_split_handle_mouse_click(int screen_y, int screen_x)
{
	if (!split_can_fit() || splitwin == NULL)
		return FALSE;

	if (wenclose(splitwin, screen_y, screen_x)) {
		lazy_split_switch_pane();
		return TRUE;
	}
	return FALSE;
}

/* Interactive Split View command (default ^D, customizable in Config Mode). */
void do_lazy_split(void)
{
	if (inhelp || ISSET(ZERO)) {
		statusline(AHEM, _("Split view unavailable in current mode"));
		return;
	}

	/* First press: enable split view immediately. */
	if (!lazy_split_active) {
		if (LINES < 10 || COLS < 24) {
			statusline(AHEM, _("Terminal too small for split view"));
			return;
		}

		lazy_split_vertical = (COLS >= 90);

		if (openfile->next != openfile) {
			lazy_split_other = openfile->next;
			lazy_split_focus = 0;
		} else {
			openfilestruct *orig = openfile;
			open_buffer("", TRUE);
			lazy_split_other = orig;
			lazy_split_focus = 1;
		}

		lazy_split_active = TRUE;
		window_init();
#ifdef ENABLE_LINENUMBERS
		confirm_margin();
#endif
#ifndef NANO_TINY
		ensure_firstcolumn_is_aligned();
#endif
		prepare_for_display();
		draw_all_subwindows();
		refresh_needed = TRUE;
		statusline(REMARK, _("Split ON (%s: Switch/Open/Flip/Close)"), split_key_hint());
		set_blankdelay_to_one();
		return;
	}

	/* Already split: crisp 1-key action menu on statusbar. */
	const keystruct *split_sc = first_sc_for(MMAIN, do_lazy_split);
	bool split_is_meta = (split_sc != NULL && split_sc->keystr != NULL &&
			strncmp(split_sc->keystr, "M-", 2) == 0);
	int split_code = (split_sc != NULL) ? split_sc->keycode : 0x04;

	while (TRUE) {
		if (COLS >= 66)
			statusline(HUSH, _("Split: [Space/s] Switch  [o] Open  [n] New  [v] H/V  [c] Close  [Esc]"));
		else
			statusline(HUSH, _("Split:[Spc]Sw [o]Opn [n]New [v]HV [c]Cls"));
		wrefresh(footwin);

		int ch = get_input(footwin);

		if (ch == KEY_RESIZE || ch == THE_WINDOW_RESIZED)
			continue;

		if (ch == ESC_CODE) {
			int next = waiting_keycodes() ? get_input(NULL) : ERR;
			if (next == ERR) {
				wtimeout(footwin, 25);
				next = wgetch(footwin);
				wtimeout(footwin, -1);
			}
			if (next != ERR && split_is_meta && toupper(next) == toupper(split_code)) {
				lazy_split_switch_pane();
				statusline(REMARK, _("Switched split pane"));
				set_blankdelay_to_one();
				return;
			}
			wipe_statusbar();
			return;
		}

		if (ch == 'q' || ch == 'Q' || ch == 0x03 /* ^C */) {
			wipe_statusbar();
			return;
		}

		if (ch == ' ' || ch == '\t' || ch == 's' || ch == 'S' ||
				ch == 0x04 /* ^D */ || (!split_is_meta && ch == split_code)) {
			lazy_split_switch_pane();
			statusline(REMARK, _("Switched split pane"));
			set_blankdelay_to_one();
			return;
		}

		if (ch == 'v' || ch == 'V') {
			if (!lazy_split_vertical && COLS < 40) {
				statusline(AHEM, _("Need >= 40 columns for vertical split"));
				set_blankdelay_to_one();
				return;
			}
			lazy_split_vertical = !lazy_split_vertical;
			window_init();
#ifdef ENABLE_LINENUMBERS
			confirm_margin();
#endif
#ifndef NANO_TINY
			ensure_firstcolumn_is_aligned();
#endif
			draw_all_subwindows();
			refresh_needed = TRUE;
			statusline(REMARK, lazy_split_vertical ?
					_("Split layout: Vertical (Left/Right)") :
					_("Split layout: Horizontal (Top/Bottom)"));
			set_blankdelay_to_one();
			return;
		}

		if (ch == 'c' || ch == 'C') {
			lazy_split_close();
			statusline(REMARK, _("Split view closed"));
			set_blankdelay_to_one();
			return;
		}

		if (ch == 'n' || ch == 'N') {
			open_buffer("", TRUE);
			window_init();
#ifdef ENABLE_LINENUMBERS
			confirm_margin();
#endif
			prepare_for_display();
			draw_all_subwindows();
			refresh_needed = TRUE;
			statusline(REMARK, _("New buffer opened in active split pane"));
			set_blankdelay_to_one();
			return;
		}

		if (ch == 'o' || ch == 'O') {
			if (in_restricted_mode())
				return;
			int resp = do_prompt(MINSERTFILE, "", NULL, edit_refresh,
					_("Open file in split: "));
			bottombars(MMAIN);
			if (resp == 0 && answer[0] != '\0') {
				if (open_buffer(answer, TRUE)) {
					window_init();
#ifdef ENABLE_LINENUMBERS
					confirm_margin();
#endif
					prepare_for_display();
					draw_all_subwindows();
					refresh_needed = TRUE;
					statusline(REMARK, _("Opened %s in split pane"), tail(answer));
					set_blankdelay_to_one();
				}
			} else {
				statusbar(_("Cancelled"));
			}
			return;
		}

		/* Unknown key cancels menu cleanly. */
		wipe_statusbar();
		return;
	}
}
