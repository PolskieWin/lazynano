/**************************************************************************
 *   lazysyntax.c  --  On-demand lazy syntax loader for lazynano.         *
 *                                                                        *
 *   Copyright (C) 2026 lazynano contributors                             *
 *   Licensed under the GNU General Public License, version 3 or later.   *
 **************************************************************************/

#include "prototypes.h"

#ifdef ENABLE_COLOR

#include <ctype.h>
#include <errno.h>
#include <glob.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

typedef struct lazy_str_node {
	char *value;
	struct lazy_str_node *next;
} lazy_str_node;

static lazy_str_node *lazy_inc_head = NULL;
static lazy_str_node *lazy_inc_tail = NULL;
static lazy_str_node *lazy_loaded_head = NULL;
static bool lazy_all_loaded = FALSE;

size_t lazy_syntax_files_loaded = 0;

static bool lazy_is_loaded(const char *path)
{
	for (lazy_str_node *n = lazy_loaded_head; n != NULL; n = n->next)
		if (strcmp(n->value, path) == 0)
			return TRUE;
	return FALSE;
}

void lazy_mark_syntax_loaded(const char *path)
{
	if (path == NULL || lazy_is_loaded(path))
		return;

	lazy_str_node *n = nmalloc(sizeof(lazy_str_node));
	n->value = copy_of(path);
	n->next = lazy_loaded_head;
	lazy_loaded_head = n;
	lazy_syntax_files_loaded++;
}

void lazy_record_include(const char *pattern)
{
	char *expanded;
	lazy_str_node *n;

	if (pattern == NULL || *pattern == '\0')
		return;

	expanded = expand_leading_tilde(pattern);
	n = nmalloc(sizeof(lazy_str_node));
	n->value = expanded;
	n->next = NULL;

	if (lazy_inc_tail)
		lazy_inc_tail->next = n;
	else
		lazy_inc_head = n;
	lazy_inc_tail = n;
	lazy_all_loaded = FALSE;
}

bool lazy_has_pending_includes(void)
{
	return (!lazy_all_loaded && lazy_inc_head != NULL);
}

static bool lazy_probe_stem(const char *stem)
{
	bool loaded_any = FALSE;

	if (stem == NULL || *stem == '\0')
		return FALSE;

	for (lazy_str_node *inc = lazy_inc_head; inc != NULL; inc = inc->next) {
		const char *pat = inc->value;
		const char *slash = strrchr(pat, '/');
		size_t dirlen;
		char *candidate;

		/* If pattern itself has no glob wildcards, only match if basename matches. */
		if (strpbrk(pat, "*?[") == NULL) {
			const char *base = slash ? slash + 1 : pat;
			size_t slen = strlen(stem);

			if (strncmp(base, stem, slen) == 0 &&
					(base[slen] == '\0' || strcmp(base + slen, ".nanorc") == 0)) {
				if (!lazy_is_loaded(pat) && access(pat, R_OK) == 0) {
					lazy_mark_syntax_loaded(pat);
					parse_one_include((char *)pat, NULL);
					loaded_any = TRUE;
				}
			}
			continue;
		}

		dirlen = slash ? (size_t)(slash - pat + 1) : 0;
		candidate = nmalloc(dirlen + strlen(stem) + 16);
		if (dirlen > 0)
			memcpy(candidate, pat, dirlen);
		sprintf(candidate + dirlen, "%s.nanorc", stem);

		if (access(candidate, R_OK) == 0) {
			if (!lazy_is_loaded(candidate)) {
				lazy_mark_syntax_loaded(candidate);
				parse_one_include(candidate, NULL);
			}
			loaded_any = TRUE;
		}
		free(candidate);
	}

	return loaded_any;
}

static const char *lazy_stem_for_filename(const char *filename)
{
	static const struct {
		const char *ext;
		const char *stem;
	} ext_map[] = {
		{"c", "c"}, {"h", "c"}, {"cc", "c"}, {"cpp", "c"}, {"cxx", "c"},
		{"hh", "c"}, {"hpp", "c"}, {"hxx", "c"},
		{"py", "python"}, {"pyw", "python"}, {"pyi", "python"},
		{"sh", "sh"}, {"bash", "sh"}, {"zsh", "sh"}, {"ksh", "sh"},
		{"ash", "sh"}, {"dash", "sh"},
		{"js", "javascript"}, {"mjs", "javascript"}, {"cjs", "javascript"},
		{"jsx", "javascript"}, {"ts", "javascript"}, {"tsx", "javascript"},
		{"json", "json"}, {"jsonc", "json"},
		{"md", "markdown"}, {"markdown", "markdown"}, {"mkd", "markdown"},
		{"go", "go"},
		{"rs", "rust"},
		{"html", "html"}, {"htm", "html"}, {"xhtml", "html"},
		{"css", "css"}, {"scss", "css"}, {"less", "css"},
		{"java", "java"},
		{"xml", "xml"}, {"svg", "xml"}, {"xsl", "xml"}, {"plist", "xml"},
		{"yaml", "yaml"}, {"yml", "yaml"},
		{"sql", "sql"},
		{"lua", "lua"},
		{"rb", "ruby"}, {"rake", "ruby"}, {"gemspec", "ruby"},
		{"php", "php"}, {"phtml", "php"},
		{"pl", "perl"}, {"pm", "perl"},
		{"awk", "awk"},
		{"s", "asm"}, {"asm", "asm"},
		{"patch", "patch"}, {"diff", "patch"},
		{"tex", "tex"}, {"ltx", "tex"}, {"sty", "tex"}, {"cls", "tex"},
		{"toml", "ini"}, {"ini", "ini"}, {"cfg", "ini"}, {"conf", "ini"},
		{"nanorc", "nanorc"}, {"lazynanorc", "nanorc"},
		{"cmake", "cmake"},
		{"scm", "guile"},
		{"el", "elisp"},
		{"tcl", "tcl"},
		{"po", "po"}, {"pot", "po"},
		{"texi", "texinfo"}, {"texinfo", "texinfo"},
		{"m4", "autoconf"},
		{"nft", "nftables"},
		{"eml", "email"},
		{"groff", "groff"}, {"roff", "groff"}, {"man", "groff"},
		{NULL, NULL}
	};

	const char *base, *dot;

	if (filename == NULL || *filename == '\0')
		return NULL;

	base = tail(filename);

	if (strcmp(base, "Makefile") == 0 || strcmp(base, "makefile") == 0 ||
			strcmp(base, "GNUmakefile") == 0)
		return "makefile";
	if (strcmp(base, "CMakeLists.txt") == 0)
		return "cmake";
	if (strcmp(base, "ChangeLog") == 0)
		return "changelog";
	if (strcmp(base, "configure.ac") == 0 || strcmp(base, "configure.in") == 0)
		return "autoconf";
	if (strcmp(base, "nanorc") == 0 || strcmp(base, ".nanorc") == 0 ||
			strcmp(base, "lazynanorc") == 0 || strcmp(base, ".lazynanorc") == 0)
		return "nanorc";
	if (strcmp(base, ".bashrc") == 0 || strcmp(base, ".profile") == 0 ||
			strcmp(base, ".bash_profile") == 0 || strcmp(base, ".zshrc") == 0)
		return "sh";

	dot = strrchr(base, '.');
	if (dot == NULL || dot[1] == '\0')
		return NULL;
	dot++;

	for (size_t i = 0; ext_map[i].ext != NULL; i++) {
		if (strcasecmp(dot, ext_map[i].ext) == 0)
			return ext_map[i].stem;
	}

	return NULL;
}

bool lazy_try_syntax_by_name(const char *name)
{
	if (name == NULL || *name == '\0')
		return FALSE;

	for (syntaxtype *s = syntaxes; s != NULL; s = s->next)
		if (strcmp(s->name, name) == 0)
			return TRUE;

	return lazy_probe_stem(name);
}

bool lazy_is_plain_text_filename(const char *filename)
{
	const char *base, *dot;

	if (filename == NULL || *filename == '\0')
		return FALSE;

	base = tail(filename);
	if (strcmp(base, "CMakeLists.txt") == 0)
		return FALSE;

	dot = strrchr(base, '.');
	if (dot == NULL || dot[1] == '\0')
		return FALSE;
	dot++;

	return (strcasecmp(dot, "txt") == 0 || strcasecmp(dot, "log") == 0 ||
			strcasecmp(dot, "out") == 0 || strcasecmp(dot, "csv") == 0 ||
			strcasecmp(dot, "tsv") == 0);
}

bool lazy_try_direct_syntax(const char *filename)
{
	const char *stem = lazy_stem_for_filename(filename);

	if (stem == NULL)
		return FALSE;

	return lazy_probe_stem(stem);
}

void lazy_load_all_includes(void)
{
	if (lazy_all_loaded)
		return;

	lazy_all_loaded = TRUE;

	for (lazy_str_node *inc = lazy_inc_head; inc != NULL; inc = inc->next) {
		glob_t files;
		int result = glob(inc->value, GLOB_ERR | GLOB_NOCHECK, NULL, &files);

		if (result == 0) {
			for (size_t i = 0; i < files.gl_pathc; i++) {
				char *path = files.gl_pathv[i];
				if (!lazy_is_loaded(path)) {
					lazy_mark_syntax_loaded(path);
					parse_one_include(path, NULL);
				}
			}
		} else if (result != GLOB_NOMATCH)
			jot_error(N_("Error expanding %s: %s"), inc->value, strerror(errno));

		globfree(&files);
	}
}

#endif /* ENABLE_COLOR */
