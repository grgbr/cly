#include "cly.h"
#include "build.h"
#include "list.h"
#include "cd.h"
#include "pwd.h"
#include "find.h"
#include "xpath.h"
#include "schema.h"
#include "edit.h"
#include "commit.h"
#include "discard.h"
#include "exit.h"
#include "quit.h"
#include "display.h"
#include <srutils/srepo/data.h>
#include <term.h>
#include <getopt.h>
#include <sysexits.h>

/******************************************************************************
 * Utilities
 ******************************************************************************/

enum cly_color_setting {
	CLY_ON_CLR_SET  = 0,
	CLY_OFF_CLR_SET,
	CLY_CLR_SET_NR,
};

/*
 * Note that by default, readline(3) installs its own SIGWINCH signal handler.
 * No need to handle this ourself unless we configure readline(3) otherwise.
 * See section 2.5 "Readline Signal Handling" of readline user manual for more
 * informations.
 */
unsigned int
cly_term_cols(const struct cly_context * context)
{
	cly_assert_context(context);

	if (context->isatty) {
		int cols;

		rl_get_screen_size(NULL, &cols);
		cly_assert(cols > 0);

		return cols;
	}
	else
		return 0;
}

/*
 * Probe terminal for color support using low-level curses(3) API.
 * See terminfo(3NCURSES) man page for more infos.
 */
static bool
cly_term_has_colors(void)
{
	int ret = -1;

	if (setupterm(NULL, STDOUT_FILENO, &ret) || (ret != 1)) {
		cly_warn("cannot setup terminal");
		cly_talk("cannot setup terminal: color support disabled");
		return false;
	}

	ret = tigetnum("colors");
	cly_assert(ret >= -1);
	del_curterm(cur_term);

	if (ret <= 1) {
		cly_info("terminal has no color support");
		return false;
	}

	return true;
}

static void
cly_term_setup(struct cly_context *   context,
               bool                   isatty,
               enum cly_color_setting color)
{
	cly_assert(context);
	cly_assert(color >= 0);
	cly_assert(color <= CLY_CLR_SET_NR);

	const char * term;

	context->isatty = isatty;

#define CLY_TERM_DFLT_TYPE "vt100"
	term = secure_getenv("TERM");
	if (!term ||
	    (term[0] == '\0') ||
	    (strnlen(term, CLY_TERM_SIZE_MAX) == CLY_TERM_SIZE_MAX)) {
		if (setenv("TERM", CLY_TERM_DFLT_TYPE, 1)) {
			cly_assert(errno != ENOMEM);
			cly_abort();
		}

		context->term = CLY_TERM_DFLT_TYPE;
	}
	else
		context->term = term;

	switch (color) {
	case CLY_ON_CLR_SET:
		context->colored = true;
		break;

	case CLY_OFF_CLR_SET:
		context->colored = false;
		break;

	case CLY_CLR_SET_NR:
		context->colored = cly_term_has_colors();
		break;

	default:
		cly_assert(0);
	}
}

/******************************************************************************
 * Work handling
 ******************************************************************************/

static void
cly_release_workq(struct cly_context * context)
{
	cly_assert_context(context);

	unsigned int w;

	for (w = 0; w < context->wkcnt; w++)
		cly_destroy_work(context->wkq[w]);

	context->wkcnt = 0;
}

static int
cly_exec_workq(struct cly_context * context)
{
	cly_assert_context(context);

	unsigned int w;
	int          ret;

	for (w = 0, ret = 0; (w < context->wkcnt) && !ret; w++) {
		struct cly_work * wk = context->wkq[w];

		ret = wk->ops->exec(wk, context);
	}

	cly_release_workq(context);

	return ret;
}

/******************************************************************************
 * Overall cly context handling
 ******************************************************************************/

void
cly_chdir(struct cly_context * context, const struct cly_dir * directory)
{
	cly_assert_context(context);
	cly_dir_assert(directory);

	if (cly_isinteract) {
		char *  path;
		ssize_t len __unused;

		path = cly_malloc(CLY_PATH_MAX);
		cly_assert(path);
		len = cly_dir_mkabs(directory, path,  CLY_PATH_MAX);
		cly_assert(len > 0);

		cly_shell_set_prompt(path);

		cly_free(path);
	}

	context->cwd = directory;
}

static
int
cly_commit_cand_dstore(struct cly_context *   context,
                       const struct cly_cmd * command)
{
	cly_assert_context(context);
	cly_assert(context->edit == CLY_DIRTY_EDIT_STAT);
	cly_assert(context->cand_sess);
	cly_assert(!srepo_has_changes(context->cand_sess));
	cly_cmd_assert(command);

	sr_error_t err;

	err = srepo_validate(context->cand_sess, NULL);
	if (err != SR_ERR_OK) {
		cly_cmd_talk(command,
		             "cannot commit editions: invalid content: %s",
		             sr_strerror(err));
		return -EINVAL;
	}

	srepo_switch_dstore(context->cand_sess, SR_DS_RUNNING);
	err = srepo_copy_config(context->cand_sess, NULL, SR_DS_CANDIDATE);
	srepo_switch_dstore(context->cand_sess, SR_DS_CANDIDATE);
	if (err == SR_ERR_OK) {
		context->edit = CLY_CLEAN_EDIT_STAT;
		if (cly_isinteract)
			cly_shell_update_prompt_suffix('$');
		return 0;
	}

	cly_cmd_talk(command, "cannot commit editions: %s", sr_strerror(err));

	return -EPERM;
}

static
int
cly_discard_cand_dstore(struct cly_context *   context,
                        const struct cly_cmd * command)
{
	cly_assert_context(context);
	cly_assert(context->edit == CLY_DIRTY_EDIT_STAT);
	cly_assert(context->cand_sess);
	cly_assert(!srepo_has_changes(context->cand_sess));
	cly_cmd_assert(command);

	sr_error_t err;

	err = srepo_copy_config(context->cand_sess, NULL, SR_DS_RUNNING);
	if (err == SR_ERR_OK) {
		context->edit = CLY_CLEAN_EDIT_STAT;
		if (cly_isinteract)
			cly_shell_update_prompt_suffix('$');
		return 0;
	}

	cly_cmd_talk(command, "cannot discard editions: %s", sr_strerror(err));

	return -EPERM;
}

static
int
cly_open_cand_dstore(struct cly_context *   context,
                     const struct cly_cmd * command)
{
	cly_assert_context(context);
	cly_assert(context->edit == CLY_NONE_EDIT_STAT);
	cly_cmd_assert(command);

	sr_error_t err;
	int        ret = -EPERM;

#warning sr_lock() candidate store

	err = srepo_session_start(context->conn,
	                          SR_DS_CANDIDATE,
	                          &context->cand_sess);
	if (err != SR_ERR_OK)
		goto err;

	err = srepo_copy_config(context->cand_sess, NULL, SR_DS_RUNNING);
	if (err == SR_ERR_OK) {
		context->edit = CLY_CLEAN_EDIT_STAT;
		if (cly_isinteract)
			cly_shell_update_prompt_suffix('$');
		return 0;
	}

	err = srepo_session_stop(context->cand_sess);
	if (err != SR_ERR_OK)
		ret = -ESHUTDOWN;

err:
	cly_cmd_talk(command, "cannot begin edition: %s", sr_strerror(err));

	return ret;
}

static
int
cly_close_cand_dstore(struct cly_context *   context,
                      const struct cly_cmd * command)
{
	cly_assert_context(context);
	cly_assert(context->edit == CLY_CLEAN_EDIT_STAT);
	cly_assert(context->cand_sess);
	cly_assert(!srepo_has_changes(context->cand_sess));
	cly_cmd_assert(command);

	sr_error_t err;

	err = srepo_session_stop(context->cand_sess);
	if (err != SR_ERR_OK)
		goto err;

	context->edit = CLY_NONE_EDIT_STAT;
	if (cly_isinteract)
		cly_shell_update_prompt_suffix('>');

	return 0;

err:
	cly_cmd_talk(command, "cannot exit edition: %s", sr_strerror(err));

	return -ESHUTDOWN;
}

int
cly_begin_edit(struct cly_context * context, const struct cly_cmd * command)
{
	cly_assert_context(context);

	switch (context->edit) {
	case CLY_NONE_EDIT_STAT:
		return cly_open_cand_dstore(context, command);

	case CLY_CLEAN_EDIT_STAT:
	case CLY_DIRTY_EDIT_STAT:
		cly_cmd_talk(command, "edition already ongoing");
		return 0;

	default:
		cly_assert(0);
		return -ENOTSUP;
	}
}

void
cly_alter_edit(struct cly_context * context)
{
	cly_assert_context(context);

	switch (context->edit) {
	case CLY_CLEAN_EDIT_STAT:
		cly_assert(context->cand_sess);
		context->edit = CLY_DIRTY_EDIT_STAT;
		if (cly_isinteract)
			cly_shell_update_prompt_suffix('#');
		return;

	case CLY_DIRTY_EDIT_STAT:
		cly_assert(context->cand_sess);
		return;

	case CLY_NONE_EDIT_STAT:
	default:
		cly_assert(0);
	}
}

int
cly_commit_edit(struct cly_context * context, const struct cly_cmd * command)
{
	cly_assert_context(context);

	switch (context->edit) {
	case CLY_NONE_EDIT_STAT:
		cly_cmd_talk(command, "no ongoing edition");
		return 0;

	case CLY_CLEAN_EDIT_STAT:
		cly_assert(context->cand_sess);
		cly_cmd_talk(command, "no edition to commit");
		return 0;

	case CLY_DIRTY_EDIT_STAT:
		return cly_commit_cand_dstore(context, command);

	default:
		cly_assert(0);
		return -ENOTSUP;
	}
}

int
cly_discard_edit(struct cly_context * context, const struct cly_cmd * command)
{
	cly_assert_context(context);

	switch (context->edit) {
	case CLY_NONE_EDIT_STAT:
		cly_cmd_talk(command, "no ongoing edition");
		return 0;

	case CLY_CLEAN_EDIT_STAT:
		cly_assert(context->cand_sess);
		cly_cmd_talk(command, "no edition to discard");
		return 0;

	case CLY_DIRTY_EDIT_STAT:
		return cly_discard_cand_dstore(context, command);

	default:
		cly_assert(0);
		return -ENOTSUP;
	}
}

int
cly_end_edit(struct cly_context * context, const struct cly_cmd * command)
{
	cly_assert_context(context);

	switch (context->edit) {
	case CLY_NONE_EDIT_STAT:
		cly_cmd_talk(command, "no ongoing edition");
		return 0;

	case CLY_CLEAN_EDIT_STAT:
		return cly_close_cand_dstore(context, command);

	case CLY_DIRTY_EDIT_STAT:
		cly_cmd_talk(command,
		             "cannot exit edition: uncommited changes left");
		return -EPERM;

	default:
		cly_assert(0);
		return -ENOTSUP;
	}
}

static int
cly_parse(struct cly_context * context, int argc, const char * const argv[])
{
	cly_assert_context(context);
	cly_assert_args(argc, argv);

	int ret;

	ret = cly_dir_parse_cmd(context->cwd, context, argc, argv);
	if (!ret && (context->cwd != &context->root))
		ret = cly_dir_parse_cmd(&context->root, context, argc, argv);

	if (ret == argc)
		return 0;

	if (!ret) {
		cly_talk("'%s': no such command", argv[0]);
		return -EINVAL;
	}

	cly_assert(ret < 0);

	return ret;
}

static int
cly_parse_expr_blk(struct cly_context *        context,
                   const struct cly_expr_blk * expr_block)
{
	cly_assert_context(context);
	cly_assert(expr_block);

	const struct cly_expr * expr;

	cly_expr_blk_foreach(expr_block, expr) {
		int ret;

		ret = cly_parse(context,
		                cly_expr_arg_cnt(expr),
		                cly_expr_args(expr));
		if (ret)
			return ret;
	}

	return 0;
}

static void
cly_complete(struct cly_match * matches,
             const char *       word,
             size_t             length,
             int                argc,
             const char * const argv[],
             void *             data)
{
	cly_assert(matches);
	cly_assert(word);
	cly_assert(length < CLY_ARG_MAX);
	cly_assert(strnlen(word, CLY_ARG_MAX) == length);
	cly_assert(argc >= 0);
	cly_assert(!argc || argv);

	struct cly_context * ctx = data;

	cly_dir_complete_cmd(ctx->cwd,
	                     ctx,
	                     word,
	                     length,
	                     argc,
	                     argv,
	                     matches);
	if (ctx->cwd != &ctx->root)
		cly_dir_complete_cmd(&ctx->root,
		                     ctx,
		                     word,
		                     length,
		                     argc,
		                     argv,
		                     matches);
}

static int
cly_init_context(struct cly_context *   context,
                 bool                   isatty,
                 enum cly_color_setting color,
                 const char * const *   style)
{
	cly_assert(context);
	cly_assert(color >= 0);
	cly_assert(color <= CLY_CLR_SET_NR);
	cly_assert(style);

	int err;

#if defined(CONFIG_CLY_DEBUG)
	/*
	 * SR_CTX_SET_PRIV_PARSED is required to print YANG diagram trees.
	 * In addition, SR_CTX_SET_PRIV_PARSED is activated for non-printed
	 * contexts only.
	 * This is why the SR_CTX_NO_PRINTED option must also be
	 * passed at the expense of reduced performances.
	 */
	err = sr_context_options(SR_CTX_NO_PRINTED | SR_CTX_SET_PRIV_PARSED,
	                         1,
	                         NULL);
	if (err != SR_ERR_OK) {
		cly_early_talk("cannot setup repo context options: %s",
		               sr_strerror(err));
		return err;
	}
#endif /* defined(CONFIG_CLY_DEBUG) */

	err = srepo_connect(&context->conn);
	if (err != SR_ERR_OK) {
		cly_early_talk("cannot open repo connection: %s",
		               sr_strerror(err));
		return err;
	}

	err = srepo_session_start(context->conn,
	                          SR_DS_OPERATIONAL,
	                          &context->oper_sess);
	if (err != SR_ERR_OK) {
		cly_early_talk("cannot start repo session: %s",
		               sr_strerror(err));
		goto disconnect;
	}

	err = srepo_acquire_context(context->oper_sess, &context->lyctx);
	cly_assert(!err);

	context->edit = CLY_NONE_EDIT_STAT;
	context->cand_sess = NULL;
	context->wkcnt = 0;
	cly_dir_init_root(&context->root);
	context->cwd = &context->root;
	cly_term_setup(context, isatty, color);
	context->style = context->colored ? style : NULL;

	return SR_ERR_OK;

disconnect:
	srepo_disconnect(context->conn);

	return err;
}

static int
cly_visitn_destroy_dir(struct cly_dir *    directory,
                       enum cly_walk_event event,
                       void *              data __unused)
{
	if (event == CLY_POST_WALK_EVT)
		cly_dir_destroy(directory);

	return CLY_CONT_WALK_RET;
}

static void
cly_fini_context(struct cly_context * context)
{
	cly_assert_context(context);

	cly_release_workq(context);
	if (context->edit != CLY_NONE_EDIT_STAT) {
		cly_assert(context->cand_sess);

		if (context->edit == CLY_DIRTY_EDIT_STAT)
			cly_talk("uncommited changes left: discarding..");
		srepo_discard_changes(context->cand_sess);
		srepo_copy_config(context->cand_sess, NULL, SR_DS_RUNNING);
		srepo_session_stop(context->cand_sess);
	}
	cly_dir_walk_safe(&context->root, cly_visitn_destroy_dir, NULL);
	cly_dir_fini_root(&context->root);
	srepo_release_context(context->oper_sess);
	srepo_session_stop(context->oper_sess);
	srepo_disconnect(context->conn);

	cly_fini_log();
}

/******************************************************************************
 * Top-level logic
 ******************************************************************************/

static const char * const cly_the_style[] = {
	[CLY_LABEL_STYLE_KIND]   = CLY_UNDERLINE_COLOR,
	[CLY_VALUE_STYLE_KIND]   = NULL,
	[CLY_KEY_STYLE_KIND]     = CLY_BOLD_COLOR,
	[CLY_DEFAULT_STYLE_KIND] = CLY_GRAY_COLOR,
	[CLY_ERROR_STYLE_KIND]   = CLY_BOLD_RED_COLOR
};

sig_atomic_t cly_ending = 0;
sigset_t     cly_child_sigmask;
sigset_t     cly_child_defsigs;

static void
cly_handle_intr(int signo __unused)
{
	cly_shell_redisplay();
}

static void
cly_handle_term(int signum)
{
	cly_ending = 1;
	cly_shell_shutdown();
	cly_display_kill(signum);
}

static void
cly_setup_sigs(void)
{
	struct sigaction act = { 0, };

	usig_emptyset(&act.sa_mask);
	usig_addset(&act.sa_mask, SIGINT);
	usig_addset(&act.sa_mask, SIGHUP);
	usig_addset(&act.sa_mask, SIGQUIT);
	usig_addset(&act.sa_mask, SIGTERM);

	act.sa_handler = cly_handle_intr;
	usig_action(SIGINT, &act, NULL);

	act.sa_handler = cly_handle_term;
	usig_action(SIGHUP, &act, NULL);
	usig_action(SIGQUIT, &act, NULL);
	usig_action(SIGTERM, &act, NULL);

	/* Disable SIGPIPE signal for pager pipe(7) accesses. */
	usig_ignore(SIGPIPE, NULL);

	/*
	 * Setup SIGCHLD to default disposition so that we may retrieve pager
	 * child process status.
	 */
	usig_default(SIGCHLD, NULL);

	cly_child_sigmask = act.sa_mask;

	cly_child_defsigs = act.sa_mask;
	usig_addset(&cly_child_defsigs, SIGPIPE);
}

static int
cly_init(struct cly_context *           context,
         bool                           interactive,
         enum cly_color_setting         color,
         const struct elog_stdio_conf * logging)
{
	cly_assert(context);
	cly_assert(color >= 0);
	cly_assert(color <= CLY_CLR_SET_NR);
	cly_assert(logging);

	int  ret;
	bool tty;

	tty = !!isatty(STDOUT_FILENO);
	if (interactive && !tty) {
		/* Cannot run in interactive mode... */
		cly_early_talk("cannot run in interactive mode: not a tty");
		return -ENOTTY;
	}

	cly_isinteract = interactive;
	cly_init_log(logging);

	ret = cly_init_context(context, tty, color, cly_the_style);
	if (ret)
		goto fini_log;

	cly_list_build_cmd(&context->root);
	cly_chdir_build_cmd(&context->root);
	cly_pwd_build_cmd(&context->root);
	cly_find_build_cmd(&context->root);
	cly_xpath_build_cmd(&context->root);
	cly_schema_build_cmd(&context->root);
	cly_edit_build_cmd(&context->root);
	cly_commit_build_cmd(&context->root);
	cly_disc_build_cmd(&context->root);
	cly_exit_build_cmd(&context->root);
	cly_quit_build_cmd(&context->root);

	ret = cly_build_from_schema(context);
	if (ret)
		goto fini_ctx;

	return 0;

fini_ctx:
	cly_fini_context(context);
fini_log:
	cly_fini_log();

	return ret;
}

static void
cly_fini(struct cly_context * context)
{
	cly_fini_context(context);
	cly_fini_log();
}

enum cly_mode_setting {
	CLY_INTERACT_MODE_SET = 0,
	CLY_CMD_MODE_SET,
	CLY_HELP_MODE_SET,
	CLY_MODE_SET_NR,
};

struct cly_settings {
	struct elog_stdio_conf log;
	enum cly_mode_setting  mode;
	enum cly_color_setting color;
	const char *           cmd;
};

#if defined(CONFIG_CLY_LOG)
#define CLY_LOGLVL_USAGE " [-l <SEVERITY>]"
#else  /* !defined(CONFIG_CLY_LOG) */
#define CLY_LOGLVL_USAGE ""
#endif /* defined(CONFIG_CLY_LOG) */

#define CLY_USAGE_MSG \
"Usage: %1$s [-h] [-r <COLOR>]" CLY_LOGLVL_USAGE " [-i|-c <COMMANDS>]\n" \
"Try `%1$s -h' for more information."

static void
cly_usage(const char * format, ...)
{
	cly_assert(format);
	cly_assert(format[0]);

	va_list args;

	fprintf(stderr, "%s: ", program_invocation_short_name);

	va_start(args, format);
	vfprintf(stderr, format, args);
	va_end(args);

	fprintf(stderr,
	        ".\n\n" CLY_USAGE_MSG "\n",
	        program_invocation_short_name);
}

#if defined(CONFIG_CLY_LOG)

static int
cly_parse_cmdln_logopt(struct elog_parse *      context,
                       struct elog_stdio_conf * config,
                       const char *             argument)
{
	if (!strcmp(argument, "none")) {
		config->super.severity = -1;
		return 0;
	}

	if (!strcmp(argument, "dflt"))
		return 0;

	if (!elog_parse_stdio_severity(context, config, argument))
		return 0;

	cly_usage("log-level %s", context->error);

	return -EINVAL;
}

#endif /* defined(CONFIG_CLY_LOG) */

static int
cly_cmdln_parse_color(enum cly_color_setting * color, const char * argument)
{
	cly_assert(color);
	cly_assert(argument);

	if (!strcmp(argument, "auto")) {
		*color = CLY_CLR_SET_NR;
		return 0;
	}
	else if (!strcmp(argument, "on")) {
		*color = CLY_ON_CLR_SET;
		return 0;
	}
	else if (!strcmp(argument, "off")) {
		*color = CLY_OFF_CLR_SET;
		return 0;
	}

	cly_usage("'%s': invalid color mode", argument);

	return -EINVAL;
}

#if defined(CONFIG_CLY_DEBUG)

#define CLY_SEVERITY_DEBUG_HELP "|debug"

#else  /* !defined(CONFIG_CLY_DEBUG) */

#define CLY_SEVERITY_DEBUG_HELP

#endif /* defined(CONFIG_CLY_DEBUG) */

#if defined(CONFIG_CLY_LOG)

#define CLY_LOGLVL_OPT_HELP \
"    -l|--log-level[=]<SEVERITY>       -- log message with severity <= SEVERITY\n"

#define CLY_SEVERITY_OPT_HELP \
"    SEVERITY := none|dflt|emerg|alert|crit|err|warn|notice|info" \
CLY_SEVERITY_DEBUG_HELP "\n"

#else  /* !(defined(CONFIG_CLY_LOG) */

#define CLY_LOGLVL_OPT_HELP   ""
#define CLY_SEVERITY_OPT_HELP ""

#endif /* defined(CONFIG_CLY_LOG) */

#define CLY_HELP_MSG \
"Usage:\n" \
"Command line interface for Yang based data models.\n\n" \
"%1$s [OPTIONS] [-i|--interactive]      -- run in interactive mode\n" \
"%1$s [OPTIONS] -c|--command <COMMANDS> -- run commands given as COMMANDS argument\n" \
"%1$s -h|--help                         -- this help message\n" \
"\n" \
"With OPTIONS:\n" \
"    -r|--color[=]<COLOR>              -- setup coloring according to COLOR\n" \
CLY_LOGLVL_OPT_HELP \
"Where:\n" \
"    COLOR    := auto|on|off\n" \
CLY_SEVERITY_OPT_HELP \
"With:\n" \
"    COMMANDS -- a valid command string."

static void
cly_help(void)
{
	fprintf(stdout, CLY_HELP_MSG "\n", program_invocation_short_name);
}

static int
cly_parse_cmdln(struct cly_settings * settings,
                int                   argc,
                char * const          argv[])
{
#if defined(CONFIG_CLY_LOG)
	struct elog_parse                   ctx;
	static const struct elog_stdio_conf dflt = {
		.super.severity = CONFIG_CLY_LOG_SEVERITY_VALUE,
		.format         = ELOG_SEVERITY_FMT
	};

	elog_init_stdio_parse(&ctx, &settings->log, &dflt);
#endif /* defined(CONFIG_CLY_LOG) */

	settings->mode = CLY_MODE_SET_NR;
	settings->color = CLY_CLR_SET_NR;
	settings->cmd = NULL;

	while (true) {
		int                        ret;
		static const struct option opts[] = {
			{ "command",     no_argument,       NULL, 'c' },
			{ "interactive", no_argument,       NULL, 'i' },
			{ "color",       required_argument, NULL, 'r' },
#if defined(CONFIG_CLY_LOG)
			{ "log-level",   required_argument, NULL, 'l' },
#endif /* defined(CONFIG_CLY_LOG) */
			{ "help",        no_argument,       NULL, 'h' },
			{ NULL,       0,                    NULL,  0 }
		};

		ret = getopt_long(argc, argv, ":cil:r:h", opts, NULL);
		if (ret < 0)
			/* End of command line option parsing. */
			break;

		switch (ret) {
		case 'c':
			if (settings->mode == CLY_MODE_SET_NR)
				settings->mode = CLY_CMD_MODE_SET;
			else if (settings->mode != CLY_HELP_MODE_SET)
				goto excl;
			break;

		case 'i':
			if (settings->mode == CLY_MODE_SET_NR)
				settings->mode = CLY_INTERACT_MODE_SET;
			else if (settings->mode != CLY_HELP_MODE_SET)
				goto excl;
			break;

#if defined(CONFIG_CLY_LOG)
		case 'l':
			if (cly_parse_cmdln_logopt(&ctx,
			                           &settings->log,
			                           optarg))
				goto err;
			break;
#endif /* defined(CONFIG_CLY_LOG) */

		case 'r':
			ret = cly_cmdln_parse_color(&settings->color, optarg);
			if (ret)
				goto err;
			break;

		case 'h':
			settings->mode = CLY_HELP_MODE_SET;
			break;

		case ':':
			cly_usage("option '%s' requires an argument",
			          argv[optind - 1]);
			goto err;

		case '?':
			cly_usage("unrecognized option '%s'", argv[optind - 1]);
			goto err;

		default:
			cly_usage("unexpected option parsing error");
			goto err;
		}
	}

	cly_assert(argc >= optind);
	cly_assert(settings->mode >= 0);
	cly_assert(settings->mode <= CLY_MODE_SET_NR);

	argc -= optind;
	if (argc > 1)
		goto excess;

	switch (settings->mode) {
	case CLY_MODE_SET_NR:
		if (argc)
			goto excess;
		settings->mode = CLY_INTERACT_MODE_SET;
		break;

	case CLY_INTERACT_MODE_SET:
	case CLY_HELP_MODE_SET:
		if (argc)
			goto excess;
		break;

	case CLY_CMD_MODE_SET:
		if ((argc != 1) || (argv[optind][0] == '\0')) {
			cly_usage("invalid command argument");
			goto err;
		}
#if defined(CONFIG_CLY_LOG)
		settings->log.format |= ELOG_TAG_FMT;
#endif /* defined(CONFIG_CLY_LOG) */
		settings->cmd = argv[optind];
		break;

	default:
		cly_assert(0);
	}

#if defined(CONFIG_CLY_LOG)
	elog_fini_parse(&ctx);
#endif /* defined(CONFIG_CLY_LOG) */

	return EX_OK;

excl:
	cly_usage("`-i|--interactive' and `-c|--command' "
	          "options are mutually exclusive");
	goto err;

excess:
	cly_usage("too many arguments");

err:
#if defined(CONFIG_CLY_LOG)
	elog_fini_parse(&ctx);
#endif /* defined(CONFIG_CLY_LOG) */

	return EX_USAGE;
}

static int
cly_run_shell(struct cly_context * context)
{
	cly_assert_context(context);

	int ret;

	ret = cly_shell_init(true,
	                     " \t;\n",
	                     '>',
	                     context->colored,
	                     cly_complete,
	                     context);
	if (ret)
		return ret;

	while (true) {
		struct cly_expr_blk eblk = CLY_EXPR_BLK_INIT(eblk);

		ret = cly_shell_read_expr(&eblk);
		cly_assert(ret <= 0);
		if (!ret) {
			/* General expression syntax ok. */
			ret = cly_parse_expr_blk(context, &eblk);
			if (!ret)
				ret = cly_exec_workq(context);
		}

		/* Release expression block resources. */
		cly_expr_blk_fini(&eblk);

		if (ret == -ESHUTDOWN) {
			if (cly_ending || context->edit != CLY_DIRTY_EDIT_STAT)
				break;

			cly_talk("cannot quit: uncommited changes left");
		}
	}

	cly_shell_fini();

	return (context->edit != CLY_DIRTY_EDIT_STAT) ? 0 : -ECANCELED;
}

static int
cly_run_cmd(struct cly_context * context, const char * command)
{
	cly_assert_context(context);
	cly_assert(command);

	char *              cmd = cly_strdup(command);
	struct cly_expr_blk eblk = CLY_EXPR_BLK_INIT(eblk);
	int                 ret;

	cly_assert(cmd);

	ret = cly_expr_blk_parse_line(&eblk, cmd);
	cly_assert(ret <= 0);
	if (ret) {
		cly_free(cmd);
		return ret;
	}

	/* General expression syntax ok. */
	ret = cly_parse_expr_blk(context, &eblk);
	if (!ret)
		ret = (!cly_ending) ? cly_exec_workq(context) : -ESHUTDOWN;

	/* Release expression block resources. */
	cly_expr_blk_fini(&eblk);

	if (!ret && (context->edit == CLY_DIRTY_EDIT_STAT))
		ret = -ECANCELED;

	return ret;
}

int
main(int argc, char * const argv[])
{
	struct cly_settings sets;
	struct cly_context  ctx;
	int                 ret;

	ret = cly_parse_cmdln(&sets, argc, argv);
	if (ret)
		return ret;

	if (sets.mode == CLY_HELP_MODE_SET) {
		cly_help();
		return EXIT_SUCCESS;
	}

	cly_setup_sigs();

	ret = cly_init(&ctx,
	               sets.mode == CLY_INTERACT_MODE_SET,
	               sets.color,
	               &sets.log);
	if (ret)
		goto out;

	if (sets.mode == CLY_INTERACT_MODE_SET)
		ret = cly_run_shell(&ctx);
	else if (sets.mode == CLY_CMD_MODE_SET)
		ret = cly_run_cmd(&ctx, sets.cmd);
	else
		cly_assert(0);

	cly_fini(&ctx);

out:
	return (!ret) ? EXIT_SUCCESS : EXIT_FAILURE;
}
