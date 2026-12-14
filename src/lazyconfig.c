/**************************************************************************
 *   lazyconfig.c  --  Interactive Config Mode, shortcut profiles,        *
 *                     coding themes, custom .theme loader, and           *
 *                     boot-persistent lazynanorc manager.                *
 *                                                                        *
 *   Copyright (C) 2026 lazynano contributors                             *
 *   Licensed under the GNU General Public License, version 3 or later.   *
 **************************************************************************/

#include "prototypes.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

/* Active profile and theme state. */
int lazy_current_profile = LAZY_PROFILE_CLASSIC;
int lazy_current_theme = LAZY_THEME_DEFAULT;
char lazy_custom_theme_name[64] = "";
bool lazy_config_only = FALSE;
bool lazy_plugins_only = FALSE;

static const char *profile_names[LAZY_PROFILE_COUNT] = {
	"classic",
	"modern",
	"termux"
};

static const char *profile_labels[LAZY_PROFILE_COUNT] = {
	"Classic Nano   (^O/^X/^W, ^Z Cfg, ^S Plug, ^D Split)",
	"Lazy Modern    (^S Save, ^Q Quit, ^F Find, ^D Split)",
	"Termux Compact (^Z Cfg, ^S Plug, ^D Split, ^Q Save+Quit)"
};

typedef struct lazy_theme_spec {
	const char *name;
	const char *label;
	const char *editor;
	const char *title;
	const char *number;
	const char *status;
	const char *key;
	const char *func;
	const char *selected;
	const char *error;
} lazy_theme_spec;

static const lazy_theme_spec builtin_themes[LAZY_THEME_BUILTIN_COUNT] = {
	{
		"default", "Default          (native terminal background)",
		NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL
	},
	{
		"darkblue", "Dark Blue        (midnight navy coding theme)",
		"#EEF,#013", "bold,#FFF,#026", "#6AF,#013", "bold,#012,#5CF",
		"bold,#5DF,#013", "#CDF,#013", "#012,#6CF", "bold,#FFF,#B22"
	},
	{
		"tokyonight", "Tokyo Night      (deep indigo & electric blue)",
		"#CDE,#112", "bold,#FFF,#236", "#569,#112", "bold,#112,#7AF",
		"bold,#7CF,#112", "#ABC,#112", "#FFF,#347", "bold,#FFF,#D45"
	},
	{
		"dracula", "Dracula          (dark purple, pink & mint)",
		"#FFE,#223", "bold,#FFF,#548", "#77A,#223", "bold,#223,#B8F",
		"bold,#5F9,#223", "#EDE,#223", "#223,#F7C", "bold,#FFF,#F44"
	},
	{
		"catppuccin", "Catppuccin Mocha (soft pastel dark espresso)",
		"#DEF,#112", "bold,#112,#8BF", "#779,#112", "bold,#112,#CBF",
		"bold,#8ED,#112", "#CDE,#112", "#112,#FBE", "bold,#112,#F78"
	},
	{
		"nord", "Nord             (arctic polar night & frost)",
		"#EFF,#234", "bold,#EFF,#468", "#678,#234", "bold,#234,#8CD",
		"bold,#8DD,#234", "#DDE,#234", "#234,#8BC", "bold,#FFF,#B56"
	},
	{
		"gruvbox", "Gruvbox Dark     (retro warm charcoal & amber)",
		"#FEB,#222", "bold,#222,#D82", "#876,#222", "bold,#222,#FA3",
		"bold,#FB3,#222", "#DDA,#222", "#222,#B94", "bold,#FFF,#C22"
	},
	{
		"onedark", "One Dark         (VSCode / Atom dark slate)",
		"#CDE,#222", "bold,#FFF,#258", "#678,#222", "bold,#222,#6AF",
		"bold,#6BF,#222", "#BBC,#222", "#FFF,#357", "bold,#FFF,#D56"
	},
	{
		"monokai", "Monokai Pro      (obsidian, rose & acid lime)",
		"#FFE,#222", "bold,#FFF,#D26", "#776,#222", "bold,#222,#AD3",
		"bold,#AE3,#222", "#EEE,#222", "#222,#FD6", "bold,#FFF,#F25"
	},
	{
		"solarized", "Solarized Dark   (deep teal-navy & warm gold)",
		"#CCD,#022", "bold,#EFF,#166", "#577,#022", "bold,#022,#2AA",
		"bold,#CA2,#022", "#ABB,#022", "#022,#29D", "bold,#FFF,#C32"
	},
	{
		"githubdark", "GitHub Dark      (deep carbon & GitHub blue)",
		"#EEF,#111", "bold,#FFF,#148", "#678,#111", "bold,#111,#5AF",
		"bold,#6BF,#111", "#BCD,#111", "#FFF,#247", "bold,#FFF,#D33"
	},
	{
		"everforest", "Everforest       (calm deep forest & sage)",
		"#EDD,#222", "bold,#222,#7B7", "#787,#222", "bold,#222,#9C8",
		"bold,#AC7,#222", "#DCC,#222", "#222,#8B8", "bold,#FFF,#D66"
	},
};

const char *lazy_builtin_theme_name(int idx)
{
	if (idx < 0 || idx >= LAZY_THEME_BUILTIN_COUNT)
		return "default";
	return builtin_themes[idx].name;
}

const char *lazy_builtin_theme_label(int idx)
{
	if (idx < 0 || idx >= LAZY_THEME_BUILTIN_COUNT)
		return builtin_themes[0].label;
	return builtin_themes[idx].label;
}

const char *lazy_get_active_theme_name(void)
{
	if (lazy_custom_theme_name[0] != '\0')
		return lazy_custom_theme_name;
	return lazy_builtin_theme_name(lazy_current_theme);
}

typedef struct lazy_action_entry {
	const char *rc_name;
	const char *label;
	void (*func)(void);
	int menus;
	const char *classic_key;
	const char *modern_key;
	const char *termux_key;
	char custom_key[24];
} lazy_action_entry;

static lazy_action_entry lazy_actions[] = {
	{"exit",          "Exit / Close Buffer",  do_exit,              MMAIN, "^X",  "^Q",  "^X",  ""},
	{"lazyconfig",    "Config Mode",          do_lazy_config,       MMAIN, "^Z",  "M-2", "^Z",  ""},
	{"lazyplugins",   "Plugins & Themes",     do_lazy_plugins,      MMAIN, "^S",  "M-5", "^S",  ""},
	{"lazysplit",     "Split View",           do_lazy_split,        MMAIN, "^D",  "^D",  "^D",  ""},
	{"savefile",      "Quick Save",           do_savefile,          MMAIN, "M-5", "^S",  "M-5", ""},
	{"writeout",      "Write Out (Save As)",  do_writeout,          MMAIN, "^O",  "^W",  "^O",  ""},
	{"quicksaveexit", "Save & Quit (1-key)",  do_quicksave_exit,    MMAIN, "M-4", "M-4", "^Q",  ""},
	{"insert",        "Read / Insert File",   do_insertfile,        MMAIN, "^R",  "^O",  "M-O", ""},
	{"whereis",       "Find / Search",        do_search_forward,    MMAIN, "^W",  "^F",  "^F",  ""},
	{"replace",       "Search & Replace",     do_replace,           MMAIN, "^\\", "^R",  "^R",  ""},
	{"cut",           "Cut Line / Selection", cut_text,             MMAIN, "^K",  "^X",  "^K",  ""},
	{"copy",          "Copy Line / Selection",copy_text,            MMAIN, "M-6", "^C",  "M-6", ""},
	{"paste",         "Paste",                paste_text,           MMAIN, "^U",  "^V",  "^U",  ""},
#ifndef NANO_TINY
	{"undo",          "Undo",                 do_undo,              MMAIN, "M-U", "^Z",  "M-U", ""},
	{"redo",          "Redo",                 do_redo,              MMAIN, "M-E", "^Y",  "M-E", ""},
	{"duplicateline", "Duplicate Line",       do_duplicate_line,    MMAIN, "M-1", "M-1", "M-1", ""},
#endif
#ifdef ENABLE_COMMENT
	{"comment",       "Toggle Comment",       do_comment,           MMAIN, "M-3", "M-3", "^/",  ""},
#endif
	{"gotoline",      "Go To Line",           do_gotolinecolumn,    MMAIN, "^_",  "^T",  "M-G", ""},
#ifndef NANO_TINY
	{"mark",          "Set Selection Mark",   do_mark,              MMAIN, "M-A", "^A",  "M-A", ""},
#endif
#ifdef ENABLE_HELP
	{"help",          "Help Viewer",          do_help,              MMAIN, "^G",  "F1",  "^G",  ""},
#endif
};

#define LAZY_ACTION_COUNT (sizeof(lazy_actions) / sizeof(lazy_actions[0]))

typedef struct lazy_toggle_entry {
	const char *rc_name;
	const char *label;
	const char *desc;
	int flag;
	bool default_on;
} lazy_toggle_entry;

static const lazy_toggle_entry lazy_toggles[] = {
#ifdef ENABLE_LINENUMBERS
	{"linenumbers",   "Line Numbers",         "Show line numbers in left gutter",              LINE_NUMBERS,    TRUE},
#endif
#ifndef NANO_TINY
	{"freecursor",    "Free Cursor Move",     "Move cursor freely even before typing",         LAZY_FREECURSOR, TRUE},
	{"autoindent",    "Auto-Indent",          "Match indentation on new lines",                AUTOINDENT,      TRUE},
	{"softwrap",      "Soft Wrap",            "Wrap long lines visually without breaking",     SOFTWRAP,        TRUE},
	{"autoclose",     "Auto-Close Pairs",     "Auto-close () [] {} \"\" '' while typing",      LAZY_AUTOCLOSE,  TRUE},
	{"fastwrite",     "Fast WriteOut",        "Save named files via WriteOut without prompt",  LAZY_FASTWRITE,  FALSE},
#endif
	{"saveonexit",    "Auto-Save on Exit",    "Save modified named files on Exit, no prompt",  SAVE_ON_EXIT,    FALSE},
	{"nohelp",        "Hide Bottom Help Bar", "Hide 2-row shortcut bar for more edit space",   NO_HELP,         FALSE},
#ifndef NANO_TINY
	{"smarthome",     "Smart Home Key",       "Jump between first non-blank and column 0",     SMART_HOME,      TRUE},
#endif
#ifdef ENABLE_MOUSE
	{"mouse",         "Mouse Support",        "Click to place cursor & scroll with wheel",     USE_MOUSE,       TRUE},
#endif
#ifndef NANO_TINY
	{"tabstospaces",  "Tabs to Spaces",       "Insert spaces instead of literal tab chars",    TABS_TO_SPACES,  FALSE},
#endif
	{"constantshow",  "Constant Cursor Pos",  "Always show line/col in status bar",            CONSTANT_SHOW,   FALSE},
#ifndef NANO_TINY
	{"minibar",       "Compact Minibar",      "Merge title & status info into bottom bar",     MINIBAR,         FALSE},
#endif
#ifdef ENABLED_WRAPORJUSTIFY
	{"trimblanks",    "Trim Trailing Blanks", "Remove trailing spaces when wrapping",          TRIM_BLANKS,     FALSE},
#endif
	{"casesensitive", "Case-Sensitive Find",  "Make search match letter case by default",      CASE_SENSITIVE,  FALSE},
};

#define LAZY_TOGGLE_COUNT (sizeof(lazy_toggles) / sizeof(lazy_toggles[0]))

static const char *profile_key_for_action(size_t idx)
{
	if (lazy_current_profile == LAZY_PROFILE_MODERN)
		return lazy_actions[idx].modern_key;
	if (lazy_current_profile == LAZY_PROFILE_TERMUX)
		return lazy_actions[idx].termux_key;
	return lazy_actions[idx].classic_key;
}

static const char *effective_key_for_action(size_t idx)
{
	if (lazy_actions[idx].custom_key[0] != '\0')
		return lazy_actions[idx].custom_key;
	return profile_key_for_action(idx);
}

/* Apply LazyNano's built-in defaults before parsing user rcfiles. */
void lazy_apply_defaults(void)
{
	for (size_t i = 0; i < LAZY_TOGGLE_COUNT; i++) {
		if (lazy_toggles[i].default_on)
			SET(lazy_toggles[i].flag);
		else
			UNSET(lazy_toggles[i].flag);
	}
	SET(QUICK_BLANK);
	if (tabsize == -1)
		tabsize = 4;
}

/* Record a custom bind parsed from rcfile so Config Mode stays in sync. */
void lazy_record_custom_bind(const char *keystr, void (*func)(void), int menu)
{
	if (keystr == NULL || func == NULL || !(menu & MMAIN))
		return;

	for (size_t i = 0; i < LAZY_ACTION_COUNT; i++) {
		if (lazy_actions[i].func == func) {
			snprintf(lazy_actions[i].custom_key, sizeof(lazy_actions[i].custom_key),
					"%s", keystr);
			break;
		}
	}
}

/* Apply a single MMAIN binding to sclist cleanly (replacing conflicting key). */
static void lazy_bind_in_sclist(const char *keystr, void (*func)(void), int menus)
{
	int keycode;
	keystruct *newsc;

	if (keystr == NULL || *keystr == '\0' || func == NULL)
		return;

	keycode = keycode_from_string(keystr);
	if (keycode < 0 || keycode == ESC_CODE)
		return;

	for (keystruct *s = sclist; s != NULL; s = s->next) {
		bool s_is_meta = (s->keystr && strncmp(s->keystr, "M-", 2) == 0);
		bool k_is_meta = (strncmp(keystr, "M-", 2) == 0);

		if ((s->menus & menus) && s->keycode == keycode && s_is_meta == k_is_meta)
			s->menus &= ~menus;
	}

	newsc = nmalloc(sizeof(keystruct));
	newsc->keystr = copy_of(keystr);
	newsc->keycode = keycode;
	newsc->menus = menus;
	newsc->func = func;
#ifndef NANO_TINY
	newsc->toggle = 0;
#endif
#ifdef ENABLE_NANORC
	newsc->expansion = NULL;
#endif
	newsc->next = sclist;
	sclist = newsc;
}

/* Rebuild sclist cleanly from active profile + custom overrides + plugin binds. */
void lazy_rebuild_shortcuts(void)
{
	if (lazy_current_profile == LAZY_PROFILE_MODERN)
		SET(MODERN_BINDINGS);
	else
		UNSET(MODERN_BINDINGS);

	if (lazy_current_profile != LAZY_PROFILE_CLASSIC)
		UNSET(PRESERVE);

	reset_sclist();
	shortcut_init_keys();

	for (size_t i = 0; i < LAZY_ACTION_COUNT; i++) {
		const char *key = effective_key_for_action(i);
		const char *base_key = lazy_actions[i].classic_key;

		if (lazy_current_profile != LAZY_PROFILE_CLASSIC ||
				lazy_actions[i].custom_key[0] != '\0' ||
				strcmp(key, base_key) != 0) {
			if (lazy_actions[i].custom_key[0] != '\0') {
				for (keystruct *s = sclist; s != NULL; s = s->next) {
					if ((s->menus & MMAIN) && s->func == lazy_actions[i].func)
						s->menus &= ~MMAIN;
				}
			}
			lazy_bind_in_sclist(key, lazy_actions[i].func, lazy_actions[i].menus);
		}
	}

	/* Re-apply enabled user plugin shortcuts on top. */
	lazy_plugins_apply_keybinds();

	/* Safety guarantee: do_exit MUST always have a binding in MMAIN. */
	if (first_sc_for(MMAIN, do_exit) == NULL)
		lazy_bind_in_sclist("^X", do_exit, MMAIN);
}

bool lazy_set_profile_by_name(const char *name, bool rebuild_now)
{
	if (name == NULL)
		return FALSE;

	for (int i = 0; i < LAZY_PROFILE_COUNT; i++) {
		if (strcasecmp(name, profile_names[i]) == 0) {
			lazy_current_profile = i;
			if (rebuild_now)
				lazy_rebuild_shortcuts();
			return TRUE;
		}
	}
	return FALSE;
}

/* Resolve the lazynano config directory (~/.config/lazynano or $XDG_CONFIG_HOME/lazynano). */
char *lazy_get_config_dir(void)
{
	const char *xdg = getenv("XDG_CONFIG_HOME");
	if (xdg && xdg[0] != '\0')
		return concatenate(xdg, "/lazynano");

	get_homedir();
	if (homedir && homedir[0] != '\0')
		return concatenate(homedir, "/.config/lazynano");

	return copy_of(".lazynano");
}

/* Resolve the target path where Config Mode saves lazynanorc. */
char *lazy_get_config_path(void)
{
#ifdef ENABLE_NANORC
	if (custom_nanorc && custom_nanorc[0] != '\0')
		return copy_of(custom_nanorc);
#endif
	char *dir = lazy_get_config_dir();
	char *res = concatenate(dir, "/lazynanorc");
	free(dir);
	return res;
}

/* Recursively create a directory (mkdir -p). */
bool lazy_ensure_dir(const char *dirpath)
{
	char *path;

	if (dirpath == NULL || dirpath[0] == '\0')
		return TRUE;

	path = copy_of(dirpath);
	for (char *p = path + 1; *p != '\0'; p++) {
		if (*p == '/') {
			*p = '\0';
			if (mkdir(path, 0755) != 0 && errno != EEXIST) {
				free(path);
				return FALSE;
			}
			*p = '/';
		}
	}

	if (mkdir(path, 0755) != 0 && errno != EEXIST) {
		free(path);
		return FALSE;
	}

	free(path);
	return TRUE;
}

static bool lazy_ensure_parent_dirs(const char *filepath)
{
	char *path = copy_of(filepath);
	char *slash = strrchr(path, '/');
	bool ok = TRUE;

	if (slash != NULL && slash != path) {
		*slash = '\0';
		ok = lazy_ensure_dir(path);
	}

	free(path);
	return ok;
}

#ifdef ENABLE_COLOR
static void lazy_set_color_str(int element, const char *spec)
{
	if (spec == NULL || *spec == '\0')
		return;
	char *dup = copy_of(spec);
	set_interface_color(element, dup);
	free(dup);
}

static void lazy_clear_all_color_combos(void)
{
	for (int i = 0; i < NUMBER_OF_ELEMENTS; i++) {
		free(color_combo[i]);
		color_combo[i] = NULL;
	}
}

/* Load a user custom theme file from ~/.config/lazynano/themes/<name>.theme. */
bool lazy_load_custom_theme_file(const char *name, bool refresh_pairs)
{
	char *cfgdir, *themepath;
	FILE *fp;
	char line[256];

	if (name == NULL || *name == '\0' || strchr(name, '/') != NULL)
		return FALSE;

	cfgdir = lazy_get_config_dir();
	themepath = nmalloc(strlen(cfgdir) + strlen(name) + 32);
	sprintf(themepath, "%s/themes/%s.theme", cfgdir, name);
	free(cfgdir);

	fp = fopen(themepath, "rb");
	free(themepath);
	if (fp == NULL)
		return FALSE;

	lazy_clear_all_color_combos();

	while (fgets(line, sizeof(line), fp) != NULL) {
		size_t len = strlen(line);
		while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
			line[--len] = '\0';

		char *p = line;
		while (*p == ' ' || *p == '\t')
			p++;
		if (*p == '\0' || *p == '#')
			continue;

		char *eq = strchr(p, '=');
		if (eq == NULL)
			continue;
		*eq++ = '\0';

		if (strcmp(p, "editorcolor") == 0)
			lazy_set_color_str(EDITOR_CANVAS, eq);
		else if (strcmp(p, "titlecolor") == 0) {
			lazy_set_color_str(TITLE_BAR, eq);
			lazy_set_color_str(MINI_INFOBAR, eq);
			lazy_set_color_str(PROMPT_BAR, eq);
		} else if (strcmp(p, "numbercolor") == 0)
			lazy_set_color_str(LINE_NUMBER, eq);
		else if (strcmp(p, "statuscolor") == 0)
			lazy_set_color_str(STATUS_BAR, eq);
		else if (strcmp(p, "keycolor") == 0)
			lazy_set_color_str(KEY_COMBO, eq);
		else if (strcmp(p, "functioncolor") == 0)
			lazy_set_color_str(FUNCTION_TAG, eq);
		else if (strcmp(p, "selectedcolor") == 0)
			lazy_set_color_str(SELECTED_TEXT, eq);
		else if (strcmp(p, "errorcolor") == 0)
			lazy_set_color_str(ERROR_MESSAGE, eq);
	}

	fclose(fp);

	snprintf(lazy_custom_theme_name, sizeof(lazy_custom_theme_name), "%s", name);
	if (refresh_pairs && has_colors()) {
		set_interface_colorpairs();
		if (openfile && openfile->syntax)
			prepare_palette();
	}
	return TRUE;
}

void lazy_apply_theme_colors(bool refresh_pairs)
{
	if (lazy_custom_theme_name[0] != '\0') {
		if (lazy_load_custom_theme_file(lazy_custom_theme_name, refresh_pairs))
			return;
		lazy_custom_theme_name[0] = '\0';
	}

	lazy_clear_all_color_combos();

	if (lazy_current_theme > 0 && lazy_current_theme < LAZY_THEME_BUILTIN_COUNT) {
		const lazy_theme_spec *t = &builtin_themes[lazy_current_theme];
		lazy_set_color_str(EDITOR_CANVAS, t->editor);
		lazy_set_color_str(TITLE_BAR,     t->title);
		lazy_set_color_str(MINI_INFOBAR,  t->title);
		lazy_set_color_str(PROMPT_BAR,    t->title);
		lazy_set_color_str(LINE_NUMBER,   t->number);
		lazy_set_color_str(STATUS_BAR,    t->status);
		lazy_set_color_str(KEY_COMBO,     t->key);
		lazy_set_color_str(FUNCTION_TAG,  t->func);
		lazy_set_color_str(SELECTED_TEXT, t->selected);
		lazy_set_color_str(ERROR_MESSAGE, t->error);
	}

	if (refresh_pairs && has_colors()) {
		set_interface_colorpairs();
		if (openfile && openfile->syntax)
			prepare_palette();
	}
}
#endif

bool lazy_set_theme_by_name(const char *name, bool refresh_pairs)
{
	if (name == NULL || *name == '\0')
		return FALSE;

	/* Backward-compatible aliases for earlier v1.0 theme names. */
	if (strcasecmp(name, "ocean") == 0)
		name = "darkblue";
	else if (strcasecmp(name, "forest") == 0)
		name = "everforest";
	else if (strcasecmp(name, "amber") == 0)
		name = "gruvbox";
	else if (strcasecmp(name, "mono") == 0)
		name = "githubdark";

	for (int i = 0; i < LAZY_THEME_BUILTIN_COUNT; i++) {
		if (strcasecmp(name, builtin_themes[i].name) == 0) {
			lazy_current_theme = i;
			lazy_custom_theme_name[0] = '\0';
#ifdef ENABLE_COLOR
			lazy_apply_theme_colors(refresh_pairs);
#else
			(void)refresh_pairs;
#endif
			return TRUE;
		}
	}

#ifdef ENABLE_COLOR
	if (lazy_load_custom_theme_file(name, refresh_pairs))
		return TRUE;
#endif
	return FALSE;
}

/* Write the current configuration to lazynanorc so it loads on every boot. */
bool lazy_save_config(char *errbuf, size_t errlen)
{
	char *cfgpath = lazy_get_config_path();
	FILE *fp;

	if (!lazy_ensure_parent_dirs(cfgpath)) {
		if (errbuf)
			snprintf(errbuf, errlen, "Cannot create dir for %s: %s", cfgpath, strerror(errno));
		free(cfgpath);
		return FALSE;
	}

	fp = fopen(cfgpath, "wb");
	if (fp == NULL) {
		if (errbuf)
			snprintf(errbuf, errlen, "Cannot write %s: %s", cfgpath, strerror(errno));
		free(cfgpath);
		return FALSE;
	}

	fprintf(fp, "# lazynano configuration (managed by Config Mode)\n");
	fprintf(fp, "# Edit directly or run: lazynano --config (^Z in editor)\n\n");

	fprintf(fp, "set profile %s\n", profile_names[lazy_current_profile]);
	fprintf(fp, "set theme %s\n", lazy_get_active_theme_name());
	fprintf(fp, "set tabsize %zd\n\n", tabsize > 0 ? tabsize : 4);

	fprintf(fp, "# Lazy & Editor Feature Toggles\n");
	for (size_t i = 0; i < LAZY_TOGGLE_COUNT; i++) {
		fprintf(fp, "%s %s\n",
				ISSET(lazy_toggles[i].flag) ? "set" : "unset",
				lazy_toggles[i].rc_name);
	}

	fprintf(fp, "\n# Custom Shortcut Overrides\n");
	for (size_t i = 0; i < LAZY_ACTION_COUNT; i++) {
		if (lazy_actions[i].custom_key[0] != '\0') {
			fprintf(fp, "bind %s %s main\n",
					lazy_actions[i].custom_key,
					lazy_actions[i].rc_name);
		}
	}

	if (fclose(fp) != 0) {
		if (errbuf)
			snprintf(errbuf, errlen, "Write failed for %s: %s", cfgpath, strerror(errno));
		free(cfgpath);
		return FALSE;
	}

	free(cfgpath);
	return TRUE;
}

/* Apply shortcuts, colors, mouse, and window layout immediately in live session. */
void lazy_apply_live_session(void)
{
	lazy_rebuild_shortcuts();
#ifdef ENABLE_COLOR
	lazy_apply_theme_colors(TRUE);
#endif
#ifdef ENABLE_MOUSE
	if (!lazy_config_only && !lazy_plugins_only)
		mouse_init();
#endif
	if (!lazy_config_only && !lazy_plugins_only && midwin != NULL) {
		window_init();
		draw_all_subwindows();
		refresh_needed = TRUE;
	}
}

static void lazy_reset_all_defaults(void)
{
	lazy_current_profile = LAZY_PROFILE_CLASSIC;
	lazy_current_theme = LAZY_THEME_DEFAULT;
	lazy_custom_theme_name[0] = '\0';
	tabsize = 4;
	for (size_t i = 0; i < LAZY_ACTION_COUNT; i++)
		lazy_actions[i].custom_key[0] = '\0';
	lazy_apply_defaults();
	lazy_apply_live_session();
}

static bool lazy_capture_key_combo(WINDOW *win, char *out, size_t outsize,
		char *msg, size_t msglen)
{
	int ch;

	wtimeout(win, -1);
	ch = wgetch(win);

	if (ch == ERR)
		return FALSE;

	if (ch == ESC_CODE) {
		int next;
		wtimeout(win, 35);
		next = wgetch(win);
		wtimeout(win, -1);

		if (next == ERR) {
			snprintf(msg, msglen, "Key capture cancelled");
			return FALSE;
		}

		if (next == 'O') {
			wtimeout(win, 20);
			int third = wgetch(win);
			wtimeout(win, -1);
			if (third >= 'P' && third <= 'S') {
				snprintf(out, outsize, "F%d", third - 'P' + 1);
				return TRUE;
			}
			snprintf(msg, msglen, "Unsupported escape sequence");
			return FALSE;
		}
		if (next == '[') {
			char seq[16];
			size_t len = 0;
			wtimeout(win, 20);
			while (len + 1 < sizeof(seq)) {
				int c = wgetch(win);
				if (c == ERR)
					break;
				seq[len++] = (char)c;
				if ((c >= 'A' && c <= 'Z') || c == '~')
					break;
			}
			wtimeout(win, -1);
			seq[len] = '\0';
			if (strcmp(seq, "15~") == 0) { snprintf(out, outsize, "F5"); return TRUE; }
			if (strcmp(seq, "17~") == 0) { snprintf(out, outsize, "F6"); return TRUE; }
			if (strcmp(seq, "18~") == 0) { snprintf(out, outsize, "F7"); return TRUE; }
			if (strcmp(seq, "19~") == 0) { snprintf(out, outsize, "F8"); return TRUE; }
			if (strcmp(seq, "20~") == 0) { snprintf(out, outsize, "F9"); return TRUE; }
			if (strcmp(seq, "21~") == 0) { snprintf(out, outsize, "F10"); return TRUE; }
			if (strcmp(seq, "23~") == 0) { snprintf(out, outsize, "F11"); return TRUE; }
			if (strcmp(seq, "24~") == 0) { snprintf(out, outsize, "F12"); return TRUE; }
			snprintf(msg, msglen, "Unsupported key sequence");
			return FALSE;
		}

		if (next >= 0x21 && next <= 0x7E) {
			snprintf(out, outsize, "M-%c", (char)toupper((unsigned char)next));
			if (keycode_from_string(out) >= 0)
				return TRUE;
		}
		snprintf(msg, msglen, "Invalid Alt combination");
		return FALSE;
	}

	if (ch >= KEY_F(1) && ch <= KEY_F(12)) {
		snprintf(out, outsize, "F%d", ch - KEY_F0);
		return TRUE;
	}

	if (ch == KEY_IC) {
		snprintf(out, outsize, "Ins");
		return TRUE;
	}
	if (ch == KEY_DC) {
		snprintf(out, outsize, "Del");
		return TRUE;
	}

	if (ch == '\r' || ch == '\n' || ch == KEY_ENTER || ch == '\t') {
		snprintf(msg, msglen, "Enter and Tab cannot be rebound here");
		return FALSE;
	}

	if (ch == 0) {
		snprintf(out, outsize, "^Space");
		return TRUE;
	}
	if (ch >= 1 && ch <= 26) {
		snprintf(out, outsize, "^%c", (char)(ch + 64));
		return TRUE;
	}
	if (ch == 28) { snprintf(out, outsize, "^\\"); return TRUE; }
	if (ch == 29) { snprintf(out, outsize, "^]"); return TRUE; }
	if (ch == 30) { snprintf(out, outsize, "^^"); return TRUE; }
	if (ch == 31) { snprintf(out, outsize, "^/"); return TRUE; }

	snprintf(msg, msglen, "Press Ctrl+<key>, Alt+<key>, or F1-F12");
	return FALSE;
}

static void lazy_assign_action_key(size_t idx, const char *new_key, char *msg, size_t msglen)
{
	int conflict_idx = -1;

	for (size_t i = 0; i < LAZY_ACTION_COUNT; i++) {
		if (i == idx)
			continue;
		if (strcasecmp(effective_key_for_action(i), new_key) == 0) {
			conflict_idx = (int)i;
			break;
		}
	}

	snprintf(lazy_actions[idx].custom_key, sizeof(lazy_actions[idx].custom_key), "%s", new_key);

	if (conflict_idx >= 0) {
		if (lazy_actions[conflict_idx].func == do_exit) {
			const char *fallback = (strcasecmp(new_key, "^X") != 0) ? "^X" : "^Q";
			snprintf(lazy_actions[conflict_idx].custom_key,
					sizeof(lazy_actions[conflict_idx].custom_key), "%s", fallback);
			snprintf(msg, msglen, "Bound %s -> %s (Exit moved to %s)",
					lazy_actions[idx].label, new_key, fallback);
		} else {
			snprintf(msg, msglen, "Bound %s -> %s (overrode %s)",
					lazy_actions[idx].label, new_key, lazy_actions[conflict_idx].label);
		}
	} else {
		snprintf(msg, msglen, "Bound %s -> %s", lazy_actions[idx].label, new_key);
	}

	lazy_apply_live_session();
}

enum {
	TAB_PRESETS = 0,
	TAB_SHORTCUTS,
	TAB_TOGGLES,
	TAB_CONFIG,
	TAB_COUNT
};

static const char *tab_names[TAB_COUNT] = {
	"1:Presets",
	"2:Shortcuts",
	"3:Toggles",
	"4:Save/Reset"
};

static const char *tab_names_compact[TAB_COUNT] = {
	"1:Mode",
	"2:Keys",
	"3:Opts",
	"4:Save"
};

static size_t tab_item_count(int tab)
{
	switch (tab) {
		case TAB_PRESETS:   return 3;
		case TAB_SHORTCUTS: return LAZY_ACTION_COUNT;
		case TAB_TOGGLES:   return LAZY_TOGGLE_COUNT;
		case TAB_CONFIG:    return 2;
		default:            return 0;
	}
}

static void draw_config_ui(WINDOW *win, int tab, size_t sel, size_t scroll,
		const char *status_msg, bool capturing)
{
	int rows, cols;
	int body_top = 4;
	int body_rows;
	char *cfgpath = lazy_get_config_path();

	wbkgd(win, ' ' | interface_color_pair[EDITOR_CANVAS]);

	getmaxyx(win, rows, cols);
	if (rows < 8 || cols < 30) {
		werase(win);
		mvwaddnstr(win, 0, 0, "lazynano config (resize terminal)", cols);
		wrefresh(win);
		free(cfgpath);
		return;
	}

	body_rows = rows - body_top - 3;
	if (body_rows < 1)
		body_rows = 1;

	werase(win);

	/* Row 0: Title bar */
	wattron(win, interface_color_pair[TITLE_BAR] | A_BOLD);
	mvwhline(win, 0, 0, ' ', cols);
	mvwaddnstr(win, 0, 2, "lazynano Config Mode", cols - 4);
	if (cols > 45) {
		const char *hint = "[s] Save  [q/Esc] Close";
		mvwaddnstr(win, 0, cols - (int)strlen(hint) - 2, hint, (int)strlen(hint));
	}
	wattroff(win, interface_color_pair[TITLE_BAR] | A_BOLD);

	/* Row 2: Tab bar (uses compact labels on narrow screens so all 4 tabs fit) */
	const char **tnames = (cols < 56) ? tab_names_compact : tab_names;
	int tab_gap = (cols < 56) ? 2 : 3;
	int tx = (cols < 56) ? 1 : 2;
	for (int t = 0; t < TAB_COUNT; t++) {
		int attr = (t == tab) ? (A_REVERSE | A_BOLD) : A_NORMAL;
		wattron(win, attr);
		if (tx + (int)strlen(tnames[t]) + 2 <= cols)
			mvwprintw(win, 2, tx, " %s ", tnames[t]);
		wattroff(win, attr);
		tx += (int)strlen(tnames[t]) + tab_gap;
	}

	mvwhline(win, 3, 0, '-', cols);

	size_t total = tab_item_count(tab);
	int valw = cols - 26;
	if (valw < 6)
		valw = 6;
	for (int r = 0; r < body_rows; r++) {
		size_t idx = scroll + (size_t)r;
		if (idx >= total)
			break;

		bool is_sel = (idx == sel);
		int y = body_top + r;

		if (is_sel)
			wattron(win, A_REVERSE);
		mvwhline(win, y, 1, ' ', cols - 2);

		if (tab == TAB_PRESETS) {
			if (idx == 0) {
				mvwprintw(win, y, 2, "%-16s : < %.*s >",
						"Shortcut Profile", valw, profile_labels[lazy_current_profile]);
			} else if (idx == 1) {
				const char *tlabel = (lazy_custom_theme_name[0] != '\0') ?
						lazy_custom_theme_name : builtin_themes[lazy_current_theme].label;
				mvwprintw(win, y, 2, "%-16s : < %.*s >",
						"Coding Theme", valw, tlabel);
			} else if (idx == 2) {
				mvwprintw(win, y, 2, "%-16s : < %zd spaces >",
						"Tab Size", tabsize > 0 ? tabsize : 4);
			}
		} else if (tab == TAB_SHORTCUTS) {
			const char *key = effective_key_for_action(idx);
			bool is_custom = (lazy_actions[idx].custom_key[0] != '\0');
			char linebuf[256];

			if (is_sel && capturing) {
				if (cols < 52)
					snprintf(linebuf, sizeof(linebuf), "%-18.18s [PRESS KEY..]", lazy_actions[idx].label);
				else
					snprintf(linebuf, sizeof(linebuf), "%-24s  [ PRESS NEW KEY... (Esc cancels) ]",
							lazy_actions[idx].label);
			} else if (cols < 52) {
				snprintf(linebuf, sizeof(linebuf), "%-20.20s %-6s %s",
						lazy_actions[idx].label, key,
						is_custom ? "(cust)" : "(prof)");
			} else {
				snprintf(linebuf, sizeof(linebuf), "%-24s  %-10s  %s",
						lazy_actions[idx].label, key,
						is_custom ? "(custom)" : "(profile)");
			}
			mvwaddnstr(win, y, 2, linebuf, cols - 4);
		} else if (tab == TAB_TOGGLES) {
			bool on = ISSET(lazy_toggles[idx].flag);
			char linebuf[256];
			snprintf(linebuf, sizeof(linebuf), "[%c] %-22s  %s",
					on ? 'x' : ' ',
					lazy_toggles[idx].label,
					lazy_toggles[idx].desc);
			mvwaddnstr(win, y, 2, linebuf, cols - 4);
		} else if (tab == TAB_CONFIG) {
			if (idx == 0)
				mvwaddnstr(win, y, 2, "[Save & Apply Now]        Write lazynanorc for next boot", cols - 4);
			else
				mvwaddnstr(win, y, 2, "[Reset to Defaults]       Restore Classic profile & LazyNano defaults", cols - 4);
		}

		if (is_sel)
			wattroff(win, A_REVERSE);
	}

	/* Live theme swatch preview on Tab 1 */
	if (tab == TAB_PRESETS && body_rows > 5) {
		mvwaddnstr(win, body_top + 4, 2, "Live Theme Preview:", cols - 4);
		wattron(win, interface_color_pair[LINE_NUMBER]);
		mvwaddnstr(win, body_top + 5, 2, "  1 ", 4);
		wattroff(win, interface_color_pair[LINE_NUMBER]);
		wattron(win, interface_color_pair[KEY_COMBO]);
		waddstr(win, "int ");
		wattroff(win, interface_color_pair[KEY_COMBO]);
		waddstr(win, "main(void) { ");
		wattron(win, interface_color_pair[SELECTED_TEXT]);
		waddstr(win, "return 0;");
		wattroff(win, interface_color_pair[SELECTED_TEXT]);
		waddstr(win, " }");
		if (body_rows > 7)
			mvwaddnstr(win, body_top + 7, 2, "Tip: Press ^S in editor for Plugins & Custom Themes Manager.", cols - 4);
	}

	if (tab == TAB_CONFIG && body_rows > 4) {
		size_t custom_count = 0;
		for (size_t i = 0; i < LAZY_ACTION_COUNT; i++)
			if (lazy_actions[i].custom_key[0] != '\0')
				custom_count++;

		char infobuf[256];
		int cfgw = cols - 18;
		if (cfgw < 8)
			cfgw = 8;
		mvwprintw(win, body_top + 3, 2, "Config file : %.*s", cfgw, cfgpath);
		snprintf(infobuf, sizeof(infobuf), "Profile: %s | Theme: %s | Binds: %zu",
				profile_names[lazy_current_profile],
				lazy_get_active_theme_name(),
				custom_count);
		mvwaddnstr(win, body_top + 4, 2, infobuf, cols - 4);
	}

	mvwhline(win, rows - 3, 0, '-', cols);

	wattron(win, interface_color_pair[STATUS_BAR]);
	mvwhline(win, rows - 2, 0, ' ', cols);
	mvwaddnstr(win, rows - 2, 2,
			(status_msg && status_msg[0]) ? status_msg :
			"Tab/1-4: Switch tab | Up/Down: Move | Enter/Space: Edit | s: Save | q: Close",
			cols - 4);
	wattroff(win, interface_color_pair[STATUS_BAR]);

	if (tab == TAB_SHORTCUTS)
		mvwaddnstr(win, rows - 1, 2,
				"Enter: Rebind selected key | x/Bsp: Reset key to profile | s: Save | q: Close",
				cols - 4);
	else if (tab == TAB_PRESETS)
		mvwaddnstr(win, rows - 1, 2,
				"Enter/Space/Left/Right: Cycle Profile/Theme/Tab | s: Save | q/Esc/^Z: Close",
				cols - 4);
	else
		mvwaddnstr(win, rows - 1, 2,
				"Enter/Space: Toggle/Run | Tab/1-4: Switch tab | s: Save & Apply | q/Esc: Close",
				cols - 4);

	wrefresh(win);
	free(cfgpath);
}

/* Interactive Config Mode entry point (callable via --config or ^Z / F2). */
void do_lazy_config(void)
{
	WINDOW *cfgwin = newwin(LINES, COLS, 0, 0);
	int tab = TAB_PRESETS;
	size_t sel = 0;
	size_t scroll = 0;
	char status_msg[256] = "";
	bool running = TRUE;

	if (cfgwin == NULL)
		return;

	keypad(cfgwin, TRUE);
	curs_set(0);

	while (running) {
		int rows, cols, body_rows;
		size_t total = tab_item_count(tab);

		getmaxyx(cfgwin, rows, cols);
		(void)cols;
		body_rows = rows - 7;
		if (body_rows < 1)
			body_rows = 1;

		if (total == 0)
			sel = 0;
		else if (sel >= total)
			sel = total - 1;

		if (sel < scroll)
			scroll = sel;
		else if (sel >= scroll + (size_t)body_rows)
			scroll = sel - (size_t)body_rows + 1;

		draw_config_ui(cfgwin, tab, sel, scroll, status_msg, FALSE);

		wtimeout(cfgwin, -1);
		int ch = waiting_keycodes() ? get_input(NULL) : wgetch(cfgwin);

		if (ch == KEY_RESIZE || ch == THE_WINDOW_RESIZED) {
			wresize(cfgwin, LINES, COLS);
			continue;
		}

		if (ch == ESC_CODE) {
			int next = waiting_keycodes() ? get_input(NULL) : ERR;
			if (next == ERR) {
				wtimeout(cfgwin, 25);
				next = wgetch(cfgwin);
				wtimeout(cfgwin, -1);
			}
			if (next == ERR) {
				running = FALSE;
				continue;
			}
			continue;
		}

		status_msg[0] = '\0';

		if (ch == 'q' || ch == 'Q' || ch == 0x18 /* ^X */ || ch == 0x1A /* ^Z */ || ch == KEY_F(2)) {
			running = FALSE;
		} else if (ch == '\t') {
			tab = (tab + 1) % TAB_COUNT;
			sel = 0;
			scroll = 0;
		} else if (ch == '1' || ch == '2' || ch == '3' || ch == '4') {
			tab = ch - '1';
			sel = 0;
			scroll = 0;
		} else if (ch == KEY_UP || ch == 'k') {
			if (total > 0)
				sel = (sel == 0) ? total - 1 : sel - 1;
		} else if (ch == KEY_DOWN || ch == 'j') {
			if (total > 0)
				sel = (sel + 1) % total;
		} else if (ch == KEY_LEFT || ch == 'h') {
			if (tab == TAB_PRESETS) {
				if (sel == 0) {
					lazy_current_profile = (lazy_current_profile + LAZY_PROFILE_COUNT - 1) % LAZY_PROFILE_COUNT;
					lazy_apply_live_session();
					snprintf(status_msg, sizeof(status_msg), "Profile: %s", profile_names[lazy_current_profile]);
				} else if (sel == 1) {
					lazy_custom_theme_name[0] = '\0';
					lazy_current_theme = (lazy_current_theme + LAZY_THEME_BUILTIN_COUNT - 1) % LAZY_THEME_BUILTIN_COUNT;
					lazy_apply_live_session();
					snprintf(status_msg, sizeof(status_msg), "Theme: %s", builtin_themes[lazy_current_theme].name);
				} else if (sel == 2) {
					tabsize = (tabsize <= 2) ? 8 : (tabsize <= 4 ? 2 : 4);
					snprintf(status_msg, sizeof(status_msg), "Tab size: %zd", tabsize);
				}
			} else {
				tab = (tab + TAB_COUNT - 1) % TAB_COUNT;
				sel = 0;
				scroll = 0;
			}
		} else if (ch == KEY_RIGHT || ch == 'l') {
			if (tab == TAB_PRESETS) {
				if (sel == 0) {
					lazy_current_profile = (lazy_current_profile + 1) % LAZY_PROFILE_COUNT;
					lazy_apply_live_session();
					snprintf(status_msg, sizeof(status_msg), "Profile: %s", profile_names[lazy_current_profile]);
				} else if (sel == 1) {
					lazy_custom_theme_name[0] = '\0';
					lazy_current_theme = (lazy_current_theme + 1) % LAZY_THEME_BUILTIN_COUNT;
					lazy_apply_live_session();
					snprintf(status_msg, sizeof(status_msg), "Theme: %s", builtin_themes[lazy_current_theme].name);
				} else if (sel == 2) {
					tabsize = (tabsize <= 2) ? 4 : (tabsize <= 4 ? 8 : 2);
					snprintf(status_msg, sizeof(status_msg), "Tab size: %zd", tabsize);
				}
			} else {
				tab = (tab + 1) % TAB_COUNT;
				sel = 0;
				scroll = 0;
			}
		} else if (ch == 's' || ch == 'S' || ch == 0x13 /* ^S */) {
			lazy_apply_live_session();
			if (lazy_save_config(status_msg, sizeof(status_msg))) {
				char *p = lazy_get_config_path();
				snprintf(status_msg, sizeof(status_msg), "Saved & applied: %s", p);
				free(p);
			}
		} else if (ch == 'r' || ch == 'R') {
			lazy_reset_all_defaults();
			snprintf(status_msg, sizeof(status_msg), "Reset to LazyNano defaults (press 's' to save)");
		} else if (tab == TAB_SHORTCUTS && (ch == 'x' || ch == 'X' ||
				ch == KEY_BACKSPACE || ch == DEL_CODE || ch == '\b')) {
			lazy_actions[sel].custom_key[0] = '\0';
			lazy_apply_live_session();
			snprintf(status_msg, sizeof(status_msg), "Reset %s to profile default (%s)",
					lazy_actions[sel].label, effective_key_for_action(sel));
		} else if (ch == '\r' || ch == '\n' || ch == KEY_ENTER || ch == ' ') {
			if (tab == TAB_PRESETS) {
				if (sel == 0) {
					lazy_current_profile = (lazy_current_profile + 1) % LAZY_PROFILE_COUNT;
					lazy_apply_live_session();
					snprintf(status_msg, sizeof(status_msg), "Profile switched to %s", profile_names[lazy_current_profile]);
				} else if (sel == 1) {
					lazy_custom_theme_name[0] = '\0';
					lazy_current_theme = (lazy_current_theme + 1) % LAZY_THEME_BUILTIN_COUNT;
					lazy_apply_live_session();
					snprintf(status_msg, sizeof(status_msg), "Theme switched to %s", builtin_themes[lazy_current_theme].name);
				} else if (sel == 2) {
					tabsize = (tabsize <= 2) ? 4 : (tabsize <= 4 ? 8 : 2);
					snprintf(status_msg, sizeof(status_msg), "Tab size set to %zd", tabsize);
				}
			} else if (tab == TAB_SHORTCUTS) {
				char captured[24] = "";
				snprintf(status_msg, sizeof(status_msg),
						"Press new key combo for '%s' (Esc to cancel)...",
						lazy_actions[sel].label);
				draw_config_ui(cfgwin, tab, sel, scroll, status_msg, TRUE);
				if (lazy_capture_key_combo(cfgwin, captured, sizeof(captured),
						status_msg, sizeof(status_msg))) {
					lazy_assign_action_key(sel, captured, status_msg, sizeof(status_msg));
				}
			} else if (tab == TAB_TOGGLES) {
				TOGGLE(lazy_toggles[sel].flag);
				lazy_apply_live_session();
				snprintf(status_msg, sizeof(status_msg), "%s: %s",
						lazy_toggles[sel].label,
						ISSET(lazy_toggles[sel].flag) ? "ON" : "OFF");
			} else if (tab == TAB_CONFIG) {
				if (sel == 0) {
					lazy_apply_live_session();
					if (lazy_save_config(status_msg, sizeof(status_msg))) {
						char *p = lazy_get_config_path();
						snprintf(status_msg, sizeof(status_msg), "Saved & applied: %s", p);
						free(p);
					}
				} else {
					lazy_reset_all_defaults();
					snprintf(status_msg, sizeof(status_msg), "Reset all settings to defaults (press 's' to save)");
				}
			}
		}
	}

	delwin(cfgwin);
	if (!lazy_config_only) {
		touchwin(stdscr);
		wnoutrefresh(stdscr);
		window_init();
		draw_all_subwindows();
		refresh_needed = TRUE;
		statusbar("Config applied");
		set_blankdelay_to_one();
	}
}
