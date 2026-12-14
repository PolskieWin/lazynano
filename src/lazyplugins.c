/**************************************************************************
 *   lazyplugins.c  --  Plugins & Custom Themes Manager (^S / --plugins)  *
 *                                                                        *
 *   Copyright (C) 2026 lazynano contributors                             *
 *   Licensed under the GNU General Public License, version 3 or later.   *
 **************************************************************************/

#include "prototypes.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_PLUGINS        64
#define MAX_PLUGIN_SLOTS   16
#define MAX_CUSTOM_THEMES  64

typedef enum {
	PLUG_FILTER = 0,
	PLUG_INSERT,
	PLUG_COMMAND,
	PLUG_HOOK_SAVE,
	PLUG_RC
} lazy_plugin_type;

typedef struct lazy_plugin {
	char id[64];
	char name[64];
	char desc[160];
	char key[24];
	char exec_cmd[256];
	lazy_plugin_type type;
	bool enabled;
	bool builtin;
} lazy_plugin;

static lazy_plugin plugins[MAX_PLUGINS];
static size_t plugin_count = 0;
static bool plugins_loaded = FALSE;

/* Trampoline slots so up to 16 plugins can register real MMAIN keybindings. */
static int slot_plugin_idx[MAX_PLUGIN_SLOTS];
static size_t slot_count = 0;

static void run_plugin_by_index(size_t idx, char *status_out, size_t status_len);

#define DEFINE_SLOT_TRAMPOLINE(N) \
static void lazy_plugin_slot_##N(void) { \
	if ((N) < slot_count && slot_plugin_idx[(N)] >= 0) { \
		char msg[192] = ""; \
		run_plugin_by_index((size_t)slot_plugin_idx[(N)], msg, sizeof(msg)); \
		if (msg[0]) { statusline(REMARK, "%s", msg); set_blankdelay_to_one(); } \
	} \
}

DEFINE_SLOT_TRAMPOLINE(0)  DEFINE_SLOT_TRAMPOLINE(1)
DEFINE_SLOT_TRAMPOLINE(2)  DEFINE_SLOT_TRAMPOLINE(3)
DEFINE_SLOT_TRAMPOLINE(4)  DEFINE_SLOT_TRAMPOLINE(5)
DEFINE_SLOT_TRAMPOLINE(6)  DEFINE_SLOT_TRAMPOLINE(7)
DEFINE_SLOT_TRAMPOLINE(8)  DEFINE_SLOT_TRAMPOLINE(9)
DEFINE_SLOT_TRAMPOLINE(10) DEFINE_SLOT_TRAMPOLINE(11)
DEFINE_SLOT_TRAMPOLINE(12) DEFINE_SLOT_TRAMPOLINE(13)
DEFINE_SLOT_TRAMPOLINE(14) DEFINE_SLOT_TRAMPOLINE(15)

static void (*slot_trampolines[MAX_PLUGIN_SLOTS])(void) = {
	lazy_plugin_slot_0,  lazy_plugin_slot_1,  lazy_plugin_slot_2,  lazy_plugin_slot_3,
	lazy_plugin_slot_4,  lazy_plugin_slot_5,  lazy_plugin_slot_6,  lazy_plugin_slot_7,
	lazy_plugin_slot_8,  lazy_plugin_slot_9,  lazy_plugin_slot_10, lazy_plugin_slot_11,
	lazy_plugin_slot_12, lazy_plugin_slot_13, lazy_plugin_slot_14, lazy_plugin_slot_15
};

static const char *plugin_type_str(lazy_plugin_type t)
{
	switch (t) {
		case PLUG_FILTER:    return "filter";
		case PLUG_INSERT:    return "insert";
		case PLUG_COMMAND:   return "command";
		case PLUG_HOOK_SAVE: return "hook_save";
		case PLUG_RC:        return "rc";
		default:             return "command";
	}
}

static lazy_plugin_type parse_plugin_type(const char *s)
{
	if (s == NULL) return PLUG_COMMAND;
	if (strcasecmp(s, "filter") == 0)    return PLUG_FILTER;
	if (strcasecmp(s, "insert") == 0)    return PLUG_INSERT;
	if (strcasecmp(s, "hook_save") == 0) return PLUG_HOOK_SAVE;
	if (strcasecmp(s, "rc") == 0)        return PLUG_RC;
	return PLUG_COMMAND;
}

static char *get_plugins_dir(void)
{
	char *cfg = lazy_get_config_dir();
	char *dir = concatenate(cfg, "/plugins");
	free(cfg);
	return dir;
}

static char *get_themes_dir(void)
{
	char *cfg = lazy_get_config_dir();
	char *dir = concatenate(cfg, "/themes");
	free(cfg);
	return dir;
}

static void slugify(const char *src, char *dst, size_t dstsize)
{
	size_t j = 0;
	for (size_t i = 0; src[i] && j + 1 < dstsize; i++) {
		unsigned char c = (unsigned char)src[i];
		if (isalnum(c))
			dst[j++] = (char)tolower(c);
		else if ((c == ' ' || c == '-' || c == '_') && j > 0 && dst[j - 1] != '-')
			dst[j++] = '-';
	}
	while (j > 0 && dst[j - 1] == '-')
		j--;
	if (j == 0 && dstsize > 6) {
		strcpy(dst, "custom");
		return;
	}
	dst[j] = '\0';
}

static void seed_builtin_plugins(void)
{
	static const struct {
		const char *id;
		const char *name;
		const char *desc;
		lazy_plugin_type type;
		const char *cmd;
	} builtins[] = {
		{"trim-whitespace", "Trim Whitespace",
		 "Auto-strip trailing spaces/tabs on save (or run now)",
		 PLUG_HOOK_SAVE, "@builtin:trim"},
		{"auto-chmod-exec", "Auto Chmod +x",
		 "Auto chmod +x saved scripts starting with #!",
		 PLUG_HOOK_SAVE, "@builtin:chmodx"},
		{"format-json", "Format JSON",
		 "Pretty-print JSON buffer with python3 -m json.tool",
		 PLUG_FILTER, "python3 -m json.tool"},
		{"sort-lines", "Sort Lines",
		 "Sort all lines in buffer alphabetically",
		 PLUG_FILTER, "LC_ALL=C sort"},
		{"insert-timestamp", "Insert Timestamp",
		 "Insert current YYYY-MM-DD HH:MM:SS at cursor",
		 PLUG_INSERT, "@builtin:timestamp"},
		{"git-status", "Git Quick Status",
		 "Show git branch and status summary in statusbar",
		 PLUG_COMMAND, "git status -sb 2>&1 | head -n 1"},
	};

	plugin_count = 0;
	for (size_t i = 0; i < sizeof(builtins) / sizeof(builtins[0]) && plugin_count < MAX_PLUGINS; i++) {
		lazy_plugin *p = &plugins[plugin_count++];
		memset(p, 0, sizeof(*p));
		snprintf(p->id, sizeof(p->id), "%s", builtins[i].id);
		snprintf(p->name, sizeof(p->name), "%s", builtins[i].name);
		snprintf(p->desc, sizeof(p->desc), "%s", builtins[i].desc);
		snprintf(p->exec_cmd, sizeof(p->exec_cmd), "%s", builtins[i].cmd);
		p->type = builtins[i].type;
		p->enabled = FALSE;
		p->builtin = TRUE;
	}
}

static int find_plugin_by_id(const char *id)
{
	for (size_t i = 0; i < plugin_count; i++)
		if (strcmp(plugins[i].id, id) == 0)
			return (int)i;
	return -1;
}

static void parse_plugin_file(const char *filepath, const char *id)
{
	FILE *fp = fopen(filepath, "rb");
	char line[384];
	int idx;
	lazy_plugin *p;

	if (fp == NULL)
		return;

	idx = find_plugin_by_id(id);
	if (idx >= 0) {
		p = &plugins[idx];
	} else {
		if (plugin_count >= MAX_PLUGINS) {
			fclose(fp);
			return;
		}
		p = &plugins[plugin_count++];
		memset(p, 0, sizeof(*p));
		snprintf(p->id, sizeof(p->id), "%s", id);
		snprintf(p->name, sizeof(p->name), "%s", id);
		p->type = PLUG_COMMAND;
		p->enabled = TRUE;
		p->builtin = FALSE;
	}

	while (fgets(line, sizeof(line), fp) != NULL) {
		size_t len = strlen(line);
		while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
			line[--len] = '\0';

		char *s = line;
		while (*s == ' ' || *s == '\t')
			s++;
		if (*s == '\0' || *s == '#')
			continue;

		char *eq = strchr(s, '=');
		if (eq == NULL)
			continue;
		*eq++ = '\0';

		if (strcmp(s, "name") == 0)
			snprintf(p->name, sizeof(p->name), "%s", eq);
		else if (strcmp(s, "description") == 0)
			snprintf(p->desc, sizeof(p->desc), "%s", eq);
		else if (strcmp(s, "type") == 0)
			p->type = parse_plugin_type(eq);
		else if (strcmp(s, "enabled") == 0)
			p->enabled = (strcmp(eq, "1") == 0 || strcasecmp(eq, "true") == 0);
		else if (strcmp(s, "key") == 0)
			snprintf(p->key, sizeof(p->key), "%s", eq);
		else if (strcmp(s, "exec") == 0)
			snprintf(p->exec_cmd, sizeof(p->exec_cmd), "%s", eq);
	}

	fclose(fp);
}

static bool save_plugin_file(const lazy_plugin *p)
{
	char *dir = get_plugins_dir();
	char *path;
	FILE *fp;

	if (!lazy_ensure_dir(dir)) {
		free(dir);
		return FALSE;
	}

	path = nmalloc(strlen(dir) + strlen(p->id) + 16);
	sprintf(path, "%s/%s.plugin", dir, p->id);
	free(dir);

	fp = fopen(path, "wb");
	free(path);
	if (fp == NULL)
		return FALSE;

	fprintf(fp, "# lazynano plugin\n");
	fprintf(fp, "name=%s\n", p->name);
	fprintf(fp, "description=%s\n", p->desc);
	fprintf(fp, "type=%s\n", plugin_type_str(p->type));
	fprintf(fp, "enabled=%d\n", p->enabled ? 1 : 0);
	if (p->key[0] != '\0')
		fprintf(fp, "key=%s\n", p->key);
	fprintf(fp, "exec=%s\n", p->exec_cmd);
	fclose(fp);
	return TRUE;
}

static void apply_rc_plugin_line(const char *rcline)
{
#ifdef ENABLE_NANORC
	const char *tmpbase = getenv("TMPDIR");
	char tmppath[PATH_MAX];
	FILE *fp;

	if (rcline == NULL || *rcline == '\0')
		return;
	if (tmpbase == NULL || tmpbase[0] == '\0')
		tmpbase = ".";

	snprintf(tmppath, sizeof(tmppath), "%s/lazynano_plug_%u.rc", tmpbase, (unsigned)getpid());
	fp = fopen(tmppath, "wb");
	if (fp == NULL)
		return;
	fprintf(fp, "%s\n", rcline);
	fclose(fp);

	fp = fopen(tmppath, "rb");
	if (fp != NULL)
		parse_rcfile(fp, FALSE, TRUE);
	unlink(tmppath);
#else
	(void)rcline;
#endif
}

/* Load built-in + user plugins from ~/.config/lazynano/plugins/. Fast if dir absent. */
void lazy_plugins_init(void)
{
	char *dir;
	DIR *dp;
	struct dirent *ent;

	seed_builtin_plugins();
	plugins_loaded = TRUE;

	dir = get_plugins_dir();
	dp = opendir(dir);
	if (dp == NULL) {
		free(dir);
		return;
	}

	while ((ent = readdir(dp)) != NULL) {
		size_t nlen = strlen(ent->d_name);
		if (nlen <= 7 || strcmp(ent->d_name + nlen - 7, ".plugin") != 0)
			continue;

		char id[64];
		size_t idlen = nlen - 7;
		if (idlen >= sizeof(id))
			idlen = sizeof(id) - 1;
		memcpy(id, ent->d_name, idlen);
		id[idlen] = '\0';

		char *full = nmalloc(strlen(dir) + nlen + 2);
		sprintf(full, "%s/%s", dir, ent->d_name);
		parse_plugin_file(full, id);
		free(full);
	}

	closedir(dp);
	free(dir);

	/* Apply enabled rc-type plugins on boot. */
	for (size_t i = 0; i < plugin_count; i++) {
		if (plugins[i].enabled && plugins[i].type == PLUG_RC)
			apply_rc_plugin_line(plugins[i].exec_cmd);
	}
}

/* Bind any enabled plugin that specifies a `key=...` in MMAIN. */
void lazy_plugins_apply_keybinds(void)
{
	slot_count = 0;
	for (size_t s = 0; s < MAX_PLUGIN_SLOTS; s++)
		slot_plugin_idx[s] = -1;

	if (!plugins_loaded)
		return;

	for (size_t i = 0; i < plugin_count && slot_count < MAX_PLUGIN_SLOTS; i++) {
		if (!plugins[i].enabled || plugins[i].key[0] == '\0')
			continue;
		int code = keycode_from_string(plugins[i].key);
		if (code < 0 || code == ESC_CODE)
			continue;

		size_t slot = slot_count++;
		slot_plugin_idx[slot] = (int)i;

		/* Clear conflicting MMAIN binding on this keycode. */
		bool k_is_meta = (strncmp(plugins[i].key, "M-", 2) == 0);
		for (keystruct *sc = sclist; sc != NULL; sc = sc->next) {
			bool s_is_meta = (sc->keystr && strncmp(sc->keystr, "M-", 2) == 0);
			if ((sc->menus & MMAIN) && sc->keycode == code && s_is_meta == k_is_meta)
				sc->menus &= ~MMAIN;
		}

		keystruct *n = nmalloc(sizeof(keystruct));
		n->keystr = copy_of(plugins[i].key);
		n->keycode = code;
		n->menus = MMAIN;
		n->func = slot_trampolines[slot];
#ifndef NANO_TINY
		n->toggle = 0;
#endif
#ifdef ENABLE_NANORC
		n->expansion = NULL;
#endif
		n->next = sclist;
		sclist = n;
	}
}

/* Native in-memory trailing whitespace trimmer (used by trim-whitespace plugin). */
static size_t trim_buffer_whitespace(void)
{
	size_t trimmed_lines = 0;
	if (openfile == NULL)
		return 0;

	for (linestruct *line = openfile->filetop; line != NULL; line = line->next) {
		size_t len = strlen(line->data);
		size_t newlen = len;
		while (newlen > 0 && (line->data[newlen - 1] == ' ' || line->data[newlen - 1] == '\t'))
			newlen--;
		if (newlen < len) {
			line->data[newlen] = '\0';
			openfile->totsize -= (len - newlen);
			if (line == openfile->current && openfile->current_x > newlen)
				openfile->current_x = newlen;
			trimmed_lines++;
		}
	}
	if (trimmed_lines > 0) {
#ifndef NANO_TINY
		discard_until(NULL);
		openfile->last_saved = NULL;
#endif
		set_modified();
		refresh_needed = TRUE;
	}
	return trimmed_lines;
}

/* Hook called just before normal file write in write_file(). */
void lazy_plugins_pre_save(void)
{
	if (!plugins_loaded)
		return;

	for (size_t i = 0; i < plugin_count; i++) {
		if (plugins[i].enabled && plugins[i].type == PLUG_HOOK_SAVE &&
				strcmp(plugins[i].exec_cmd, "@builtin:trim") == 0) {
			trim_buffer_whitespace();
		}
	}
}

/* Hook called right after a normal file write succeeds in write_file(). */
void lazy_plugins_post_save(const char *filename)
{
	if (!plugins_loaded || filename == NULL || filename[0] == '\0')
		return;

	for (size_t i = 0; i < plugin_count; i++) {
		if (!plugins[i].enabled || plugins[i].type != PLUG_HOOK_SAVE)
			continue;

		if (strcmp(plugins[i].exec_cmd, "@builtin:trim") == 0)
			continue;

		if (strcmp(plugins[i].exec_cmd, "@builtin:chmodx") == 0) {
			if (openfile && openfile->filetop &&
					strncmp(openfile->filetop->data, "#!", 2) == 0) {
				struct stat st;
				if (stat(filename, &st) == 0)
					chmod(filename, st.st_mode | 0111);
			}
			continue;
		}

		/* Custom shell hook_save plugin: export LAZYNANO_FILE and run silently. */
		setenv("LAZYNANO_FILE", filename, 1);
		char cmd[512];
		snprintf(cmd, sizeof(cmd), "%s >/dev/null 2>&1", plugins[i].exec_cmd);
		IGNORE_CALL_RESULT(system(cmd));
	}
}

/* Pipe current buffer through an external filter command safely using $TMPDIR. */
static bool run_filter_plugin(const char *cmd, char *status_out, size_t status_len)
{
	const char *tmpbase = getenv("TMPDIR");
	char inpath[PATH_MAX], outpath[PATH_MAX], shellcmd[1024];
	FILE *fp;
	int rc;

	if (openfile == NULL || ISSET(VIEW_MODE)) {
		snprintf(status_out, status_len, "Cannot filter buffer in view mode");
		return FALSE;
	}
	if (tmpbase == NULL || tmpbase[0] == '\0')
		tmpbase = ".";

	snprintf(inpath, sizeof(inpath), "%s/lazynano_flt_in_%u.tmp", tmpbase, (unsigned)getpid());
	snprintf(outpath, sizeof(outpath), "%s/lazynano_flt_out_%u.tmp", tmpbase, (unsigned)getpid());

	fp = fopen(inpath, "wb");
	if (fp == NULL) {
		snprintf(status_out, status_len, "Temp write failed: %s", strerror(errno));
		return FALSE;
	}
	for (linestruct *line = openfile->filetop; line != NULL; line = line->next) {
		if (line->next == NULL && line->data[0] == '\0')
			break;
		fprintf(fp, "%s\n", line->data);
	}
	fclose(fp);

	if (openfile->filename[0])
		setenv("LAZYNANO_FILE", openfile->filename, 1);

	snprintf(shellcmd, sizeof(shellcmd), "(%s) < \"%s\" > \"%s\" 2>/dev/null",
			cmd, inpath, outpath);
	rc = system(shellcmd);
	unlink(inpath);

	if (rc != 0) {
		unlink(outpath);
		snprintf(status_out, status_len, "Filter failed (exit %d) - buffer unchanged",
				WIFEXITED(rc) ? WEXITSTATUS(rc) : rc);
		return FALSE;
	}

	fp = fopen(outpath, "rb");
	if (fp == NULL) {
		unlink(outpath);
		snprintf(status_out, status_len, "Failed to read filter output");
		return FALSE;
	}

	/* Replace entire buffer content cleanly (clear stale undo stack first). */
#ifndef NANO_TINY
	discard_until(NULL);
	openfile->last_saved = NULL;
#endif
	free_lines(openfile->filetop);
	openfile->filetop = make_new_node(NULL);
	openfile->filetop->data = copy_of("");
	openfile->filebot = openfile->filetop;
	openfile->current = openfile->filetop;
	openfile->edittop = openfile->filetop;
	openfile->current_x = 0;
	openfile->totsize = 0;
	openfile->mark = NULL;

	char *linebuf = NULL;
	size_t cap = 0;
	ssize_t nread;
	linestruct *tailnode = openfile->filetop;
	bool first = TRUE;

	while ((nread = getline(&linebuf, &cap, fp)) > 0) {
		while (nread > 0 && (linebuf[nread - 1] == '\n' || linebuf[nread - 1] == '\r'))
			linebuf[--nread] = '\0';
		if (first) {
			free(tailnode->data);
			tailnode->data = copy_of(linebuf);
			first = FALSE;
		} else {
			linestruct *nl = make_new_node(tailnode);
			nl->data = copy_of(linebuf);
			tailnode->next = nl;
			tailnode = nl;
			openfile->totsize++;
		}
		openfile->totsize += mbstrlen(linebuf);
	}
	free(linebuf);
	fclose(fp);
	unlink(outpath);

	openfile->filebot = tailnode;
	if (!ISSET(NO_NEWLINES) && openfile->filebot->data[0] != '\0')
		new_magicline();
	renumber_from(openfile->filetop);
	openfile->current = openfile->filetop;
	openfile->edittop = openfile->filetop;
	openfile->current_x = 0;
	openfile->placewewant = 0;
	set_modified();
	refresh_needed = TRUE;
	return TRUE;
}

static void run_plugin_by_index(size_t idx, char *status_out, size_t status_len)
{
	if (idx >= plugin_count)
		return;

	lazy_plugin *p = &plugins[idx];

	if (strcmp(p->exec_cmd, "@builtin:trim") == 0) {
		size_t n = trim_buffer_whitespace();
		snprintf(status_out, status_len, "Trimmed trailing spaces on %zu line(s)", n);
		return;
	}

	if (strcmp(p->exec_cmd, "@builtin:chmodx") == 0) {
		if (openfile && openfile->filename[0]) {
			struct stat st;
			if (stat(openfile->filename, &st) == 0 && chmod(openfile->filename, st.st_mode | 0111) == 0)
				snprintf(status_out, status_len, "Marked %s executable (+x)", tail(openfile->filename));
			else
				snprintf(status_out, status_len, "Save file first before chmod +x");
		} else
			snprintf(status_out, status_len, "Buffer has no filename yet");
		return;
	}

	if (strcmp(p->exec_cmd, "@builtin:timestamp") == 0) {
		if (openfile == NULL || ISSET(VIEW_MODE)) {
			snprintf(status_out, status_len, "Cannot insert in view/standalone mode");
			return;
		}
		time_t now = time(NULL);
		struct tm *tm = localtime(&now);
		char buf[64];
		strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", tm);
		inject(buf, strlen(buf));
		snprintf(status_out, status_len, "Inserted %s", buf);
		return;
	}

	if (p->type == PLUG_RC) {
		apply_rc_plugin_line(p->exec_cmd);
		lazy_apply_live_session();
		snprintf(status_out, status_len, "Applied rc plugin: %s", p->name);
		return;
	}

	if (p->type == PLUG_FILTER) {
		if (run_filter_plugin(p->exec_cmd, status_out, status_len))
			snprintf(status_out, status_len, "Filtered buffer with %s", p->name);
		return;
	}

	if (p->type == PLUG_INSERT) {
		if (openfile == NULL || ISSET(VIEW_MODE)) {
			snprintf(status_out, status_len, "Cannot insert in view/standalone mode");
			return;
		}
		FILE *pipe = popen(p->exec_cmd, "r");
		if (pipe == NULL) {
			snprintf(status_out, status_len, "Plugin failed: %s", strerror(errno));
			return;
		}
		char outbuf[512];
		size_t n = fread(outbuf, 1, sizeof(outbuf) - 1, pipe);
		pclose(pipe);
		while (n > 0 && (outbuf[n - 1] == '\n' || outbuf[n - 1] == '\r'))
			n--;
		outbuf[n] = '\0';
		if (n > 0)
			inject(outbuf, n);
		snprintf(status_out, status_len, "Inserted output of %s", p->name);
		return;
	}

	/* PLUG_COMMAND or custom PLUG_HOOK_SAVE manual run */
	if (openfile && openfile->filename[0])
		setenv("LAZYNANO_FILE", openfile->filename, 1);
	if (openfile && openfile->current) {
		char lbuf[32];
		snprintf(lbuf, sizeof(lbuf), "%zd", openfile->current->lineno);
		setenv("LAZYNANO_LINE", lbuf, 1);
	}
	FILE *pipe = popen(p->exec_cmd, "r");
	if (pipe == NULL) {
		snprintf(status_out, status_len, "Command failed: %s", strerror(errno));
		return;
	}
	char line[256] = "";
	if (fgets(line, sizeof(line), pipe) != NULL) {
		size_t len = strlen(line);
		while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
			line[--len] = '\0';
	}
	pclose(pipe);
	snprintf(status_out, status_len, "%s: %s", p->name, line[0] ? line : "done");
}

/* ---- Theme discovery (12 built-ins + custom .theme files) ---- */
typedef struct lazy_theme_item {
	char name[64];
	char label[96];
	bool custom;
} lazy_theme_item;

static size_t collect_all_themes(lazy_theme_item *items, size_t max_items)
{
	size_t count = 0;

	for (int i = 0; i < LAZY_THEME_BUILTIN_COUNT && count < max_items; i++) {
		snprintf(items[count].name, sizeof(items[count].name), "%s", lazy_builtin_theme_name(i));
		snprintf(items[count].label, sizeof(items[count].label), "%s", lazy_builtin_theme_label(i));
		items[count].custom = FALSE;
		count++;
	}

	char *tdir = get_themes_dir();
	DIR *dp = opendir(tdir);
	if (dp != NULL) {
		struct dirent *ent;
		while ((ent = readdir(dp)) != NULL && count < max_items) {
			size_t nlen = strlen(ent->d_name);
			if (nlen <= 6 || strcmp(ent->d_name + nlen - 6, ".theme") != 0)
				continue;
			char tname[64];
			size_t slen = nlen - 6;
			if (slen >= sizeof(tname))
				slen = sizeof(tname) - 1;
			memcpy(tname, ent->d_name, slen);
			tname[slen] = '\0';

			snprintf(items[count].name, sizeof(items[count].name), "%s", tname);
			snprintf(items[count].label, sizeof(items[count].label), "%-16s (custom .theme)", tname);
			items[count].custom = TRUE;
			count++;
		}
		closedir(dp);
	}
	free(tdir);
	return count;
}

/* Simple single-line modal input prompt inside the TUI window. Returns TRUE on Enter, FALSE on Esc. */
static bool tui_prompt_line(WINDOW *win, const char *prompt, const char *initial,
		char *out, size_t outsize)
{
	int rows, cols;
	size_t len = 0;

	getmaxyx(win, rows, cols);
	snprintf(out, outsize, "%s", initial ? initial : "");
	len = strlen(out);

	curs_set(1);
	while (TRUE) {
		int max_prompt = cols / 2;
		if (max_prompt < 8)
			max_prompt = 8;
		int plen = (int)strlen(prompt);
		if (plen > max_prompt)
			plen = max_prompt;
		int avail = cols - plen - 5;
		if (avail < 4)
			avail = 4;
		const char *vis = ((int)len > avail) ? (out + (len - (size_t)avail)) : out;

		wattron(win, interface_color_pair[PROMPT_BAR] | A_BOLD);
		mvwhline(win, rows - 2, 0, ' ', cols);
		mvwprintw(win, rows - 2, 1, "%.*s: %.*s", plen, prompt, avail, vis);
		wattroff(win, interface_color_pair[PROMPT_BAR] | A_BOLD);
		wrefresh(win);

		int ch = wgetch(win);
		if (ch == ESC_CODE) {
			curs_set(0);
			return FALSE;
		}
		if (ch == '\r' || ch == '\n' || ch == KEY_ENTER) {
			curs_set(0);
			return TRUE;
		}
		if (ch == KEY_BACKSPACE || ch == DEL_CODE || ch == '\b') {
			if (len > 0)
				out[--len] = '\0';
		} else if (ch >= 0x20 && ch <= 0x7E && len + 1 < outsize) {
			out[len++] = (char)ch;
			out[len] = '\0';
		}
	}
}

/* Interactive modal to create & save a new custom plugin in ~/.config/lazynano/plugins/. */
static void tui_add_plugin(WINDOW *win, char *msg, size_t msglen)
{
	char name[64] = "", typestr[24] = "", cmd[256] = "", keystr[24] = "", slug[64] = "";

	if (!tui_prompt_line(win, "Plugin Name", "", name, sizeof(name)) || name[0] == '\0') {
		snprintf(msg, msglen, "Cancelled adding plugin");
		return;
	}
	if (!tui_prompt_line(win, "Type (filter/insert/command/hook_save/rc)", "filter", typestr, sizeof(typestr))) {
		snprintf(msg, msglen, "Cancelled adding plugin");
		return;
	}
	if (!tui_prompt_line(win, "Command or RC line", "", cmd, sizeof(cmd)) || cmd[0] == '\0') {
		snprintf(msg, msglen, "Cancelled adding plugin");
		return;
	}
	if (!tui_prompt_line(win, "Shortcut Key (optional, e.g. M-7)", "", keystr, sizeof(keystr))) {
		snprintf(msg, msglen, "Cancelled adding plugin");
		return;
	}

	slugify(name, slug, sizeof(slug));
	int idx = find_plugin_by_id(slug);
	lazy_plugin *p;
	if (idx >= 0) {
		p = &plugins[idx];
	} else {
		if (plugin_count >= MAX_PLUGINS) {
			snprintf(msg, msglen, "Plugin list full");
			return;
		}
		p = &plugins[plugin_count++];
		memset(p, 0, sizeof(*p));
		snprintf(p->id, sizeof(p->id), "%s", slug);
		p->builtin = FALSE;
	}

	snprintf(p->name, sizeof(p->name), "%s", name);
	snprintf(p->desc, sizeof(p->desc), "User %s plugin: %s", typestr, cmd);
	p->type = parse_plugin_type(typestr);
	snprintf(p->exec_cmd, sizeof(p->exec_cmd), "%s", cmd);
	snprintf(p->key, sizeof(p->key), "%s", keystr);
	p->enabled = TRUE;

	if (save_plugin_file(p)) {
		if (p->type == PLUG_RC)
			apply_rc_plugin_line(p->exec_cmd);
		lazy_apply_live_session();
		snprintf(msg, msglen, "Added plugin '%s' -> plugins/%s.plugin", p->name, p->id);
	} else {
		snprintf(msg, msglen, "Failed to save plugin file");
	}
}

/* Interactive modal to create & apply a custom .theme file in ~/.config/lazynano/themes/. */
static void tui_add_theme(WINDOW *win, char *msg, size_t msglen)
{
	char name[64] = "", slug[64] = "", editor[32] = "", titlec[32] = "", keyc[32] = "", numc[32] = "";

	if (!tui_prompt_line(win, "Custom Theme Name", "", name, sizeof(name)) || name[0] == '\0') {
		snprintf(msg, msglen, "Cancelled adding theme");
		return;
	}
	if (!tui_prompt_line(win, "Editor FG,BG (e.g. #EEF,#013)", "#EEF,#013", editor, sizeof(editor))) {
		snprintf(msg, msglen, "Cancelled adding theme");
		return;
	}
	if (!tui_prompt_line(win, "Title Bar color", "bold,#FFF,#026", titlec, sizeof(titlec))) {
		snprintf(msg, msglen, "Cancelled adding theme");
		return;
	}
	if (!tui_prompt_line(win, "Accent/Key color", "bold,#5DF,#013", keyc, sizeof(keyc))) {
		snprintf(msg, msglen, "Cancelled adding theme");
		return;
	}
	if (!tui_prompt_line(win, "Line Number color", "#6AF,#013", numc, sizeof(numc))) {
		snprintf(msg, msglen, "Cancelled adding theme");
		return;
	}

	slugify(name, slug, sizeof(slug));
	char *tdir = get_themes_dir();
	if (!lazy_ensure_dir(tdir)) {
		free(tdir);
		snprintf(msg, msglen, "Failed to create themes directory");
		return;
	}

	char *tpath = nmalloc(strlen(tdir) + strlen(slug) + 16);
	sprintf(tpath, "%s/%s.theme", tdir, slug);
	free(tdir);

	FILE *fp = fopen(tpath, "wb");
	free(tpath);
	if (fp == NULL) {
		snprintf(msg, msglen, "Failed to write custom theme file");
		return;
	}

	fprintf(fp, "# lazynano custom theme: %s\n", name);
	fprintf(fp, "editorcolor=%s\n", editor);
	fprintf(fp, "titlecolor=%s\n", titlec);
	fprintf(fp, "numbercolor=%s\n", numc);
	fprintf(fp, "statuscolor=%s\n", titlec);
	fprintf(fp, "keycolor=%s\n", keyc);
	fprintf(fp, "functioncolor=%s\n", editor);
	fprintf(fp, "selectedcolor=bold,#012,#6CF\n");
	fprintf(fp, "errorcolor=bold,#FFF,#B22\n");
	fclose(fp);

	lazy_set_theme_by_name(slug, TRUE);
	lazy_apply_live_session();
	lazy_save_config(NULL, 0);
	snprintf(msg, msglen, "Created & applied theme '%s' -> themes/%s.theme", slug, slug);
}

enum {
	PTAB_PLUGINS = 0,
	PTAB_THEMES,
	PTAB_COUNT
};

static void draw_plugins_ui(WINDOW *win, int tab, size_t sel, size_t scroll,
		const lazy_theme_item *themes, size_t theme_count, const char *status_msg)
{
	int rows, cols, body_rows;
	int body_top = 4;

	wbkgd(win, ' ' | interface_color_pair[EDITOR_CANVAS]);

	getmaxyx(win, rows, cols);
	if (rows < 8 || cols < 30) {
		werase(win);
		mvwaddnstr(win, 0, 0, "lazynano plugins (resize terminal)", cols);
		wrefresh(win);
		return;
	}

	body_rows = rows - body_top - 4;
	if (body_rows < 1)
		body_rows = 1;

	werase(win);

	/* Title bar */
	wattron(win, interface_color_pair[TITLE_BAR] | A_BOLD);
	mvwhline(win, 0, 0, ' ', cols);
	mvwaddnstr(win, 0, 2, "lazynano Plugins & Themes Manager", cols - 4);
	if (cols > 50) {
		const char *hint = "[a] Add  [q/Esc/^S] Close";
		mvwaddnstr(win, 0, cols - (int)strlen(hint) - 2, hint, (int)strlen(hint));
	}
	wattroff(win, interface_color_pair[TITLE_BAR] | A_BOLD);

	/* Tabs */
	const char *tnames[PTAB_COUNT] = { "1:Plugins", "2:Themes" };
	int tx = 2;
	for (int t = 0; t < PTAB_COUNT; t++) {
		int attr = (t == tab) ? (A_REVERSE | A_BOLD) : A_NORMAL;
		wattron(win, attr);
		mvwprintw(win, 2, tx, " %s ", tnames[t]);
		wattroff(win, attr);
		tx += (int)strlen(tnames[t]) + 4;
	}
	mvwhline(win, 3, 0, '-', cols);

	size_t total = (tab == PTAB_PLUGINS) ? plugin_count : theme_count;
	const char *active_theme = lazy_get_active_theme_name();

	for (int r = 0; r < body_rows; r++) {
		size_t idx = scroll + (size_t)r;
		if (idx >= total)
			break;

		bool is_sel = (idx == sel);
		int y = body_top + r;
		char linebuf[256];

		if (is_sel)
			wattron(win, A_REVERSE);
		mvwhline(win, y, 1, ' ', cols - 2);

		if (tab == PTAB_PLUGINS) {
			const lazy_plugin *p = &plugins[idx];
			if (cols < 56) {
				snprintf(linebuf, sizeof(linebuf), "[%c] %-17.17s %-6.6s %s",
						p->enabled ? 'x' : ' ',
						p->name,
						p->key[0] ? p->key : plugin_type_str(p->type),
						p->desc);
			} else {
				snprintf(linebuf, sizeof(linebuf), "[%c] %-18s [%-9s] %-4s %s",
						p->enabled ? 'x' : ' ',
						p->name,
						plugin_type_str(p->type),
						p->key[0] ? p->key : "-",
						p->desc);
			}
		} else {
			bool is_active = (strcasecmp(themes[idx].name, active_theme) == 0);
			int lw = cols - 15;
			if (lw < 12)
				lw = 12;
			if (lw > 56)
				lw = 56;
			snprintf(linebuf, sizeof(linebuf), "%c %-*.*s %s",
					is_active ? '*' : ' ',
					lw, lw,
					themes[idx].label,
					is_active ? "[ACTIVE]" : "");
		}
		mvwaddnstr(win, y, 2, linebuf, cols - 4);

		if (is_sel)
			wattroff(win, A_REVERSE);
	}

	/* Live swatch preview row above footer on Themes tab */
	if (tab == PTAB_THEMES && rows > 10) {
		int py = rows - 4;
		mvwhline(win, py, 0, ' ', cols);
		wattron(win, interface_color_pair[LINE_NUMBER]);
		mvwaddnstr(win, py, 2, " 42 ", 4);
		wattroff(win, interface_color_pair[LINE_NUMBER]);
		wattron(win, interface_color_pair[KEY_COMBO]);
		waddstr(win, "const ");
		wattroff(win, interface_color_pair[KEY_COMBO]);
		waddstr(win, "theme = ");
		wattron(win, interface_color_pair[SELECTED_TEXT]);
		wprintw(win, "\"%s\"", active_theme);
		wattroff(win, interface_color_pair[SELECTED_TEXT]);
		waddstr(win, ";");
	}

	mvwhline(win, rows - 3, 0, '-', cols);

	wattron(win, interface_color_pair[STATUS_BAR]);
	mvwhline(win, rows - 2, 0, ' ', cols);
	mvwaddnstr(win, rows - 2, 2,
			(status_msg && status_msg[0]) ? status_msg :
			(tab == PTAB_PLUGINS ?
			 "Space: Enable/Disable | Enter: Run Now | a: Add Plugin | d: Delete | Tab: Themes" :
			 "Enter/Space: Apply & Save Theme | a: Create Custom Theme | d: Delete | Tab: Plugins"),
			cols - 4);
	wattroff(win, interface_color_pair[STATUS_BAR]);

	mvwaddnstr(win, rows - 1, 2,
			"Tab/1-2: Switch | Up/Down: Move | a: Add New | q/Esc/^S: Close",
			cols - 4);

	wrefresh(win);
}

/* Interactive Plugins & Themes Manager (^S in editor or `lazynano --plugins`). */
void do_lazy_plugins(void)
{
	WINDOW *pwin;
	lazy_theme_item themes[LAZY_THEME_BUILTIN_COUNT + MAX_CUSTOM_THEMES];
	size_t theme_count;
	int tab = PTAB_PLUGINS;
	size_t sel = 0, scroll = 0;
	char status_msg[256] = "";
	char post_msg[256] = "";
	bool running = TRUE;

	if (!plugins_loaded)
		lazy_plugins_init();

	theme_count = collect_all_themes(themes, sizeof(themes) / sizeof(themes[0]));

	pwin = newwin(LINES, COLS, 0, 0);
	if (pwin == NULL)
		return;

	keypad(pwin, TRUE);
	curs_set(0);

	while (running) {
		int rows, cols, body_rows;
		size_t total = (tab == PTAB_PLUGINS) ? plugin_count : theme_count;

		getmaxyx(pwin, rows, cols);
		(void)cols;
		body_rows = rows - 8;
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

		draw_plugins_ui(pwin, tab, sel, scroll, themes, theme_count, status_msg);

		wtimeout(pwin, -1);
		int ch = waiting_keycodes() ? get_input(NULL) : wgetch(pwin);

		if (ch == KEY_RESIZE || ch == THE_WINDOW_RESIZED) {
			wresize(pwin, LINES, COLS);
			continue;
		}
		if (ch == ESC_CODE) {
			int next = waiting_keycodes() ? get_input(NULL) : ERR;
			if (next == ERR) {
				wtimeout(pwin, 25);
				next = wgetch(pwin);
				wtimeout(pwin, -1);
			}
			if (next == ERR) {
				running = FALSE;
				continue;
			}
			continue;
		}

		status_msg[0] = '\0';

		if (ch == 'q' || ch == 'Q' || ch == 0x13 /* ^S */ || ch == 0x18 /* ^X */) {
			running = FALSE;
		} else if (ch == '\t' || ch == KEY_LEFT || ch == KEY_RIGHT || ch == 'h' || ch == 'l') {
			tab = (tab + 1) % PTAB_COUNT;
			sel = 0;
			scroll = 0;
		} else if (ch == '1' || ch == '2') {
			tab = ch - '1';
			sel = 0;
			scroll = 0;
		} else if (ch == KEY_UP || ch == 'k') {
			if (total > 0)
				sel = (sel == 0) ? total - 1 : sel - 1;
		} else if (ch == KEY_DOWN || ch == 'j') {
			if (total > 0)
				sel = (sel + 1) % total;
		} else if (ch == 'a' || ch == 'A') {
			if (tab == PTAB_PLUGINS) {
				tui_add_plugin(pwin, status_msg, sizeof(status_msg));
			} else {
				tui_add_theme(pwin, status_msg, sizeof(status_msg));
				theme_count = collect_all_themes(themes, sizeof(themes) / sizeof(themes[0]));
			}
		} else if (ch == 'd' || ch == 'D') {
			if (tab == PTAB_PLUGINS && sel < plugin_count) {
				if (plugins[sel].builtin) {
					snprintf(status_msg, sizeof(status_msg), "Built-in plugin cannot be deleted (use Space to disable)");
				} else {
					char *dir = get_plugins_dir();
					char *path = nmalloc(strlen(dir) + strlen(plugins[sel].id) + 16);
					sprintf(path, "%s/%s.plugin", dir, plugins[sel].id);
					unlink(path);
					free(path);
					free(dir);
					snprintf(status_msg, sizeof(status_msg), "Deleted plugin '%s'", plugins[sel].name);
					for (size_t k = sel; k + 1 < plugin_count; k++)
						plugins[k] = plugins[k + 1];
					plugin_count--;
					lazy_apply_live_session();
				}
			} else if (tab == PTAB_THEMES && sel < theme_count) {
				if (!themes[sel].custom) {
					snprintf(status_msg, sizeof(status_msg), "Built-in themes cannot be deleted");
				} else {
					char *tdir = get_themes_dir();
					char *tpath = nmalloc(strlen(tdir) + strlen(themes[sel].name) + 16);
					sprintf(tpath, "%s/%s.theme", tdir, themes[sel].name);
					unlink(tpath);
					free(tpath);
					free(tdir);
					if (strcasecmp(lazy_custom_theme_name, themes[sel].name) == 0) {
						lazy_set_theme_by_name("default", TRUE);
						lazy_apply_live_session();
						lazy_save_config(NULL, 0);
					}
					snprintf(status_msg, sizeof(status_msg), "Deleted custom theme '%s'", themes[sel].name);
					theme_count = collect_all_themes(themes, sizeof(themes) / sizeof(themes[0]));
				}
			}
		} else if (ch == ' ') {
			if (tab == PTAB_PLUGINS && sel < plugin_count) {
				plugins[sel].enabled = !plugins[sel].enabled;
				save_plugin_file(&plugins[sel]);
				if (plugins[sel].enabled && plugins[sel].type == PLUG_RC)
					apply_rc_plugin_line(plugins[sel].exec_cmd);
				lazy_apply_live_session();
				snprintf(status_msg, sizeof(status_msg), "Plugin '%s': %s",
						plugins[sel].name, plugins[sel].enabled ? "ENABLED" : "DISABLED");
			} else if (tab == PTAB_THEMES && sel < theme_count) {
				if (lazy_set_theme_by_name(themes[sel].name, TRUE)) {
					lazy_apply_live_session();
					lazy_save_config(NULL, 0);
					snprintf(status_msg, sizeof(status_msg), "Theme applied & saved: %s", themes[sel].name);
				}
			}
		} else if (ch == '\r' || ch == '\n' || ch == KEY_ENTER) {
			if (tab == PTAB_PLUGINS && sel < plugin_count) {
				if (lazy_plugins_only) {
					plugins[sel].enabled = !plugins[sel].enabled;
					save_plugin_file(&plugins[sel]);
					snprintf(status_msg, sizeof(status_msg), "Plugin '%s': %s",
							plugins[sel].name, plugins[sel].enabled ? "ENABLED" : "DISABLED");
				} else {
					run_plugin_by_index(sel, post_msg, sizeof(post_msg));
					running = FALSE;
				}
			} else if (tab == PTAB_THEMES && sel < theme_count) {
				if (lazy_set_theme_by_name(themes[sel].name, TRUE)) {
					lazy_apply_live_session();
					lazy_save_config(NULL, 0);
					snprintf(status_msg, sizeof(status_msg), "Theme applied & saved: %s", themes[sel].name);
				}
			}
		}
	}

	delwin(pwin);
	if (!lazy_plugins_only) {
		touchwin(stdscr);
		wnoutrefresh(stdscr);
		window_init();
		draw_all_subwindows();
		refresh_needed = TRUE;
		if (post_msg[0]) {
			statusline(REMARK, "%s", post_msg);
			set_blankdelay_to_one();
		}
	}
}
