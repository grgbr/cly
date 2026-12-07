#ifndef _CLY_H
#define _CLY_H

#include "shell.h"
#include "expr.h"
#include "dir.h"
#include "work.h"
#include <stdbool.h>
#include <sysrepo.h>

/******************************************************************************
 * Cly style handling.
 ******************************************************************************/

#define CLY_RESET_COLOR        "\033[0m"
#define CLY_BOLD_COLOR         "\033[1m"
#define CLY_HALFBRIGHT_COLOR   "\033[2m"
#define CLY_ITALIC_COLOR       "\033[3m"
#define CLY_UNDERLINE_COLOR    "\033[4m"
#define CLY_BLINK_COLOR        "\033[5m"
#define CLY_REVERSE_COLOR      "\033[7m"

/* Standard colors */
#define CLY_BLACK_COLOR        "\033[30m"
#define CLY_RED_COLOR          "\033[31m"
#define CLY_GREEN_COLOR        "\033[32m"
#define CLY_BROWN_COLOR        "\033[33m"
#define CLY_BLUE_COLOR         "\033[34m"
#define CLY_MAGENTA_COLOR      "\033[35m"
#define CLY_CYAN_COLOR         "\033[36m"
#define CLY_GRAY_COLOR         "\033[37m"

/* Bold variants */
#define CLY_DARK_GRAY_COLOR    "\033[1;30m"
#define CLY_BOLD_RED_COLOR     "\033[1;31m"
#define CLY_BOLD_GREEN_COLOR   "\033[1;32m"
#define CLY_BOLD_YELLOW_COLOR  "\033[1;33m"
#define CLY_BOLD_BLUE_COLOR    "\033[1;34m"
#define CLY_BOLD_MAGENTA_COLOR "\033[1;35m"
#define CLY_BOLD_CYAN_COLOR    "\033[1;36m"

#define CLY_WHITE_COLOR        "\033[1;37m"

enum cly_style_kind {
	CLY_LABEL_STYLE_KIND = 0,
	CLY_VALUE_STYLE_KIND,
	CLY_KEY_STYLE_KIND,
	CLY_DEFAULT_STYLE_KIND,
	CLY_ERROR_STYLE_KIND,
	CLY_STYLE_KIND_NR
};

static inline const char *
cly_style_get_color(const char * const * style, enum cly_style_kind kind)
{
	cly_assert(kind >= 0);
	cly_assert(kind < CLY_STYLE_KIND_NR);

	if (style) {
		cly_assert(!style[kind] || style[kind][0] != '\0');
		return style[kind];
	}
	else
		return NULL;
}

/******************************************************************************
 * Global Cly context
 ******************************************************************************/

/*
 * The number of differed work MUST be large enough to support, at least, a
 * full block of expressions !
 */
#define CLY_WORK_NR (128U)
#if CLY_WORK_NR < CLY_EXPR_BLK_MAX
#undef CLY_WORK_NR
#define CLY_WORK_NR CLY_EXPR_BLK_MAX
#endif /* CLY_WORK_NR < CLY_EXPR_BLK_MAX */

enum cly_edit_state {
	CLY_NONE_EDIT_STAT  = 0,
	CLY_CLEAN_EDIT_STAT,
	CLY_DIRTY_EDIT_STAT,
	CLY_EDIT_STAT_NR,
};

struct cly_context {
	sr_conn_ctx_t *        conn;
	sr_session_ctx_t *     oper_sess;
	enum cly_edit_state    edit;
	sr_session_ctx_t *     cand_sess;
	const struct ly_ctx *  lyctx;
	unsigned int           wkcnt;
	struct cly_work *      wkq[CLY_WORK_NR];
	struct cly_dir         root;
	const struct cly_dir * cwd;
	bool                   isatty;
	const char *           term;
	bool                   colored;
	const char * const *   style;
};

#define CLY_TERM_SIZE_MAX (128U)

#define cly_assert_context(_ctx) \
	cly_assert(_ctx); \
	cly_assert((_ctx)->conn); \
	cly_assert((_ctx)->oper_sess); \
	cly_assert((_ctx)->edit >= 0); \
	cly_assert((_ctx)->edit < CLY_EDIT_STAT_NR); \
	cly_assert((_ctx)->lyctx); \
	cly_dir_assert(&(_ctx)->root); \
	cly_dir_assert((_ctx)->cwd); \
	cly_assert((_ctx)->term); \
	cly_assert((_ctx)->term[0]); \
	cly_assert(strnlen((_ctx)->term, CLY_TERM_SIZE_MAX) < CLY_TERM_SIZE_MAX)

static inline __cly_nonull(1) __warn_result
const char *
cly_term(const struct cly_context * context)
{
	cly_assert_context(context);

	return context->term;
}

extern unsigned int
cly_term_cols(const struct cly_context * context)
	__cly_nonull(1) __warn_result;

static inline __cly_nonull(1) __warn_result
bool
cly_has_colors(const struct cly_context * context)
{
	cly_assert_context(context);

	return context->colored;
}

static inline __cly_nonull(1) __warn_result
const char * const *
cly_get_style(const struct cly_context * context)
{
	cly_assert_context(context);

	return context->style;
}

static inline __cly_nonull(1) __warn_result
const struct cly_dir *
cly_cwd(const struct cly_context * context)
{
	cly_assert_context(context);

	return context->cwd;
}

static inline __cly_nonull(1) __warn_result
bool
cly_edit_ison(const struct cly_context * context)
{
	cly_assert_context(context);

	return context->edit != CLY_NONE_EDIT_STAT;
}

static inline __cly_nonull(1) __warn_result
bool
cly_edit_isdirty(const struct cly_context * context)
{
	cly_assert_context(context);

	return context->edit == CLY_DIRTY_EDIT_STAT;
}

static inline sr_session_ctx_t *
cly_oper_session(const struct cly_context * context)
{
	cly_assert_context(context);

	return context->oper_sess;
}

static inline sr_session_ctx_t *
cly_cand_session(struct cly_context * context)
{
	cly_assert_context(context);

	return context->cand_sess;
}

static inline sr_session_ctx_t *
cly_config_session(const struct cly_context * context)
{
	cly_assert_context(context);

	return cly_edit_ison(context) ? context->cand_sess : context->oper_sess;
}

extern void
cly_chdir(struct cly_context * context, const struct cly_dir * directory);

extern int
cly_begin_edit(struct cly_context * context, const struct cly_cmd * command);

extern void
cly_alter_edit(struct cly_context * context);

extern int
cly_commit_edit(struct cly_context * context, const struct cly_cmd * command);

extern int
cly_discard_edit(struct cly_context * context, const struct cly_cmd * command);

extern int
cly_end_edit(struct cly_context * context, const struct cly_cmd * command);

static inline int
cly_sched_work(struct cly_context * context, struct cly_work * work)
{
	cly_assert_context(context);
	cly_assert_work(work);

	if (context->wkcnt >= CLY_WORK_NR)
		return -EBUSY;

	context->wkq[context->wkcnt++] = work;

	return 0;
}

/******************************************************************************
 * Signal handling.
 ******************************************************************************/

#include <utils/signal.h>

extern sig_atomic_t cly_ending;
extern sigset_t     cly_child_sigmask;
extern sigset_t     cly_child_defsigs;

/* Tell wether cly has been requested to shutdown or not. */
static inline
bool
cly_isending(void)
{
	return !!cly_ending;
}

/*
 * Disable / block signals that may interfere with the pager child processs
 * pawning logic.
 */
static inline __cly_nonull(1)
void
cly_block_child_sigs(sigset_t * old)
{
	cly_assert(old);

	usig_procmask(SIG_SETMASK, &cly_child_sigmask, old);
}

/*
 * Restore blocked signals given as `old' argument.
 */
static inline __cly_nonull(1)
void
cly_unblock_child_sigs(const sigset_t * old)
{
	cly_assert(old);

	usig_procmask(SIG_SETMASK, old, NULL);
}

/*
 * Setup pager child process signals to default disposition.
 * Call this just before pager process execve(2) so that signals ignored by cly
 * may be restored to default disposition for pager child process.
 */
static inline void
cly_restore_child_defsigs(void)
{
	usig_default_set(&cly_child_defsigs);
}

#endif /* _CLY_H */
